#include "mmd_preview.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <limits>
#include <memory>

namespace
{
using Buffer = std::unique_ptr<uint8_t, decltype(&std::free)>;
constexpr size_t tim_size = 0x4800;

psxrom_result read_entry(psxrom_disc* disc, const psxrom_entry& entry, Buffer& buffer, size_t& size)
{
    if (entry.is_dir)
        return PSXROM_ERR_FORMAT;
    if (entry.size > std::numeric_limits<uint32_t>::max() - 2047)
        return PSXROM_ERR_RANGE;
    uint8_t* data = nullptr;
    const psxrom_result result = psxrom_read_file(disc, &entry, &data, &size);
    buffer.reset(data);
    return result;
}

psxrom_result read_path(psxrom_disc* disc, const char* path, Buffer& buffer, size_t& size)
{
    psxrom_entry entry{};
    const psxrom_result result = psxrom_find(disc, path, &entry);
    return result == PSXROM_OK ? read_entry(disc, entry, buffer, size) : result;
}

bool same_path(const std::string& a, const char* b)
{
    size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i])))
            return false;
    return i == a.size() && b[i] == '\0';
}

void warning(MmdPreview& preview, const std::string& message)
{
    if (!preview.warning.empty())
        preview.warning += " ";
    preview.warning += message;
}

struct Point
{
    float x, y, z;
};

float edge(const Point& a, const Point& b, float x, float y)
{
    return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
}
}

psxrom_result load_mmd_preview(psxrom_disc* disc, const ResourceEntry& entry, MmdPreview& preview)
{
    preview = {};
    if (entry.is_directory)
        return PSXROM_ERR_FORMAT;
    psxrom_entry file{};
    file.lba = entry.lba;
    file.size = entry.size;
    Buffer data(nullptr, &std::free);
    size_t size = 0;
    psxrom_result result = read_entry(disc, file, data, size);
    if (result != PSXROM_OK)
        return result;

    Buffer exe(nullptr, &std::free);
    size_t exe_size = 0;
    psxrom_dw1_digimon* table = nullptr;
    size_t count = 0;
    result = read_path(disc, "/SLUS_010.32", exe, exe_size);
    if (result == PSXROM_OK)
        result = psxrom_dw1_load_digimon(exe.get(), exe_size, &table, &count);
    size_t index = count;
    if (result == PSXROM_OK)
    {
        for (size_t i = 0; i < count; ++i)
        {
            char path[64];
            std::snprintf(path, sizeof path, "/CHDAT/MMD%zu/%s.MMD", i / 30, table[i].name);
            if (same_path(entry.path, path))
            {
                index = i;
                break;
            }
        }
    }
    else
        warning(preview, std::string("Skeleton table unavailable: ") + psxrom_strerror(result) + ".");

    const psxrom_dw1_digimon* model = index < count ? &table[index] : nullptr;
    if (!model)
        warning(preview, "No matching Digimon World skeleton; showing unposed geometry.");
    else if (!model->bone_count)
        warning(preview, "Model has no skeleton; showing unposed geometry.");

    psxrom_tmd tmd{};
    result = psxrom_mmd_parse(data.get(), size, model ? model->nodes : nullptr,
                              model ? model->bone_count : 0, &tmd);
    if (result == PSXROM_OK)
    {
        preview.posed = model && model->bone_count;
        for (size_t i = 0; i < tmd.num_objects; ++i)
            preview.triangles.insert(preview.triangles.end(), tmd.objects[i].tris,
                                     tmd.objects[i].tris + tmd.objects[i].num_tris);
        psxrom_tmd_free(&tmd);
    }
    psxrom_dw1_free_digimon(table, count);
    if (result != PSXROM_OK)
        return result;

    if (index < count)
    {
        Buffer alltim(nullptr, &std::free);
        size_t alltim_size = 0;
        result = read_path(disc, "/CHDAT/ALLTIM.TIM", alltim, alltim_size);
        psxrom_tim tim{};
        if (result == PSXROM_OK)
        {
            if (index >= alltim_size / tim_size)
                result = PSXROM_ERR_FORMAT;
            else
                result = psxrom_tim_parse(alltim.get() + index * tim_size, tim_size, &tim);
        }
        if (result == PSXROM_OK && (!tim.has_clut || tim.bpp != 4 || !tim.width || !tim.height))
            result = PSXROM_ERR_UNSUPPORTED;
        if (result == PSXROM_OK)
        {
            preview.texture_width = tim.width;
            preview.texture_height = tim.height;
            preview.clut_y = tim.clut_y;
            for (uint32_t i = 0; i < tim.num_cluts; ++i)
            {
                uint8_t* rgba = nullptr;
                result = psxrom_tim_to_rgba(&tim, i, &rgba);
                if (result != PSXROM_OK)
                    break;
                Buffer pixels(rgba, &std::free);
                preview.palettes.emplace_back(rgba, rgba + static_cast<size_t>(tim.width) * tim.height * 4);
            }
        }
        if (result != PSXROM_OK)
        {
            preview.palettes.clear();
            warning(preview, std::string("Texture unavailable: ") + psxrom_strerror(result) + ".");
        }
        else
        {
            for (const auto& tri : preview.triangles)
            {
                const int palette = static_cast<int>((tri.clut >> 6) & 0x1ff) - preview.clut_y;
                if (tri.textured && (palette < 0 || static_cast<size_t>(palette) >= preview.palettes.size()))
                {
                    warning(preview, "Some faces reference unavailable palettes and are untextured.");
                    break;
                }
            }
        }
    }
    else
        warning(preview, "Texture unavailable without a matching model.");
    return PSXROM_OK;
}

void render_mmd_preview(const MmdPreview& preview, float yaw, float pitch, float zoom,
                        unsigned size, std::vector<uint8_t>& pixels)
{
    pixels.assign(static_cast<size_t>(size) * size * 4, 0);
    if (preview.triangles.empty() || !size)
        return;

    float lo[3] = {preview.triangles[0].v[0].pos[0], preview.triangles[0].v[0].pos[1], preview.triangles[0].v[0].pos[2]};
    float hi[3] = {lo[0], lo[1], lo[2]};
    for (const auto& tri : preview.triangles)
        for (const auto& v : tri.v)
            for (int k = 0; k < 3; ++k)
            {
                lo[k] = std::min(lo[k], v.pos[k]);
                hi[k] = std::max(hi[k], v.pos[k]);
            }
    const float center[3] = {(lo[0] + hi[0]) * .5f, (lo[1] + hi[1]) * .5f, (lo[2] + hi[2]) * .5f};
    const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
    const float diameter = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (diameter <= 0)
        return;
    const float scale = size * .85f * zoom / diameter;
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    std::vector<float> depth(static_cast<size_t>(size) * size, -std::numeric_limits<float>::infinity());
    for (const auto& tri : preview.triangles)
    {
        Point p[3];
        for (int i = 0; i < 3; ++i)
        {
            const float x = tri.v[i].pos[0] - center[0], y = tri.v[i].pos[1] - center[1];
            const float z = tri.v[i].pos[2] - center[2];
            const float rx = cy * x + sy * z, rz = -sy * x + cy * z;
            p[i] = {size * .5f + rx * scale, size * .5f + (cp * y - sp * rz) * scale,
                    sp * y + cp * rz};
        }
        const float area = edge(p[0], p[1], p[2].x, p[2].y);
        if (std::abs(area) < 0.0001f)
            continue;
        const int xmin = static_cast<int>(std::max(0.0f, std::floor(std::min({p[0].x, p[1].x, p[2].x}))));
        const int xmax = static_cast<int>(std::min(static_cast<float>(size - 1), std::ceil(std::max({p[0].x, p[1].x, p[2].x}))));
        const int ymin = static_cast<int>(std::max(0.0f, std::floor(std::min({p[0].y, p[1].y, p[2].y}))));
        const int ymax = static_cast<int>(std::min(static_cast<float>(size - 1), std::ceil(std::max({p[0].y, p[1].y, p[2].y}))));
        const int palette = static_cast<int>((tri.clut >> 6) & 0x1ff) - preview.clut_y;
        const bool textured = tri.textured && palette >= 0 && static_cast<size_t>(palette) < preview.palettes.size();
        for (int y = ymin; y <= ymax; ++y)
            for (int x = xmin; x <= xmax; ++x)
            {
                const float w0 = edge(p[1], p[2], x + .5f, y + .5f) / area;
                const float w1 = edge(p[2], p[0], x + .5f, y + .5f) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0)
                    continue;
                const size_t pixel = static_cast<size_t>(y) * size + x;
                const float z = w0 * p[0].z + w1 * p[1].z + w2 * p[2].z;
                if (z <= depth[pixel])
                    continue;
                const uint8_t* texel = nullptr;
                if (textured)
                {
                    const float u = w0 * tri.v[0].uv[0] + w1 * tri.v[1].uv[0] + w2 * tri.v[2].uv[0];
                    const float v = w0 * tri.v[0].uv[1] + w1 * tri.v[1].uv[1] + w2 * tri.v[2].uv[1];
                    const unsigned tx = std::clamp(static_cast<int>(u), 0, static_cast<int>(preview.texture_width) - 1);
                    const unsigned ty = std::clamp(static_cast<int>(v), 0, static_cast<int>(preview.texture_height) - 1);
                    texel = &preview.palettes[palette][(static_cast<size_t>(ty) * preview.texture_width + tx) * 4];
                    if (!texel[3])
                        continue;
                }
                for (int c = 0; c < 3; ++c)
                {
                    const float color = w0 * tri.v[0].color[c] + w1 * tri.v[1].color[c] + w2 * tri.v[2].color[c];
                    pixels[pixel * 4 + c] = static_cast<uint8_t>(std::clamp(textured ? color * texel[c] / 128.0f : color, 0.0f, 255.0f));
                }
                pixels[pixel * 4 + 3] = 255;
                depth[pixel] = z;
            }
    }
}

#include "tim_preview.h"

#include <cstdlib>
#include <limits>
#include <memory>

psxrom_result load_tim_preview(psxrom_disc* disc, const ResourceEntry& entry, TimPreview& preview)
{
    preview = {};
    if (!is_tim_entry(entry))
        return PSXROM_ERR_FORMAT;
    if (entry.size > std::numeric_limits<uint32_t>::max() - 2047)
        return PSXROM_ERR_RANGE;

    psxrom_entry file{};
    file.lba = entry.lba;
    file.size = entry.size;
    uint8_t* raw = nullptr;
    size_t size = 0;
    const psxrom_result result = psxrom_read_file(disc, &file, &raw, &size);
    const std::unique_ptr<uint8_t, decltype(&std::free)> buffer(raw, &std::free);
    if (result != PSXROM_OK)
        return result;

    psxrom_tim tim{};
    const psxrom_result parsed = psxrom_tim_parse(buffer.get(), size, &tim);
    if (parsed != PSXROM_OK)
        return parsed;
    preview.data.assign(buffer.get(), buffer.get() + size);
    preview.width = tim.width;
    preview.height = tim.height;
    preview.bpp = tim.bpp;
    preview.palette_count = tim.bpp <= 8 ? tim.num_cluts : 1;
    return PSXROM_OK;
}

psxrom_result decode_tim_preview(const TimPreview& preview, uint32_t palette, std::vector<uint8_t>& rgba)
{
    rgba.clear();
    psxrom_tim tim{};
    psxrom_result result = psxrom_tim_parse(preview.data.data(), preview.data.size(), &tim);
    if (result != PSXROM_OK)
        return result;
    uint8_t* pixels = nullptr;
    result = psxrom_tim_to_rgba(&tim, palette, &pixels);
    if (result != PSXROM_OK)
        return result;
    const std::unique_ptr<uint8_t, decltype(&std::free)> buffer(pixels, &std::free);
    rgba.assign(pixels, pixels + static_cast<size_t>(tim.width) * tim.height * 4);
    return PSXROM_OK;
}

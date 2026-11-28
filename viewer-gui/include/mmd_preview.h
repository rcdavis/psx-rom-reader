#pragma once

#include "resource_entries.h"

#include <string>
#include <vector>

struct MmdPreview
{
    std::vector<psxrom_tmd_tri> triangles;
    std::vector<std::vector<uint8_t>> palettes;
    uint32_t texture_width = 0;
    uint32_t texture_height = 0;
    uint16_t clut_y = 0;
    bool posed = false;
    std::string warning;
};

psxrom_result load_mmd_preview(psxrom_disc* disc, const ResourceEntry& entry, MmdPreview& preview);
void render_mmd_preview(const MmdPreview& preview, float yaw, float pitch, float zoom,
                        unsigned size, std::vector<uint8_t>& pixels);

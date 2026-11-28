#pragma once

#include "resource_entries.h"

#include <vector>

struct TimPreview
{
    std::vector<uint8_t> data;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t bpp = 0;
    uint32_t palette_count = 1;
};

psxrom_result load_tim_preview(psxrom_disc* disc, const ResourceEntry& entry, TimPreview& preview);
psxrom_result decode_tim_preview(const TimPreview& preview, uint32_t palette, std::vector<uint8_t>& rgba);

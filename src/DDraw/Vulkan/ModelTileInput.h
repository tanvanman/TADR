#pragma once

#include <cstdint>

namespace TDrawVulkan
{
    // Values supplied by the same pose, material and construction code that
    // drives the R79 OpenGL model tile. Matches the shader's push constants.
    struct ModelTileParams
    {
        float extentAndHotspot[4];
        float raster[4];       // X and Y samples, snap grid, crisp textures
        float sun[4];          // Light direction and shade scale
        float origin[4];       // Origin and zero shade replacement
        float cuts[4];         // Height bias, build threshold, water, terrain
        float nanos[4];        // Build colours and wireframe index
        uint32_t flags[4];     // Lit, shadow, water mode, transparent index
        uint32_t atlas[4];     // Width, height, construction pass, reserved
    };
    static_assert(sizeof(ModelTileParams) == 128, "Model shader layout");
}

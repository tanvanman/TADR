#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan_core.h>

#include <cstdint>
#include <memory>

namespace TDrawVulkan
{
    // A view of R79's already composed indexed frame and its owned palette.
    // Rows run from top to bottom. Palette words are RGBA bytes, red first.
    struct IndexedFrameView
    {
        const uint8_t* indices;
        const uint32_t* palette;
        VkExtent2D size;
    };

    struct BaseImage
    {
        VkImage image;
        VkImageView view;
        VkExtent2D size;
    };

    // One slot of the compositor. The caller supplies an idle slot and
    // keeps all its resources alive until submitted work completes.
    class IndexedBase
    {
    public:
        IndexedBase(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
            const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits);
        ~IndexedBase();

        IndexedBase(const IndexedBase&) = delete;
        IndexedBase& operator=(const IndexedBase&) = delete;

        // Records the base at the target resolution, in GENERAL layout with
        // the final writes at COMPUTE_SHADER / SHADER_WRITE. The next pass
        // owns the dependency and transition to its desired layout.
        bool Record(VkCommandBuffer commands, const IndexedFrameView& source,
            VkExtent2D output, BaseImage& result, uint32_t filterMode = 0, bool zeroBaseAlpha = false);

    private:
        struct Resources;
        std::unique_ptr<Resources> resources;
    };
}

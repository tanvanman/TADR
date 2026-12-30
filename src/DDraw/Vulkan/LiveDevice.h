#pragma once

#include "Swapchain.h"
#include "WorldRenderer.h"

namespace TDrawVulkan
{
    enum class FrameResult { Presented, Retry, Failed };

    // Lives entirely on TADR's display thread. The game thread only publishes
    // its regular immutable frame. The slot is never recycled while pending.
    class LiveDevice
    {
    public:
        LiveDevice(HWND window,bool vsync);
        ~LiveDevice();
        LiveDevice(const LiveDevice&) = delete;
        LiveDevice& operator=(const LiveDevice&) = delete;
        bool Ready() const;
        bool Busy() const;
        const char* FailureReason() const;
        const char* DeviceName() const;
        const char* PresentModeName() const;
        const VkPhysicalDeviceLimits& Limits() const;
        FrameResult Present(const IndexedFrameView& base, const WorldLayers* layers, VkExtent2D output, const RECT& viewport, uint32_t filterMode = 0);
    private:
        struct Resources;
        std::unique_ptr<Resources> resources;
    };

    // True when Vulkan selects an integrated GPU (no discrete Vulkan GPU present).
    bool IsIntegratedOnlyGpu();
}

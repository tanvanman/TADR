#pragma once

#include "IndexedBase.h"
#include <windows.h>
#include <vulkan/vulkan_win32.h>

namespace TDrawVulkan
{
    // Presentation only. The host retains the window and owns the frame
    // slots. A slot must be idle before its acquire semaphore is reused.
    class Swapchain
    {
    public:
        Swapchain(VkInstance instance, PFN_vkGetInstanceProcAddr getInstanceProc,
            VkPhysicalDevice adapter, VkDevice device, PFN_vkGetDeviceProcAddr getDeviceProc,
            uint32_t family, VkQueue queue, HWND window, bool vsync = true);
        ~Swapchain();
        Swapchain(const Swapchain&) = delete;
        Swapchain& operator=(const Swapchain&) = delete;

        // Called on the display thread when the window changes size.
        VkResult Rebuild();
        VkExtent2D Size() const;
        const char* PresentModeName() const;
        // Appends a GPU blit to the supplied recording, submits, and presents.
        // If no image was acquired, the recording is left for the host to discard.
        VkResult Present(VkCommandBuffer cmd, VkFence fence, VkSemaphore imageReady,
            const BaseImage& source, VkImageLayout layout, VkPipelineStageFlags producer,
            VkAccessFlags written, bool& submitted, const RECT* viewport = nullptr, uint64_t timeout = 100000000);
    private:
        struct Resources;
        std::unique_ptr<Resources> resources;
    };
}

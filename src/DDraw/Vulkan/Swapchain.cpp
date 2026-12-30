#include "../config.h"
#if HARDWARE_RENDERER_ENABLE
#include "Swapchain.h"

#include <algorithm>
#include <vector>

namespace TDrawVulkan
{
struct Swapchain::Resources
{
    #define INSTANCE_FUNCTIONS(X) X(CreateWin32SurfaceKHR) X(DestroySurfaceKHR) \
        X(GetPhysicalDeviceSurfaceSupportKHR) X(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
        X(GetPhysicalDeviceSurfaceFormatsKHR) X(GetPhysicalDeviceSurfacePresentModesKHR) X(GetPhysicalDeviceFormatProperties)
    #define DEVICE_FUNCTIONS(X) X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) \
        X(CreateSemaphore) X(DestroySemaphore) X(AcquireNextImageKHR) X(CmdPipelineBarrier) X(CmdBlitImage) X(CmdClearColorImage) \
        X(EndCommandBuffer) X(QueueSubmit) X(QueuePresentKHR) X(DeviceWaitIdle)
    #define DECLARE(name) PFN_vk##name name = nullptr;
    INSTANCE_FUNCTIONS(DECLARE)
    DEVICE_FUNCTIONS(DECLARE)
    #undef DECLARE

    VkInstance instance;
    VkPhysicalDevice adapter;
    VkDevice device;
    VkQueue queue;
    HWND window;
    bool vsync;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    VkExtent2D size = {};
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    std::vector<VkImage> images;
    std::vector<VkSemaphore> rendered;
    VkResult available = VK_ERROR_INITIALIZATION_FAILED;

    Resources(VkInstance inst, PFN_vkGetInstanceProcAddr getInstance, VkPhysicalDevice pd,
        VkDevice dev, PFN_vkGetDeviceProcAddr getDevice, uint32_t family, VkQueue graphics, HWND hwnd, bool sync)
        : instance(inst), adapter(pd), device(dev), queue(graphics), window(hwnd), vsync(sync)
    {
        if (!instance || !adapter || !device || !queue || !window || !getInstance || !getDevice)
            return;
        #define LOAD(name) name = reinterpret_cast<PFN_vk##name>(getInstance(instance, "vk" #name)); if (!name) return;
        INSTANCE_FUNCTIONS(LOAD)
        #undef LOAD
        #define LOAD(name) name = reinterpret_cast<PFN_vk##name>(getDevice(device, "vk" #name)); if (!name) return;
        DEVICE_FUNCTIONS(LOAD)
        #undef LOAD
        VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        info.hinstance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
        info.hwnd = window;
        available = CreateWin32SurfaceKHR(instance, &info, nullptr, &surface);
        if (available != VK_SUCCESS)
            return;
        VkBool32 supported = VK_FALSE;
        available = GetPhysicalDeviceSurfaceSupportKHR(adapter, family, surface, &supported);
        if (available == VK_SUCCESS && !supported)
            available = VK_ERROR_FEATURE_NOT_PRESENT;
    }
    #undef DEVICE_FUNCTIONS
    #undef INSTANCE_FUNCTIONS

    ~Resources()
    {
        if (chain) DeviceWaitIdle(device);
        Release();
        if (surface) DestroySurfaceKHR(instance, surface, nullptr);
    }

    void Release()
    {
        for (auto semaphore : rendered)
            if (semaphore) DestroySemaphore(device, semaphore, nullptr);
        rendered.clear();
        images.clear();
        if (chain) DestroySwapchainKHR(device, chain, nullptr);
        chain = VK_NULL_HANDLE;
        size = {};
    }

    VkResult Create()
    {
        if (available != VK_SUCCESS)
            return available;
        RECT rect{};
        if (!GetClientRect(window, &rect) || rect.right <= 0 || rect.bottom <= 0)
            return VK_NOT_READY;
        VkSurfaceCapabilitiesKHR caps{};
        auto status = GetPhysicalDeviceSurfaceCapabilitiesKHR(adapter, surface, &caps);
        if (status != VK_SUCCESS)
            return status;
        if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
            return VK_ERROR_FORMAT_NOT_SUPPORTED;

        uint32_t count = 0;
        status = GetPhysicalDeviceSurfaceFormatsKHR(adapter, surface, &count, nullptr);
        if (status != VK_SUCCESS)
            return status;
        if (!count)
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
        std::vector<VkSurfaceFormatKHR> formats(count);
        status = GetPhysicalDeviceSurfaceFormatsKHR(adapter, surface, &count, formats.data());
        if (status != VK_SUCCESS)
            return status;
        VkFormatProperties source{};
        GetPhysicalDeviceFormatProperties(adapter, VK_FORMAT_R8G8B8A8_UNORM, &source);
        if (!(source.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT))
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
        VkSurfaceFormatKHR selected{VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
        for (auto format : formats)
        {
            if (format.format == VK_FORMAT_UNDEFINED)
                format.format = VK_FORMAT_R8G8B8A8_UNORM;
            if (format.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR ||
                (format.format != VK_FORMAT_R8G8B8A8_UNORM && format.format != VK_FORMAT_B8G8R8A8_UNORM))
                continue;
            VkFormatProperties props{};
            GetPhysicalDeviceFormatProperties(adapter, format.format, &props);
            if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)
            {
                selected = format;
                if (format.format == VK_FORMAT_R8G8B8A8_UNORM) break;
            }
        }
        if (selected.format == VK_FORMAT_UNDEFINED)
            return VK_ERROR_FORMAT_NOT_SUPPORTED;

        VkExtent2D extent = caps.currentExtent;
        if (extent.width == UINT32_MAX)
        {
            extent.width = (std::max)(caps.minImageExtent.width, (std::min)(uint32_t(rect.right), caps.maxImageExtent.width));
            extent.height = (std::max)(caps.minImageExtent.height, (std::min)(uint32_t(rect.bottom), caps.maxImageExtent.height));
        }
        if (!extent.width || !extent.height)
            return VK_NOT_READY;
        VkPresentModeKHR selectedMode = VK_PRESENT_MODE_FIFO_KHR;
        if (!vsync && GetPhysicalDeviceSurfacePresentModesKHR(adapter, surface, &count, nullptr) == VK_SUCCESS && count)
        {
            std::vector<VkPresentModeKHR> modes(count);
            if (GetPhysicalDeviceSurfacePresentModesKHR(adapter, surface, &count, modes.data()) == VK_SUCCESS)
            {
                // Prefer MAILBOX over IMMEDIATE when VSync is off: MAILBOX stays
                // uncapped and non-blocking without triggering tearing Direct Flip /
                // DSC / VRR mode-renegotiation black screens on startup and Alt-Tab.
                for (auto mode : modes)
                {
                    if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) selectedMode = mode;
                    if (mode == VK_PRESENT_MODE_MAILBOX_KHR) { selectedMode = mode; break; }
                }
            }
        }
        // Keep FIFO at minImageCount (double-buffered) so VSync does not queue
        // an extra ~16.7 ms swapchain frame of pointer latency. MAILBOX keeps
        // minImageCount + 1 so the newest completed frame can replace pending ones.
        uint32_t imageCount = selectedMode == VK_PRESENT_MODE_FIFO_KHR
            ? caps.minImageCount
            : (caps.minImageCount + 1);
        if (caps.maxImageCount) imageCount = (std::min)(imageCount, caps.maxImageCount);
        const auto alpha = static_cast<VkCompositeAlphaFlagBitsKHR>(caps.supportedCompositeAlpha & (~caps.supportedCompositeAlpha + 1));

        VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        info.surface = surface;
        info.minImageCount = imageCount;
        info.imageFormat = selected.format;
        info.imageColorSpace = selected.colorSpace;
        info.imageExtent = extent;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        info.preTransform = caps.currentTransform;
        info.compositeAlpha = alpha;
        info.presentMode = selectedMode;
        presentMode = info.presentMode;
        info.clipped = VK_TRUE;
        info.oldSwapchain = chain;
        if (chain && (status = DeviceWaitIdle(device)) != VK_SUCCESS)
            return status;
        VkSwapchainKHR next = VK_NULL_HANDLE;
        status = CreateSwapchainKHR(device, &info, nullptr, &next);
        Release(); // The old chain is retired even when creation fails.
        if (status != VK_SUCCESS)
            return status;
        chain = next;
        status = GetSwapchainImagesKHR(device, chain, &count, nullptr);
        if (status != VK_SUCCESS)
            return status;
        if (!count)
            return VK_ERROR_INITIALIZATION_FAILED;
        images.resize(count);
        status = GetSwapchainImagesKHR(device, chain, &count, images.data());
        if (status != VK_SUCCESS)
            return status;
        images.resize(count);
        rendered.assign(count, VK_NULL_HANDLE);
        const VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for (auto& signal : rendered)
        {
            status = CreateSemaphore(device, &semaphore, nullptr, &signal);
            if (status != VK_SUCCESS)
                return status;
        }
        size = extent;
        return VK_SUCCESS;
    }

    void Transition(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
        VkPipelineStageFlags from, VkPipelineStageFlags to, VkAccessFlags written, VkAccessFlags access)
    {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcAccessMask = written;
        barrier.dstAccessMask = access;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        CmdPipelineBarrier(cmd, from, to, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }
};

Swapchain::Swapchain(VkInstance instance, PFN_vkGetInstanceProcAddr getInstanceProc,
    VkPhysicalDevice adapter, VkDevice device, PFN_vkGetDeviceProcAddr getDeviceProc,
    uint32_t family, VkQueue queue, HWND window, bool vsync)
    : resources(new Resources(instance, getInstanceProc, adapter, device, getDeviceProc, family, queue, window, vsync))
{
}

Swapchain::~Swapchain() = default;

VkResult Swapchain::Rebuild()
{
    try { return resources->Create(); }
    catch (const std::bad_alloc&) { return VK_ERROR_OUT_OF_HOST_MEMORY; }
}

VkExtent2D Swapchain::Size() const { return resources->size; }

const char* Swapchain::PresentModeName() const
{
    switch (resources->presentMode)
    {
    case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
    case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
    default: return "FIFO";
    }
}

VkResult Swapchain::Present(VkCommandBuffer cmd, VkFence fence, VkSemaphore imageReady,
    const BaseImage& source, VkImageLayout layout, VkPipelineStageFlags producer, VkAccessFlags written,
    bool& submitted, const RECT* viewport, uint64_t timeout)
{
    submitted = false;
    auto& r = *resources;
    if (!r.size.width || !cmd || !imageReady || !source.image || !source.size.width || !source.size.height)
        return VK_ERROR_INITIALIZATION_FAILED;
    RECT bounds{0, 0, LONG(r.size.width), LONG(r.size.height)};
    RECT output = viewport ? *viewport : bounds;
    if (output.left < 0 || output.top < 0 || output.right > bounds.right || output.bottom > bounds.bottom ||
        output.right <= output.left || output.bottom <= output.top)
        return VK_ERROR_OUT_OF_DATE_KHR;
    uint32_t index = 0;
    const auto acquired = r.AcquireNextImageKHR(r.device, r.chain, timeout, imageReady, VK_NULL_HANDLE, &index);
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR)
        return acquired;
    const auto destination = r.images[index];
    r.Transition(cmd, source.image, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        producer, VK_PIPELINE_STAGE_TRANSFER_BIT, written, VK_ACCESS_TRANSFER_READ_BIT);
    r.Transition(cmd, destination, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    if (!EqualRect(&bounds, &output))
    {
        const VkClearColorValue black{{0.f, 0.f, 0.f, 1.f}};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        r.CmdClearColorImage(cmd, destination, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        r.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, 1, &barrier, 0, nullptr, 0, nullptr);
    }
    VkImageBlit blit{};
    blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {int32_t(source.size.width), int32_t(source.size.height), 1};
    blit.dstOffsets[0] = {output.left, output.top, 0};
    blit.dstOffsets[1] = {output.right, output.bottom, 1};
    r.CmdBlitImage(cmd, source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        destination, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
    r.Transition(cmd, destination, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
    auto status = r.EndCommandBuffer(cmd);
    if (status != VK_SUCCESS)
        return status;
    const VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &imageReady;
    submit.pWaitDstStageMask = &wait;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &r.rendered[index];
    status = r.QueueSubmit(r.queue, 1, &submit, fence);
    if (status != VK_SUCCESS)
        return status;
    submitted = true;
    VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &r.rendered[index];
    info.swapchainCount = 1;
    info.pSwapchains = &r.chain;
    info.pImageIndices = &index;
    status = r.QueuePresentKHR(r.queue, &info);
    return status == VK_SUCCESS ? acquired : status;
}
}

#endif // HARDWARE_RENDERER_ENABLE

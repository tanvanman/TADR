#include "../config.h"
#if HARDWARE_RENDERER_ENABLE
#include "LiveDevice.h"

#include <array>
#include <mutex>
#include <new>
#include <vector>

namespace TDrawVulkan
{
namespace
{
    struct PinnedRuntime
    {
        std::mutex mutex;
        bool ready = false;
        HMODULE loader = nullptr;
        PFN_vkGetInstanceProcAddr getInstance = nullptr;
        PFN_vkGetDeviceProcAddr getDevice = nullptr;
        VkInstance instance = VK_NULL_HANDLE;
        VkPhysicalDevice adapter = VK_NULL_HANDLE;
        uint32_t family = 0;
        VkPhysicalDeviceProperties properties{};
        VkPhysicalDeviceMemoryProperties memory{};
        VkFormat depth = VK_FORMAT_UNDEFINED;
        VkDevice device = VK_NULL_HANDLE;
        VkQueue queue = VK_NULL_HANDLE;
    };
    PinnedRuntime& SharedRuntime()
    {
        static PinnedRuntime runtime;
        return runtime;
    }
    bool AcquireSharedDevice(PinnedRuntime*& outRuntime, const char*& failureReason)
    {
        auto& rt = SharedRuntime();
        std::lock_guard<std::mutex> lock(rt.mutex);
        if (rt.ready)
        {
            outRuntime = &rt;
            return true;
        }
        if (!rt.loader)
        {
            wchar_t sysDir[MAX_PATH] = {};
            const UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
            if (len > 0 && len + 14 < MAX_PATH)
            {
                std::wstring path(sysDir, len);
                path += L"\\vulkan-1.dll";
                rt.loader = LoadLibraryW(path.c_str());
            }
            if (!rt.loader) { failureReason = "vulkan-1.dll not found"; return false; }
        }
        if (!rt.getInstance)
        {
            rt.getInstance = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(rt.loader, "vkGetInstanceProcAddr"));
            if (!rt.getInstance) { failureReason = "vkGetInstanceProcAddr missing"; return false; }
        }
        if (!rt.instance)
        {
            const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(rt.getInstance(VK_NULL_HANDLE, "vkCreateInstance"));
            if (!createInstance) { failureReason = "vkCreateInstance missing"; return false; }
            VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
            app.pApplicationName = "Total Annihilation";
            app.apiVersion = VK_API_VERSION_1_0;
            const char* instanceExtensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
            VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
            create.pApplicationInfo = &app;
            create.enabledExtensionCount = 2;
            create.ppEnabledExtensionNames = instanceExtensions;
            if (createInstance(&create, nullptr, &rt.instance) != VK_SUCCESS)
            {
                rt.instance = VK_NULL_HANDLE;
                failureReason = "vkCreateInstance failed";
                return false;
            }
        }
        #define LOAD_INST(name) const auto name = reinterpret_cast<PFN_vk##name>(rt.getInstance(rt.instance, "vk" #name)); if (!name) { failureReason = "instance proc vk" #name " missing"; return false; }
        LOAD_INST(EnumeratePhysicalDevices)
        LOAD_INST(GetPhysicalDeviceProperties)
        LOAD_INST(GetPhysicalDeviceMemoryProperties)
        LOAD_INST(GetPhysicalDeviceQueueFamilyProperties)
        LOAD_INST(GetPhysicalDeviceFormatProperties)
        LOAD_INST(GetPhysicalDeviceWin32PresentationSupportKHR)
        LOAD_INST(CreateDevice)
        LOAD_INST(GetDeviceProcAddr)
        #undef LOAD_INST

        uint32_t count = 0;
        if (EnumeratePhysicalDevices(rt.instance, &count, nullptr) != VK_SUCCESS || !count)
        { failureReason = "no Vulkan physical devices"; return false; }
        std::vector<VkPhysicalDevice> adapters(count);
        if (EnumeratePhysicalDevices(rt.instance, &count, adapters.data()) != VK_SUCCESS)
        { failureReason = "EnumeratePhysicalDevices failed"; return false; }

        VkPhysicalDevice adapter = VK_NULL_HANDLE;
        uint32_t family = 0;
        VkPhysicalDeviceProperties selectedProps{};
        for (auto candidate : adapters)
        {
            VkPhysicalDeviceProperties caps;
            GetPhysicalDeviceProperties(candidate, &caps);
            if (caps.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ||
                (adapter && (selectedProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ||
                    caps.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)))
                continue;
            uint32_t families = 0;
            GetPhysicalDeviceQueueFamilyProperties(candidate, &families, nullptr);
            std::vector<VkQueueFamilyProperties> queues(families);
            GetPhysicalDeviceQueueFamilyProperties(candidate, &families, queues.data());
            const auto required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            for (uint32_t i = 0; i < families; ++i)
                if (queues[i].queueCount && (queues[i].queueFlags & required) == required &&
                    GetPhysicalDeviceWin32PresentationSupportKHR(candidate, i))
                {
                    adapter = candidate;
                    family = i;
                    selectedProps = caps;
                    break;
                }
        }
        if (!adapter) { failureReason = "no graphics+compute+present GPU"; return false; }

        VkFormat depth = VK_FORMAT_UNDEFINED;
        for (auto format : {VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT})
        {
            VkFormatProperties supported{};
            GetPhysicalDeviceFormatProperties(adapter, format, &supported);
            if (supported.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
            {
                depth = format;
                break;
            }
        }
        if (depth == VK_FORMAT_UNDEFINED) { failureReason = "no supported depth format"; return false; }

        const float priority = 1;
        VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueInfo.queueFamilyIndex = family;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        const char* deviceExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        deviceInfo.queueCreateInfoCount = 1;
        deviceInfo.pQueueCreateInfos = &queueInfo;
        deviceInfo.enabledExtensionCount = 1;
        deviceInfo.ppEnabledExtensionNames = &deviceExtension;
        if (CreateDevice(adapter, &deviceInfo, nullptr, &rt.device) != VK_SUCCESS)
        {
            rt.device = VK_NULL_HANDLE;
            failureReason = "vkCreateDevice failed";
            return false;
        }
        const auto getDeviceQueue = reinterpret_cast<PFN_vkGetDeviceQueue>(GetDeviceProcAddr(rt.device, "vkGetDeviceQueue"));
        if (!getDeviceQueue)
        {
            const auto destroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(GetDeviceProcAddr(rt.device, "vkDestroyDevice"));
            if (destroyDevice) destroyDevice(rt.device, nullptr);
            rt.device = VK_NULL_HANDLE;
            failureReason = "device proc vkGetDeviceQueue missing";
            return false;
        }
        getDeviceQueue(rt.device, family, 0, &rt.queue);

        rt.getDevice = GetDeviceProcAddr;
        rt.adapter = adapter;
        rt.family = family;
        rt.properties = selectedProps;
        GetPhysicalDeviceMemoryProperties(adapter, &rt.memory);
        rt.depth = depth;
        rt.ready = true;
        outRuntime = &rt;
        return true;
    }
}

struct LiveDevice::Resources
{
    static constexpr uint32_t SlotCount = 1;

    VkInstance instance = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties properties{};
    VkQueue queue = VK_NULL_HANDLE;
    struct Slot
    {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        bool submitted = false;
        std::unique_ptr<WorldRenderer> renderer;
    };
    std::array<Slot, SlotCount> slots;
    uint32_t nextSlot = 0;
    bool ready = false;
    const char* failureReason = "unknown";
    uint64_t acquireTimeout = 0;
    std::unique_ptr<Swapchain> swapchain;

    #define VK_DEVICE_FUNCTIONS(X) X(DeviceWaitIdle) X(CreateCommandPool) \
        X(DestroyCommandPool) X(AllocateCommandBuffers) X(ResetCommandPool) X(BeginCommandBuffer) X(CreateFence) \
        X(DestroyFence) X(GetFenceStatus) X(WaitForFences) X(ResetFences) X(CreateSemaphore) X(DestroySemaphore)
    #define DECLARE(name) PFN_vk##name name = nullptr;
    VK_DEVICE_FUNCTIONS(DECLARE)
    #undef DECLARE

    ~Resources()
    {
        if (device && DeviceWaitIdle) DeviceWaitIdle(device);
        swapchain.reset();
        for (auto& slot : slots)
        {
            slot.renderer.reset();
            if (slot.acquired) DestroySemaphore(device, slot.acquired, nullptr);
            if (slot.fence) DestroyFence(device, slot.fence, nullptr);
            if (slot.pool) DestroyCommandPool(device, slot.pool, nullptr);
        }
        // Keep the process-pinned VkDevice, VkInstance, and vulkan-1.dll alive
        // across DirectDraw mode switches (menu <-> skirmish): destroying and
        // recreating VkDevice mid-process crashes third-party Vulkan overlay
        // hooks such as RTSSHooks.dll (RivaTuner Statistics Server) on the
        // second vkCreateDevice call.
    }

    bool Fail(const char* reason) { failureReason = reason; return false; }

    bool Start(HWND window, bool vsync)
    {
        acquireTimeout = 50000000;
        PinnedRuntime* rt = nullptr;
        if (!AcquireSharedDevice(rt, failureReason))
            return false;
        instance = rt->instance;
        device = rt->device;
        queue = rt->queue;
        properties = rt->properties;
        #define LOAD(name) name = reinterpret_cast<PFN_vk##name>(rt->getDevice(device, "vk" #name)); if (!name) return Fail("device proc vk" #name " missing");
        VK_DEVICE_FUNCTIONS(LOAD)
        #undef LOAD

        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = rt->family;
        const VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        const VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for (auto& slot : slots)
        {
            if (CreateCommandPool(device, &poolInfo, nullptr, &slot.pool) != VK_SUCCESS) return Fail("CreateCommandPool failed");
            VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            commandInfo.commandPool = slot.pool;
            commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            commandInfo.commandBufferCount = 1;
            if (AllocateCommandBuffers(device, &commandInfo, &slot.commands) != VK_SUCCESS ||
                CreateFence(device, &fenceInfo, nullptr, &slot.fence) != VK_SUCCESS ||
                CreateSemaphore(device, &semInfo, nullptr, &slot.acquired) != VK_SUCCESS) return Fail("command/sync creation failed");
            slot.renderer.reset(new WorldRenderer(device, rt->getDevice, rt->memory, properties.limits, rt->depth));
        }
        swapchain.reset(new Swapchain(instance, rt->getInstance, rt->adapter, device, rt->getDevice, rt->family, queue, window, vsync));
        if (swapchain->Rebuild() != VK_SUCCESS) return Fail("swapchain rebuild failed");
        failureReason = "none";
        return true;
    }

    VkResult RebuildSwapchain()
    {
        if (DeviceWaitIdle(device) != VK_SUCCESS)
            return VK_ERROR_DEVICE_LOST;
        for (auto& slot : slots)
            slot.submitted = false;
        return swapchain->Rebuild();
    }
    #undef VK_DEVICE_FUNCTIONS
};

LiveDevice::LiveDevice(HWND window, bool vsync) : resources(new Resources)
{
    resources->ready = resources->Start(window, vsync);
}
LiveDevice::~LiveDevice() = default;
bool LiveDevice::Ready() const { return resources->ready; }
const char* LiveDevice::FailureReason() const { return resources->failureReason; }
const char* LiveDevice::DeviceName() const { return resources->properties.deviceName; }
const char* LiveDevice::PresentModeName() const { return resources->swapchain ? resources->swapchain->PresentModeName() : "NONE"; }
bool LiveDevice::Busy() const
{
    const auto& r = *resources;
    const auto& slot = r.slots[r.nextSlot];
    return slot.submitted && r.GetFenceStatus(r.device, slot.fence) == VK_NOT_READY;
}
const VkPhysicalDeviceLimits& LiveDevice::Limits() const { return resources->properties.limits; }

FrameResult LiveDevice::Present(const IndexedFrameView& base, const WorldLayers* layers, VkExtent2D output, const RECT& viewport, uint32_t filterMode)
{
    auto& r = *resources;
    if (!r.ready) return FrameResult::Failed;
    auto& slot = r.slots[r.nextSlot];
    if (slot.submitted)
    {
        auto status = r.GetFenceStatus(r.device, slot.fence);
        if (status == VK_NOT_READY)
            status = r.WaitForFences(r.device, 1, &slot.fence, VK_TRUE, 50000000);
        if (status == VK_TIMEOUT || status == VK_NOT_READY) return FrameResult::Retry;
        if (status != VK_SUCCESS) return FrameResult::Failed;
        slot.submitted = false;
    }
    if (r.ResetCommandPool(r.device, slot.pool, 0) != VK_SUCCESS ||
        r.ResetFences(r.device, 1, &slot.fence) != VK_SUCCESS)
        return FrameResult::Failed;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (r.BeginCommandBuffer(slot.commands, &begin) != VK_SUCCESS)
        return FrameResult::Failed;
    RecordedWorld frame{};
    if (!slot.renderer->Record(slot.commands, base, output, layers, frame, filterMode))
    {
        slot.renderer->FinishSubmit(false);
        return FrameResult::Failed;
    }
    const auto status = r.swapchain->Present(slot.commands, slot.fence, slot.acquired, frame.color,
        frame.layout, frame.producer, frame.written, slot.submitted, &viewport, r.acquireTimeout);
    slot.renderer->FinishSubmit(slot.submitted);
    if (slot.submitted)
        r.nextSlot = (r.nextSlot + 1) % Resources::SlotCount;
    if (status == VK_SUCCESS || status == VK_SUBOPTIMAL_KHR)
        return FrameResult::Presented;
    if (status == VK_NOT_READY || status == VK_TIMEOUT)
        return FrameResult::Retry;
    if (status == VK_ERROR_OUT_OF_DATE_KHR)
    {
        const auto rebuilt = r.RebuildSwapchain();
        return rebuilt == VK_SUCCESS || rebuilt == VK_NOT_READY ? FrameResult::Retry : FrameResult::Failed;
    }
    return FrameResult::Failed;
}

bool IsIntegratedOnlyGpu()
{
    PinnedRuntime* rt = nullptr;
    const char* reason = nullptr;
    if (!AcquireSharedDevice(rt, reason) || !rt) return false;
    return rt->properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
}
}

#endif // HARDWARE_RENDERER_ENABLE

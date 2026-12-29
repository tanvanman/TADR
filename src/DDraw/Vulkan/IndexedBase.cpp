#include "../config.h"
#if HARDWARE_RENDERER_ENABLE
#include "IndexedBase.h"

#include <cstring>

#include "IndexedBase.spv.h"
#include "ScaleBase.spv.h"

namespace TDrawVulkan
{
namespace
{
    constexpr VkFormat ColorFormat = VK_FORMAT_R8G8B8A8_UNORM;
    constexpr VkDeviceSize PaletteBytes = 256 * sizeof(uint32_t);

    bool SameExtent(VkExtent2D a, VkExtent2D b)
    {
        return a.width == b.width && a.height == b.height;
    }

    uint32_t Workgroups(uint32_t pixels)
    {
        return (pixels + 7) / 8;
    }
}

struct IndexedBase::Resources
{
    #define VULKAN_BASE_FUNCTIONS(X) \
        X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) \
        X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) \
        X(AllocateMemory) X(FreeMemory) X(BindBufferMemory) X(BindImageMemory) \
        X(MapMemory) X(UnmapMemory) X(CreateImageView) X(DestroyImageView) \
        X(CreateSampler) X(DestroySampler) X(CreateDescriptorPool) X(DestroyDescriptorPool) \
        X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) \
        X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
        X(CreatePipelineLayout) X(DestroyPipelineLayout) \
        X(CreateShaderModule) X(DestroyShaderModule) X(CreateComputePipelines) X(DestroyPipeline) \
        X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdPipelineBarrier) X(CmdDispatch)

    #define DECLARE(name) PFN_vk##name name = nullptr;
    VULKAN_BASE_FUNCTIONS(DECLARE)
    #undef DECLARE

    struct Image
    {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };

    struct Pass
    {
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memoryProperties;
    VkPhysicalDeviceLimits limits;
    bool ready = false;
    Pass decode, scale;
    VkDescriptorPool descriptors = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkBuffer upload = VK_NULL_HANDLE;
    VkDeviceMemory uploadMemory = VK_NULL_HANDLE;
    uint8_t* mapped = nullptr;
    Image source, scaled;
    VkExtent2D sourceSize = {}, outputSize = {};

    Resources(VkDevice dev, PFN_vkGetDeviceProcAddr getProc,
        const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& physicalLimits)
        : device(dev), memoryProperties(memory), limits(physicalLimits)
    {
        if (!device || !getProc)
            return;
        #define LOAD(name) name = reinterpret_cast<PFN_vk##name>(getProc(device, "vk" #name)); if (!name) return;
        VULKAN_BASE_FUNCTIONS(LOAD)
        #undef LOAD
        ready = Initialize();
    }
    #undef VULKAN_BASE_FUNCTIONS

    ~Resources()
    {
        ClearImages();
        if (descriptors) DestroyDescriptorPool(device, descriptors, nullptr);
        if (sampler) DestroySampler(device, sampler, nullptr);
        DestroyPass(scale);
        DestroyPass(decode);
    }

    void DestroyPass(Pass& pass)
    {
        if (pass.pipeline) DestroyPipeline(device, pass.pipeline, nullptr);
        if (pass.layout) DestroyPipelineLayout(device, pass.layout, nullptr);
        if (pass.setLayout) DestroyDescriptorSetLayout(device, pass.setLayout, nullptr);
    }

    bool CreatePass(Pass& pass, VkDescriptorType input, const uint32_t* shader, size_t bytes, uint32_t pushBytes = 0)
    {
        VkDescriptorSetLayoutBinding bindings[] = {
            {0, input, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
        };
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 2;
        setInfo.pBindings = bindings;
        if (CreateDescriptorSetLayout(device, &setInfo, nullptr, &pass.setLayout) != VK_SUCCESS)
            return false;

        VkPushConstantRange pushRange{VK_SHADER_STAGE_COMPUTE_BIT, 0, pushBytes};
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &pass.setLayout;
        if (pushBytes)
        {
            layoutInfo.pushConstantRangeCount = 1;
            layoutInfo.pPushConstantRanges = &pushRange;
        }
        if (CreatePipelineLayout(device, &layoutInfo, nullptr, &pass.layout) != VK_SUCCESS)
            return false;

        VkShaderModuleCreateInfo shaderInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        shaderInfo.codeSize = bytes;
        shaderInfo.pCode = shader;
        VkShaderModule module = VK_NULL_HANDLE;
        if (CreateShaderModule(device, &shaderInfo, nullptr, &module) != VK_SUCCESS)
            return false;

        VkComputePipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pipelineInfo.layout = pass.layout;
        pipelineInfo.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipelineInfo.stage.module = module;
        pipelineInfo.stage.pName = "main";
        const auto result = CreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pass.pipeline);
        DestroyShaderModule(device, module, nullptr);
        return result == VK_SUCCESS;
    }

    bool Initialize()
    {
        if (!CreatePass(decode, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, IndexedBaseSpirv, sizeof(IndexedBaseSpirv), sizeof(uint32_t)) ||
            !CreatePass(scale, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, ScaleBaseSpirv, sizeof(ScaleBaseSpirv), sizeof(uint32_t)))
            return false;

        VkDescriptorPoolSize poolSizes[] = {
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2}
        };
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 2;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = poolSizes;
        if (CreateDescriptorPool(device, &poolInfo, nullptr, &descriptors) != VK_SUCCESS)
            return false;

        VkDescriptorSetLayout layouts[] = {decode.setLayout, scale.setLayout};
        VkDescriptorSet sets[2] = {};
        VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        setInfo.descriptorPool = descriptors;
        setInfo.descriptorSetCount = 2;
        setInfo.pSetLayouts = layouts;
        if (AllocateDescriptorSets(device, &setInfo, sets) != VK_SUCCESS)
            return false;
        decode.set = sets[0];
        scale.set = sets[1];

        VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        return CreateSampler(device, &samplerInfo, nullptr, &sampler) == VK_SUCCESS;
    }

    bool Allocate(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags flags, VkDeviceMemory& memory)
    {
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = requirements.size;
        for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i)
        {
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (memoryProperties.memoryTypes[i].propertyFlags & flags) == flags)
            {
                info.memoryTypeIndex = i;
                return AllocateMemory(device, &info, nullptr, &memory) == VK_SUCCESS;
            }
        }
        return false;
    }

    bool CreateUpload(VkDeviceSize bytes)
    {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if (CreateBuffer(device, &info, nullptr, &upload) != VK_SUCCESS)
            return false;
        VkMemoryRequirements requirements;
        GetBufferMemoryRequirements(device, upload, &requirements);
        void* data = nullptr;
        if (!Allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uploadMemory) ||
            BindBufferMemory(device, upload, uploadMemory, 0) != VK_SUCCESS ||
            MapMemory(device, uploadMemory, 0, bytes, 0, &data) != VK_SUCCESS)
            return false;
        mapped = static_cast<uint8_t*>(data);
        return true;
    }

    bool CreateColor(Image& image, VkExtent2D size)
    {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = ColorFormat;
        info.extent = {size.width, size.height, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (CreateImage(device, &info, nullptr, &image.image) != VK_SUCCESS)
            return false;
        VkMemoryRequirements requirements;
        GetImageMemoryRequirements(device, image.image, &requirements);
        if (!Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, image.memory) ||
            BindImageMemory(device, image.image, image.memory, 0) != VK_SUCCESS)
            return false;
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = ColorFormat;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        return CreateImageView(device, &view, nullptr, &image.view) == VK_SUCCESS;
    }

    void ClearImages()
    {
        for (auto image : {&scaled, &source})
        {
            if (image->view) DestroyImageView(device, image->view, nullptr);
            if (image->image) DestroyImage(device, image->image, nullptr);
            if (image->memory) FreeMemory(device, image->memory, nullptr);
            *image = {};
        }
        if (mapped) UnmapMemory(device, uploadMemory);
        if (upload) DestroyBuffer(device, upload, nullptr);
        if (uploadMemory) FreeMemory(device, uploadMemory, nullptr);
        mapped = nullptr;
        upload = VK_NULL_HANDLE;
        uploadMemory = VK_NULL_HANDLE;
        sourceSize = {};
        outputSize = {};
    }

    bool Resize(VkExtent2D input, VkExtent2D output, VkDeviceSize bytes, bool scaling)
    {
        if (SameExtent(input, sourceSize) && SameExtent(output, outputSize) && scaling == (scaled.image != VK_NULL_HANDLE))
            return true;

        ClearImages();
        if (!CreateUpload(bytes) || !CreateColor(source, input) || (scaling && !CreateColor(scaled, output)))
        {
            ClearImages();
            return false;
        }
        sourceSize = input;
        outputSize = output;

        VkDescriptorBufferInfo bufferInfo{upload, 0, bytes};
        VkDescriptorImageInfo decodeOutput{VK_NULL_HANDLE, source.view, VK_IMAGE_LAYOUT_GENERAL};
        VkDescriptorImageInfo scaleInput{sampler, source.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo scaleOutput{VK_NULL_HANDLE, scaled.view, VK_IMAGE_LAYOUT_GENERAL};
        const VkWriteDescriptorSet writes[] = {
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, decode.set, 0, 0, 1,
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bufferInfo, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, decode.set, 1, 0, 1,
                VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &decodeOutput, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, scale.set, 0, 0, 1,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &scaleInput, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, scale.set, 1, 0, 1,
                VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &scaleOutput, nullptr, nullptr}
        };
        UpdateDescriptorSets(device, scaling ? 4 : 2, writes, 0, nullptr);
        return true;
    }

    bool ValidExtent(VkExtent2D extent) const
    {
        return extent.width && extent.height &&
            extent.width <= limits.maxImageDimension2D && extent.height <= limits.maxImageDimension2D &&
            Workgroups(extent.width) <= limits.maxComputeWorkGroupCount[0] &&
            Workgroups(extent.height) <= limits.maxComputeWorkGroupCount[1];
    }

    void Transition(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout,
        VkImageLayout newLayout, VkPipelineStageFlags from, VkAccessFlags write, VkAccessFlags access)
    {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcAccessMask = write;
        barrier.dstAccessMask = access;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        CmdPipelineBarrier(cmd, from, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    void Dispatch(VkCommandBuffer cmd, const Pass& pass, const Image& image, VkExtent2D size,
        const uint32_t* push = nullptr)
    {
        Transition(cmd, image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_ACCESS_SHADER_WRITE_BIT);
        CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pass.pipeline);
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pass.layout, 0, 1, &pass.set, 0, nullptr);
        if (push)
            CmdPushConstants(cmd, pass.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t), push);
        CmdDispatch(cmd, Workgroups(size.width), Workgroups(size.height), 1);
    }
};

IndexedBase::IndexedBase(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
    const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits)
    : resources(new Resources(device, getProc, memory, limits))
{
}

IndexedBase::~IndexedBase() = default;

bool IndexedBase::Record(VkCommandBuffer cmd, const IndexedFrameView& frame,
    VkExtent2D output, BaseImage& result, uint32_t filterMode, bool zeroBaseAlpha)
{
    result = {};
    auto& r = *resources;
    if (!cmd || !r.ready || !frame.indices || !frame.palette ||
        !r.ValidExtent(frame.size) || !r.ValidExtent(output))
        return false;

    const bool runScale = !SameExtent(frame.size, output) || filterMode == 4u;
    const auto area = VkDeviceSize(frame.size.width) * frame.size.height;
    const VkDeviceSize padded = (area + 3) & ~VkDeviceSize(3);
    if (PaletteBytes + padded > r.limits.maxStorageBufferRange ||
        !r.Resize(frame.size, output, PaletteBytes + padded, runScale))
        return false;

    std::memcpy(r.mapped, frame.palette, size_t(PaletteBytes));
    std::memcpy(r.mapped + PaletteBytes, frame.indices, size_t(area));
    std::memset(r.mapped + PaletteBytes + area, 0, size_t(padded - area));
    const uint32_t decodeFlags = (!runScale && zeroBaseAlpha) ? 1u : 0u;
    r.Dispatch(cmd, r.decode, r.source, frame.size, &decodeFlags);

    if (!runScale)
    {
        result = {r.source.image, r.source.view, output};
    }
    else
    {
        r.Transition(cmd, r.source.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        const uint32_t scaleFlags = (filterMode & 255u) | (zeroBaseAlpha ? 256u : 0u);
        r.Dispatch(cmd, r.scale, r.scaled, output, &scaleFlags);
        result = {r.scaled.image, r.scaled.view, output};
    }
    return true;
}
}

#endif // HARDWARE_RENDERER_ENABLE

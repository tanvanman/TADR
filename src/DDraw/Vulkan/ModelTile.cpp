#include "../config.h"
#if HARDWARE_RENDERER_ENABLE
#include "ModelTile.h"

#include <cstring>
#include <cstddef>
#include <algorithm>
#include <unordered_map>

#include "ModelTile.vert.spv.h"
#include "ModelTile.frag.spv.h"

namespace TDrawVulkan
{
namespace
{
    constexpr VkFormat ColorFormat = VK_FORMAT_R8G8B8A8_UNORM;
    constexpr size_t PaletteBytes = 256 * sizeof(uint32_t);
    constexpr size_t ShadeBytes = 256 * 32;
    constexpr size_t WaterBytes = 256;
    constexpr uint32_t NoOffset = UINT32_MAX;

    struct DrawHeader
    {
        uint32_t boneBase;   // uint index into FrameData
        uint32_t flagBase;   // uint index into FrameData
        uint32_t palBase;    // uint index into FrameData
        uint32_t shadeOff;   // byte offset into FrameData
        uint32_t waterOff;   // byte offset into FrameData
        uint32_t atlasOff;   // byte offset into FrameData (src=0) or CachedData (src=1)
        uint32_t atlasSrc;   // 0=FrameData, 1=CachedData
        uint32_t depthBiasBits; // float bits added to heightKey (0 for normal draws)
    };
    static_assert(sizeof(DrawHeader) == 32, "DrawHeader layout");

    VkDeviceSize AlignUp(VkDeviceSize value, VkDeviceSize alignment)
    {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    uint32_t AlignStep(uint32_t value, uint32_t step)
    {
        return (value + step - 1) & ~(step - 1);
    }
}

struct ModelTile::Resources
{
    #define MODEL_FUNCTIONS(X) \
        X(CreateBuffer) X(DestroyBuffer) X(BindBufferMemory) X(GetBufferMemoryRequirements) \
        X(CreateImage) X(DestroyImage) X(BindImageMemory) X(GetImageMemoryRequirements) \
        X(AllocateMemory) X(FreeMemory) X(MapMemory) X(UnmapMemory) X(CreateImageView) X(DestroyImageView) \
        X(CreateRenderPass) X(DestroyRenderPass) X(CreateFramebuffer) X(DestroyFramebuffer) \
        X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) \
        X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
        X(CreateShaderModule) X(DestroyShaderModule) X(CreateGraphicsPipelines) X(DestroyPipeline) \
        X(CmdCopyBuffer) X(CmdPipelineBarrier) \
        X(CmdBeginRenderPass) X(CmdEndRenderPass) X(CmdBindPipeline) X(CmdBindVertexBuffers) \
        X(CmdSetViewport) X(CmdSetScissor) X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdDraw)
    #define DECLARE(name) PFN_vk##name name = nullptr;
    MODEL_FUNCTIONS(DECLARE)
    #undef DECLARE

    struct Image
    {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };
    struct CachedMesh
    {
        VkDeviceSize vertexOffset = 0;
        uint32_t atlasByteOffset = 0;
        size_t vertexBytes = 0;
        size_t atlasBytes = 0;
    };
    struct PendingCopy
    {
        VkBufferCopy region;
    };
    struct DrawBinding
    {
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceSize vertexOffset = 0;
        VkDeviceSize animOffset = 0;
    };
    struct TableKey
    {
        const void* ptr;
        uint64_t hash;
        size_t bytes;
        uint32_t offset;
    };

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memoryProperties;
    VkPhysicalDeviceLimits limits;
    VkFormat depthFormat;
    size_t vertexUploadBytes = 0;
    bool ready = false;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline ordinary = VK_NULL_HANDLE, buildDepth = VK_NULL_HANDLE, buildColor = VK_NULL_HANDLE, attachedShadow = VK_NULL_HANDLE;
    Image color, depth;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkExtent2D targetSize = {};

    // Per-frame host-visible staging/pose/frame-data buffer.
    VkBuffer storage = VK_NULL_HANDLE;
    VkDeviceMemory storageMemory = VK_NULL_HANDLE;
    uint8_t* mapped = nullptr;
    VkDeviceSize capacity = 0;

    // Persistent device-local GPU cache for immutable mesh vertices and 3DO atlases.
    VkBuffer meshCache = VK_NULL_HANDLE;
    VkDeviceMemory meshCacheMemory = VK_NULL_HANDLE;
    VkDeviceSize meshCacheCapacity = 0;
    VkDeviceSize meshCacheUsed = 0;
    bool meshCacheFailed = false;
    std::unordered_map<uint64_t, CachedMesh> cachedMeshes;
    std::vector<std::pair<uint64_t, CachedMesh>> stagedCacheMeshes;
    VkDeviceSize stagedCacheUsed = 0;
    bool hasStagedCache = false;
    bool meshCacheResetPending = false;
    uint32_t meshCacheResetCooldown = 0;

    // Reusable per-frame scratch containers to avoid steady-state heap churn.
    std::vector<DrawHeader> headers;
    std::vector<DrawBinding> drawBindings;
    std::vector<PendingCopy> pendingCopies;
    std::vector<TableKey> palettes, shades, waters;
    std::unordered_map<const void*, std::pair<VkDeviceSize, size_t>> frameVertices;
    std::unordered_map<const void*, std::pair<uint32_t, size_t>> frameAtlases;
    VkBuffer boundFrameBuffer = VK_NULL_HANDLE;
    VkDeviceSize boundFrameRange = 0;
    VkBuffer boundCacheBuffer = VK_NULL_HANDLE;

    Resources(VkDevice dev, PFN_vkGetDeviceProcAddr getProc,
        const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& physicalLimits, VkFormat depth)
        : device(dev), memoryProperties(memory), limits(physicalLimits), depthFormat(depth)
    {
        if (!device || !getProc || (depthFormat != VK_FORMAT_D24_UNORM_S8_UINT && depthFormat != VK_FORMAT_D32_SFLOAT))
            return;
        #define LOAD(name) name = reinterpret_cast<PFN_vk##name>(getProc(device, "vk" #name)); if (!name) return;
        MODEL_FUNCTIONS(LOAD)
        #undef LOAD
        ready = Initialize();
    }
    #undef MODEL_FUNCTIONS

    ~Resources()
    {
        ClearTarget();
        ClearStorage();
        ClearMeshCache();
        for (auto pipeline : {ordinary, buildDepth, buildColor, attachedShadow})
            if (pipeline) DestroyPipeline(device, pipeline, nullptr);
        if (layout) DestroyPipelineLayout(device, layout, nullptr);
        if (pool) DestroyDescriptorPool(device, pool, nullptr);
        if (setLayout) DestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (renderPass) DestroyRenderPass(device, renderPass, nullptr);
    }

    bool Initialize()
    {
        VkAttachmentDescription attachments[2]{};
        attachments[0].format = ColorFormat;
        attachments[1].format = depthFormat;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        for (auto& attachment : attachments)
        {
            attachment.samples = VK_SAMPLE_COUNT_1_BIT;
            attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        const VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        const VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;
        subpass.pDepthStencilAttachment = &depthRef;
        VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        pass.attachmentCount = 2;
        pass.pAttachments = attachments;
        pass.subpassCount = 1;
        pass.pSubpasses = &subpass;
        if (CreateRenderPass(device, &pass, nullptr, &renderPass) != VK_SUCCESS) return false;

        constexpr auto stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        const VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, stages, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
        };
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 2;
        setInfo.pBindings = bindings;
        if (CreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout) != VK_SUCCESS) return false;
        const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        if (CreateDescriptorPool(device, &poolInfo, nullptr, &pool) != VK_SUCCESS) return false;
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &setLayout;
        if (AllocateDescriptorSets(device, &allocate, &set) != VK_SUCCESS) return false;
        const VkPushConstantRange constants{stages, 0, sizeof(ModelTileParams)};
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &constants;
        return CreatePipelineLayout(device, &layoutInfo, nullptr, &layout) == VK_SUCCESS && BuildPipelines();
    }

    VkShaderModule Shader(const uint32_t* code, size_t bytes)
    {
        VkShaderModule shader = VK_NULL_HANDLE;
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = bytes;
        info.pCode = code;
        if (CreateShaderModule(device, &info, nullptr, &shader) != VK_SUCCESS) return VK_NULL_HANDLE;
        return shader;
    }

    bool BuildPipelines()
    {
        const auto vertex = Shader(ModelTileVertexSpirv, sizeof(ModelTileVertexSpirv));
        const auto fragment = Shader(ModelTileFragmentSpirv, sizeof(ModelTileFragmentSpirv));
        const bool result = vertex && fragment &&
            BuildPipeline(vertex, fragment, true, true, VK_COMPARE_OP_LESS_OR_EQUAL, false, ordinary) &&
            BuildPipeline(vertex, fragment, true, false, VK_COMPARE_OP_LESS_OR_EQUAL, false, buildDepth) &&
            BuildPipeline(vertex, fragment, false, true, VK_COMPARE_OP_LESS_OR_EQUAL, false, buildColor) &&
            BuildPipeline(vertex, fragment, true, true, VK_COMPARE_OP_LESS, true, attachedShadow);
        if (vertex) DestroyShaderModule(device, vertex, nullptr);
        if (fragment) DestroyShaderModule(device, fragment, nullptr);
        return result;
    }

    bool BuildPipeline(VkShaderModule vertex, VkShaderModule fragment, bool depthWrite, bool colorWrite,
        VkCompareOp depthOp, bool premultipliedBlend, VkPipeline& result)
    {
        using V = GpuModels::Vertex;
        const VkPipelineShaderStageCreateInfo stages[] = {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", nullptr}
        };
        const VkVertexInputBindingDescription binding{0, sizeof(V), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(V, position)},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(V, normal)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(V, u)},
            {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(V, qx)},
            {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(V, rx)},
            {5, 0, VK_FORMAT_R32_SFLOAT, offsetof(V, textured)},
            {6, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(V, bary)},
            {7, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(V, boundary)}
        };
        VkPipelineVertexInputStateCreateInfo inputs{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        inputs.vertexBindingDescriptionCount = 1;
        inputs.pVertexBindingDescriptions = &binding;
        inputs.vertexAttributeDescriptionCount = uint32_t(sizeof(attributes) / sizeof(attributes[0]));
        inputs.pVertexAttributeDescriptions = attributes;
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.cullMode = VK_CULL_MODE_BACK_BIT;
        raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo testing{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        testing.depthTestEnable = VK_TRUE;
        testing.depthWriteEnable = depthWrite;
        testing.depthCompareOp = depthOp;
        VkPipelineColorBlendAttachmentState blend{};
        if (colorWrite) blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (premultipliedBlend)
        {
            blend.blendEnable = VK_TRUE;
            blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blend.colorBlendOp = VK_BLEND_OP_ADD;
            blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blend.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blending.attachmentCount = 1;
        blending.pAttachments = &blend;
        const VkDynamicState modes[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = modes;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &inputs;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pDepthStencilState = &testing;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = layout;
        info.renderPass = renderPass;
        return CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &result) == VK_SUCCESS;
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

    bool CreateTarget(Image& image, VkExtent2D size, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect)
    {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {size.width, size.height, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = usage;
        if (CreateImage(device, &info, nullptr, &image.image) != VK_SUCCESS) return false;
        VkMemoryRequirements requirements;
        GetImageMemoryRequirements(device, image.image, &requirements);
        if (!Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, image.memory) ||
            BindImageMemory(device, image.image, image.memory, 0) != VK_SUCCESS)
            return false;
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {aspect, 0, 1, 0, 1};
        return CreateImageView(device, &view, nullptr, &image.view) == VK_SUCCESS;
    }

    void ClearTarget()
    {
        if (framebuffer) DestroyFramebuffer(device, framebuffer, nullptr);
        framebuffer = VK_NULL_HANDLE;
        for (auto* image : {&color, &depth})
        {
            if (image->view) DestroyImageView(device, image->view, nullptr);
            if (image->image) DestroyImage(device, image->image, nullptr);
            if (image->memory) FreeMemory(device, image->memory, nullptr);
            *image = {};
        }
        targetSize = {};
    }

    bool Resize(VkExtent2D size, bool exact)
    {
        if (!exact && size.width <= targetSize.width && size.height <= targetSize.height)
            return true;
        if (exact && targetSize.width == size.width && targetSize.height == size.height)
            return true;
        VkExtent2D allocate = size;
        if (!exact)
        {
            const uint32_t maxW = (std::min)(limits.maxImageDimension2D, limits.maxFramebufferWidth);
            const uint32_t maxH = (std::min)(limits.maxImageDimension2D, limits.maxFramebufferHeight);
            allocate.width = (std::min)(maxW, (std::max)(targetSize.width, AlignStep(size.width, 512)));
            allocate.height = (std::min)(maxH, (std::max)(targetSize.height, AlignStep(size.height, 512)));
        }
        ClearTarget();
        VkImageAspectFlags aspects = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (depthFormat == VK_FORMAT_D24_UNORM_S8_UINT) aspects |= VK_IMAGE_ASPECT_STENCIL_BIT;
        if (!CreateTarget(color, allocate, ColorFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT) ||
            !CreateTarget(depth, allocate, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, aspects))
        {
            ClearTarget();
            return false;
        }
        const VkImageView views[] = {color.view, depth.view};
        VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        info.renderPass = renderPass;
        info.attachmentCount = 2;
        info.pAttachments = views;
        info.width = allocate.width;
        info.height = allocate.height;
        info.layers = 1;
        if (CreateFramebuffer(device, &info, nullptr, &framebuffer) != VK_SUCCESS)
        {
            ClearTarget();
            return false;
        }
        targetSize = allocate;
        return true;
    }

    void ClearStorage()
    {
        if (mapped) UnmapMemory(device, storageMemory);
        if (storage) DestroyBuffer(device, storage, nullptr);
        if (storageMemory) FreeMemory(device, storageMemory, nullptr);
        mapped = nullptr;
        storage = VK_NULL_HANDLE;
        storageMemory = VK_NULL_HANDLE;
        capacity = 0;
        boundFrameBuffer = VK_NULL_HANDLE;
        boundFrameRange = 0;
    }

    bool EnsureStorage(VkDeviceSize size)
    {
        if (size <= capacity) return true;
        const VkDeviceSize grown = (std::max)(AlignUp(size, 65536), (std::min)(VkDeviceSize(64 * 1024 * 1024), capacity * 2));
        ClearStorage();
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = grown;
        info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (CreateBuffer(device, &info, nullptr, &storage) != VK_SUCCESS) return false;
        VkMemoryRequirements requirements;
        GetBufferMemoryRequirements(device, storage, &requirements);
        void* data = nullptr;
        if (!Allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, storageMemory) ||
            BindBufferMemory(device, storage, storageMemory, 0) != VK_SUCCESS ||
            MapMemory(device, storageMemory, 0, grown, 0, &data) != VK_SUCCESS)
        {
            ClearStorage();
            return false;
        }
        mapped = static_cast<uint8_t*>(data);
        capacity = grown;
        return true;
    }

    void ClearMeshCache()
    {
        if (meshCache) DestroyBuffer(device, meshCache, nullptr);
        if (meshCacheMemory) FreeMemory(device, meshCacheMemory, nullptr);
        meshCache = VK_NULL_HANDLE;
        meshCacheMemory = VK_NULL_HANDLE;
        meshCacheCapacity = 0;
        meshCacheUsed = 0;
        meshCacheResetPending = false;
        meshCacheResetCooldown = 0;
        cachedMeshes.clear();
        stagedCacheMeshes.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
        boundCacheBuffer = VK_NULL_HANDLE;
    }

    void CommitCache()
    {
        if (!hasStagedCache) return;
        for (const auto& kv : stagedCacheMeshes)
            cachedMeshes.emplace(kv.first, kv.second);
        meshCacheUsed = stagedCacheUsed;
        stagedCacheMeshes.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
    }

    void DiscardCache()
    {
        stagedCacheMeshes.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
    }

    bool EnsureMeshCache()
    {
        if (meshCache) return true;
        if (meshCacheFailed) return false;
        const VkDeviceSize limit = (std::min)(VkDeviceSize(limits.maxStorageBufferRange), VkDeviceSize(32 * 1024 * 1024));
        for (VkDeviceSize trySize : {limit, limit / 2})
        {
            if (trySize < 4 * 1024 * 1024) continue;
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = trySize;
            info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            if (CreateBuffer(device, &info, nullptr, &meshCache) != VK_SUCCESS) continue;
            VkMemoryRequirements req{};
            GetBufferMemoryRequirements(device, meshCache, &req);
            if (Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, meshCacheMemory) &&
                BindBufferMemory(device, meshCache, meshCacheMemory, 0) == VK_SUCCESS)
            {
                meshCacheCapacity = trySize;
                meshCacheUsed = 0;
                return true;
            }
            ClearMeshCache();
        }
        meshCacheFailed = true;
        return false;
    }

    static uint64_t QuickHash(const void* data, size_t bytes)
    {
        const auto* p = static_cast<const uint8_t*>(data);
        uint64_t h = 14695981039346656037ull;
        const size_t step = bytes > 512 ? bytes / 64 : 1;
        for (size_t i = 0; i < bytes; i += step)
        {
            h ^= p[i];
            h *= 1099511628211ull;
        }
        return h;
    }

    bool PrepareInputs(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws)
    {
        constexpr VkDeviceSize capacityLimit = 64 * 1024 * 1024;
        const VkDeviceSize maxRange = (std::min)(VkDeviceSize(limits.maxStorageBufferRange), capacityLimit);
        headers.clear();
        drawBindings.clear();
        pendingCopies.clear();
        stagedCacheMeshes.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
        palettes.clear();
        shades.clear();
        waters.clear();
        frameVertices.clear();
        frameAtlases.clear();
        headers.resize(draws.size());
        drawBindings.resize(draws.size());
        vertexUploadBytes = 0;

        // Safe to reset the per-slot cache here: LiveDevice::Present has
        // already waited for this slot's fence before recording this frame.
        if (meshCacheResetCooldown > 0) --meshCacheResetCooldown;
        if (meshCacheResetPending && meshCacheResetCooldown == 0)
        {
            cachedMeshes.clear();
            meshCacheUsed = 0;
            meshCacheResetPending = false;
            meshCacheResetCooldown = 120;
        }

        // First pass: calculate total frame buffer size and reserve persistent mesh cache entries.
        VkDeviceSize frameUsed = VkDeviceSize(draws.size()) * sizeof(DrawHeader);
        struct StagedTable { const void* data; size_t bytes; VkDeviceSize offset; };
        struct StagedMeshUpload { uint64_t serial; const void* vertices; size_t vertexBytes; const void* atlas; size_t atlasBytes; VkDeviceSize cacheVertexOffset; VkDeviceSize cacheAtlasOffset; };
        std::vector<StagedTable> stagedTables;
        std::vector<StagedMeshUpload> newCacheMeshes;
        std::unordered_map<uint64_t, CachedMesh> pendingCacheMeshes;
        VkDeviceSize tentativeCacheUsed = meshCacheUsed;
        VkDeviceSize frameStagedMeshBytes = 0;
        constexpr VkDeviceSize kMaxMeshStagePerFrame = 8 * 1024 * 1024;

        auto findOrAddTable = [&](std::vector<TableKey>& list, const void* ptr, size_t bytes, uint32_t& outOffset) -> bool
        {
            if (!ptr || !bytes) { outOffset = NoOffset; return true; }
            for (const auto& entry : list)
            {
                if (entry.ptr == ptr && entry.bytes == bytes) { outOffset = entry.offset; return true; }
            }
            const uint64_t h = QuickHash(ptr, bytes);
            for (const auto& entry : list)
            {
                if (entry.bytes == bytes && entry.hash == h && std::memcmp(entry.ptr, ptr, bytes) == 0)
                {
                    outOffset = entry.offset;
                    return true;
                }
            }
            const VkDeviceSize aligned = AlignUp(frameUsed, 4);
            if (aligned + bytes > maxRange) return false;
            outOffset = static_cast<uint32_t>(aligned);
            list.push_back({ptr, h, bytes, outOffset});
            stagedTables.push_back({ptr, bytes, aligned});
            frameUsed = AlignUp(aligned + bytes, 4);
            return true;
        };

        for (size_t n = 0; n < draws.size(); ++n)
        {
            const auto& model = draws[n].model;
            auto& header = headers[n];
            header = {};
            header.shadeOff = NoOffset;
            header.waterOff = NoOffset;
            header.atlasOff = NoOffset;
            std::memcpy(&header.depthBiasBits, &model.depthBias, sizeof(header.depthBiasBits));

            // Pack only this model's actual bones and flags.
            const VkDeviceSize boneOffset = AlignUp(frameUsed, 16);
            const size_t boneBytes = size_t(model.boneCount) * sizeof(UnitPose::Matrix);
            const VkDeviceSize flagOffset = boneOffset + boneBytes;
            const size_t flagBytes = size_t(model.boneCount) * sizeof(float);
            if (flagOffset + flagBytes > maxRange) return false;
            header.boneBase = static_cast<uint32_t>(boneOffset / 4);
            header.flagBase = static_cast<uint32_t>(flagOffset / 4);
            frameUsed = AlignUp(flagOffset + flagBytes, 4);

            uint32_t palByteOffset = NoOffset;
            if (!findOrAddTable(palettes, model.palette, PaletteBytes, palByteOffset)) return false;
            header.palBase = palByteOffset / 4;
            if (model.params.flags[0] && !findOrAddTable(shades, model.shadeTable, ShadeBytes, header.shadeOff)) return false;
            if (model.params.flags[2] == 2 && !findOrAddTable(waters, model.waterTable, WaterBytes, header.waterOff)) return false;

            const size_t vertexBytes = size_t(model.vertexCount) * sizeof(GpuModels::Vertex);
            const size_t atlasBytes = size_t(model.params.atlas[0]) * model.params.atlas[1];

            bool inPersistentCache = false;
            if (model.meshSerial != 0 && EnsureMeshCache())
            {
                auto it = cachedMeshes.find(model.meshSerial);
                if (it != cachedMeshes.end() && it->second.vertexBytes == vertexBytes && it->second.atlasBytes == atlasBytes)
                {
                    drawBindings[n] = {meshCache, it->second.vertexOffset};
                    header.atlasOff = it->second.atlasByteOffset;
                    header.atlasSrc = 1;
                    inPersistentCache = true;
                }
                else if (it == cachedMeshes.end())
                {
                    auto pit = pendingCacheMeshes.find(model.meshSerial);
                    if (pit != pendingCacheMeshes.end() && pit->second.vertexBytes == vertexBytes && pit->second.atlasBytes == atlasBytes)
                    {
                        drawBindings[n] = {meshCache, pit->second.vertexOffset};
                        header.atlasOff = pit->second.atlasByteOffset;
                        header.atlasSrc = 1;
                        inPersistentCache = true;
                    }
                    else if (pit == pendingCacheMeshes.end())
                    {
                        const VkDeviceSize cacheVertOff = AlignUp(tentativeCacheUsed, 16);
                        const VkDeviceSize cacheAtlasOff = AlignUp(cacheVertOff + vertexBytes, 4);
                        const VkDeviceSize cacheEnd = AlignUp(cacheAtlasOff + atlasBytes, 16);
                        if (cacheEnd <= meshCacheCapacity && cacheAtlasOff + atlasBytes <= UINT32_MAX)
                        {
                            const VkDeviceSize meshBytes = vertexBytes + atlasBytes;
                            if (frameStagedMeshBytes + meshBytes <= kMaxMeshStagePerFrame)
                            {
                                CachedMesh entry{cacheVertOff, static_cast<uint32_t>(cacheAtlasOff), vertexBytes, atlasBytes};
                                pendingCacheMeshes.emplace(model.meshSerial, entry);
                                tentativeCacheUsed = cacheEnd;
                                frameStagedMeshBytes += meshBytes;
                                newCacheMeshes.push_back({model.meshSerial, model.vertices, vertexBytes, model.atlas, atlasBytes, cacheVertOff, cacheAtlasOff});
                                drawBindings[n] = {meshCache, cacheVertOff};
                                header.atlasOff = entry.atlasByteOffset;
                                header.atlasSrc = 1;
                                inPersistentCache = true;
                            }
                        }
                        else if (meshCacheResetCooldown == 0)
                        {
                            meshCacheResetPending = true;
                        }
                    }
                }
            }

            if (!inPersistentCache)
            {
                header.atlasSrc = 0;
                if (atlasBytes)
                {
                    auto ait = frameAtlases.find(model.atlas);
                    if (ait != frameAtlases.end())
                    {
                        if (ait->second.second != atlasBytes) return false;
                        header.atlasOff = ait->second.first;
                    }
                    else
                    {
                        const VkDeviceSize atlasOff = AlignUp(frameUsed, 4);
                        if (atlasOff + atlasBytes > maxRange) return false;
                        header.atlasOff = static_cast<uint32_t>(atlasOff);
                        frameAtlases.emplace(model.atlas, std::make_pair(header.atlasOff, atlasBytes));
                        stagedTables.push_back({model.atlas, atlasBytes, atlasOff});
                        frameUsed = AlignUp(atlasOff + atlasBytes, 4);
                    }
                }
            }
        }

        const VkDeviceSize shaderDataBytes = AlignUp((std::max)(frameUsed, VkDeviceSize(16)), 16);
        if (shaderDataBytes > maxRange) return false;

        // Place per-frame vertices, animated face vertices, and one-time staging uploads for newly cached meshes after shaderDataBytes.
        VkDeviceSize totalBytes = shaderDataBytes;
        for (size_t n = 0; n < draws.size(); ++n)
        {
            const auto& model = draws[n].model;
            if (drawBindings[n].vertexBuffer == VK_NULL_HANDLE && model.vertexCount > 0)
            {
                const size_t vertexBytes = size_t(model.vertexCount) * sizeof(GpuModels::Vertex);
                auto vit = frameVertices.find(model.vertices);
                if (vit != frameVertices.end())
                {
                    if (vit->second.second != vertexBytes) return false;
                    drawBindings[n].vertexOffset = vit->second.first;
                }
                else
                {
                    const VkDeviceSize vOff = AlignUp(totalBytes, 16);
                    if (vOff + vertexBytes > capacityLimit) return false;
                    frameVertices.emplace(model.vertices, std::make_pair(vOff, vertexBytes));
                    drawBindings[n].vertexOffset = vOff;
                    vertexUploadBytes += vertexBytes;
                    totalBytes = vOff + vertexBytes;
                }
            }
            if (model.animVertexCount > 0)
            {
                const size_t animBytes = size_t(model.animVertexCount) * sizeof(GpuModels::Vertex);
                auto ait = frameVertices.find(model.animVertices);
                if (ait != frameVertices.end())
                {
                    if (ait->second.second != animBytes) return false;
                    drawBindings[n].animOffset = ait->second.first;
                }
                else
                {
                    const VkDeviceSize aOff = AlignUp(totalBytes, 16);
                    if (aOff + animBytes > capacityLimit) return false;
                    frameVertices.emplace(model.animVertices, std::make_pair(aOff, animBytes));
                    drawBindings[n].animOffset = aOff;
                    vertexUploadBytes += animBytes;
                    totalBytes = aOff + animBytes;
                }
            }
        }

        // Reserve staging space for newly cached meshes (uploaded once to DEVICE_LOCAL meshCache).
        struct CopyJob { const void* src; size_t bytes; VkDeviceSize stageOff; VkDeviceSize dstOff; };
        std::vector<CopyJob> copyJobs;
        copyJobs.reserve(newCacheMeshes.size() * 2);
        for (const auto& m : newCacheMeshes)
        {
            if (m.vertexBytes)
            {
                const VkDeviceSize sOff = AlignUp(totalBytes, 16);
                if (sOff + m.vertexBytes > capacityLimit) return false;
                copyJobs.push_back({m.vertices, m.vertexBytes, sOff, m.cacheVertexOffset});
                vertexUploadBytes += m.vertexBytes;
                totalBytes = sOff + m.vertexBytes;
            }
            if (m.atlasBytes)
            {
                const VkDeviceSize sOff = AlignUp(totalBytes, 4);
                if (sOff + m.atlasBytes > capacityLimit) return false;
                copyJobs.push_back({m.atlas, m.atlasBytes, sOff, m.cacheAtlasOffset});
                totalBytes = sOff + m.atlasBytes;
            }
        }

        if (totalBytes > capacityLimit || !EnsureStorage(totalBytes))
            return false;

        // Write headers, bones/flags, deduplicated tables, frame vertices, and one-time cache staging.
        std::memcpy(mapped, headers.data(), headers.size() * sizeof(DrawHeader));
        for (size_t n = 0; n < draws.size(); ++n)
        {
            const auto& model = draws[n].model;
            const auto& h = headers[n];
            std::memcpy(mapped + size_t(h.boneBase) * 4, model.bones, size_t(model.boneCount) * sizeof(UnitPose::Matrix));
            if (model.params.flags[1] == 2u)
            {
                // Retail 0x459200 -> 0x45A470 builds mobile/air silhouette shadows
                // strictly from the cached body bitmap (piece flags & 2), so
                // dont-cache pieces (e.g. transport load-range circles) never cast
                // a shadow. Zero their per-draw bone copy in FrameData.
                auto* dstBones = reinterpret_cast<UnitPose::Matrix*>(mapped + size_t(h.boneBase) * 4);
                for (uint32_t b = 0; b < model.boneCount; ++b)
                    if (model.shadeFlags[b] < 2.0f)
                        dstBones[b].fill(0.0f);
            }
            std::memcpy(mapped + size_t(h.flagBase) * 4, model.shadeFlags, size_t(model.boneCount) * sizeof(float));
            if (drawBindings[n].vertexBuffer == VK_NULL_HANDLE)
                drawBindings[n].vertexBuffer = storage;
        }
        for (const auto& t : stagedTables)
            std::memcpy(mapped + t.offset, t.data, t.bytes);
        for (const auto& kv : frameVertices)
            std::memcpy(mapped + kv.second.first, kv.first, kv.second.second);

        if (!copyJobs.empty())
        {
            stagedCacheMeshes.reserve(pendingCacheMeshes.size());
            for (const auto& kv : pendingCacheMeshes)
                stagedCacheMeshes.emplace_back(kv.first, kv.second);
            stagedCacheUsed = tentativeCacheUsed;
            hasStagedCache = true;
            pendingCopies.reserve(copyJobs.size());
            for (const auto& job : copyJobs)
            {
                std::memcpy(mapped + job.stageOff, job.src, job.bytes);
                pendingCopies.push_back({{job.stageOff, job.dstOff, job.bytes}});
            }
            std::vector<VkBufferCopy> regions;
            regions.reserve(pendingCopies.size());
            for (const auto& p : pendingCopies) regions.push_back(p.region);
            CmdCopyBuffer(cmd, storage, meshCache, uint32_t(regions.size()), regions.data());
            VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = meshCache;
            barrier.offset = 0;
            barrier.size = meshCacheCapacity;
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                0, 0, nullptr, 1, &barrier, 0, nullptr);
        }

        const VkBuffer activeCache = meshCache ? meshCache : storage;
        const VkDeviceSize activeCacheRange = meshCache ? meshCacheCapacity : shaderDataBytes;
        if (boundFrameBuffer != storage || boundFrameRange < shaderDataBytes || boundCacheBuffer != activeCache)
        {
            const VkDeviceSize bindRange = (std::min)(capacity, maxRange);
            const VkDescriptorBufferInfo buffers[] = {
                {storage, 0, bindRange},
                {activeCache, 0, activeCacheRange}
            };
            const VkWriteDescriptorSet writes[] = {
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
                    VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[0], nullptr},
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1,
                    VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[1], nullptr}
            };
            UpdateDescriptorSets(device, 2, writes, 0, nullptr);
            boundFrameBuffer = storage;
            boundFrameRange = bindRange;
            boundCacheBuffer = activeCache;
        }
        return true;
    }

    void DrawRange(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws, size_t firstDraw, size_t drawCount)
    {
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        VkPipeline currentPipeline = VK_NULL_HANDLE;
        VkBuffer currentVb = VK_NULL_HANDLE;
        VkDeviceSize currentVbOffset = UINT64_MAX;
        auto bindPipeline = [&](VkPipeline pipe)
        {
            if (currentPipeline != pipe)
            {
                CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                currentPipeline = pipe;
            }
        };
        const size_t endDraw = firstDraw + drawCount;
        for (size_t n = firstDraw; n < endDraw; ++n)
        {
            const auto& item = draws[n];
            const auto& model = item.model;
            const auto& region = item.region;
            const auto& view = item.viewport.extent.width ? item.viewport : region;
            const VkViewport viewport{float(view.offset.x), float(view.offset.y),
                float(view.extent.width), float(view.extent.height), 0, 1};
            CmdSetViewport(cmd, 0, 1, &viewport);
            CmdSetScissor(cmd, 0, 1, &region);
            const auto& vb = drawBindings[n];
            auto bindVb = [&](VkBuffer buf, VkDeviceSize off)
            {
                if (currentVb != buf || currentVbOffset != off)
                {
                    CmdBindVertexBuffers(cmd, 0, 1, &buf, &off);
                    currentVb = buf;
                    currentVbOffset = off;
                }
            };
            auto params = model.params;
            params.atlas[3] = static_cast<uint32_t>(n);
            auto emit = [&](uint32_t stage)
            {
                params.atlas[2] = stage;
                CmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                    0, sizeof(params), &params);
                if (model.vertexCount)
                {
                    bindVb(vb.vertexBuffer, vb.vertexOffset);
                    CmdDraw(cmd, model.vertexCount, 1, 0, 0);
                }
                if (model.animVertexCount)
                {
                    bindVb(storage, vb.animOffset);
                    CmdDraw(cmd, model.animVertexCount, 1, 0, 0);
                }
            };
            bindPipeline(model.constructing ? buildDepth : (model.params.flags[1] == 3u ? attachedShadow : ordinary));
            emit(model.attached ? 3u : 0u);
            if (model.constructing)
            {
                bindPipeline(buildColor);
                emit(1);
                emit(2);
            }
        }
    }

    bool PrepareInternal(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws,
        VkExtent2D size, bool exact, BaseImage& result)
    {
        result = {};
        if (!ready || !cmd || draws.empty() || draws.size() > 65536 || !size.width || !size.height ||
            size.width > limits.maxFramebufferWidth || size.height > limits.maxFramebufferHeight)
            return false;
        for (const auto& draw : draws)
        {
            const auto& model = draw.model;
            const auto& region = draw.region;
            const auto& view = draw.viewport.extent.width ? draw.viewport : region;
            const uint64_t totalVerts = uint64_t(model.vertexCount) + uint64_t(model.animVertexCount);
            if (!totalVerts || totalVerts > 262144 ||
                (model.vertexCount && (!model.vertices || model.vertexCount % 3)) ||
                (model.animVertexCount && (!model.animVertices || model.animVertexCount % 3)) ||
                !model.bones || !model.shadeFlags || !model.boneCount || model.boneCount > 256 || !model.palette ||
                (model.params.flags[0] && !model.shadeTable) || (model.params.flags[2] == 2 && !model.waterTable) ||
                model.params.atlas[0] > 2048 || model.params.atlas[1] > 8192 ||
                (model.params.atlas[0] && model.params.atlas[1] && !model.atlas) ||
                region.offset.x < 0 || region.offset.y < 0 || !region.extent.width || !region.extent.height ||
                uint64_t(region.offset.x) + region.extent.width > size.width ||
                uint64_t(region.offset.y) + region.extent.height > size.height ||
                view.extent.width > limits.maxViewportDimensions[0] || !view.extent.height ||
                view.extent.height > limits.maxViewportDimensions[1] ||
                float(view.offset.x) < limits.viewportBoundsRange[0] ||
                float(view.offset.y) < limits.viewportBoundsRange[0] ||
                float(view.offset.x) + view.extent.width > limits.viewportBoundsRange[1] ||
                float(view.offset.y) + view.extent.height > limits.viewportBoundsRange[1])
                return false;
        }
        try
        {
            if (!Resize(size, exact) || !PrepareInputs(cmd, draws))
                return false;
        }
        catch (const std::bad_alloc&)
        {
            return false;
        }
        result = {color.image, color.view, exact ? size : targetSize};
        return true;
    }

    void RecordReuseBarrierInternal(VkCommandBuffer cmd, bool fromShaderRead)
    {
        if (!ready || !cmd || !color.image || !depth.image) return;
        VkImageAspectFlags depthAspects = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (depthFormat == VK_FORMAT_D24_UNORM_S8_UINT) depthAspects |= VK_IMAGE_ASPECT_STENCIL_BIT;
        VkImageMemoryBarrier barriers[2]{};
        barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barriers[0].srcAccessMask = fromShaderRead ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barriers[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barriers[0].oldLayout = fromShaderRead ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barriers[0].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barriers[0].image = color.image;
        barriers[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

        barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barriers[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        barriers[1].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        barriers[1].oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        barriers[1].newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barriers[1].image = depth.image;
        barriers[1].subresourceRange = {depthAspects, 0, 1, 0, 1};

        const VkPipelineStageFlags colorSrcStage = fromShaderRead
            ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
            : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        CmdPipelineBarrier(cmd,
            colorSrcStage | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            0, 0, nullptr, 0, nullptr, 2, barriers);
    }

    bool RecordPassInternal(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws,
        uint32_t firstDraw, uint32_t drawCount, VkExtent2D passSize)
    {
        if (!ready || !cmd || !framebuffer || !drawCount ||
            uint64_t(firstDraw) + drawCount > draws.size() ||
            uint64_t(firstDraw) + drawCount > drawBindings.size() ||
            !passSize.width || !passSize.height ||
            passSize.width > targetSize.width || passSize.height > targetSize.height)
            return false;
        VkClearValue clear[2]{};
        clear[1].depthStencil.depth = 1.0f;
        VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        pass.renderPass = renderPass;
        pass.framebuffer = framebuffer;
        pass.renderArea = {{0, 0}, passSize};
        pass.clearValueCount = 2;
        pass.pClearValues = clear;
        CmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
        DrawRange(cmd, draws, firstDraw, drawCount);
        CmdEndRenderPass(cmd);
        return true;
    }

    bool RecordInternal(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws,
        VkExtent2D size, bool exact, BaseImage& result)
    {
        if (!PrepareInternal(cmd, draws, size, exact, result))
            return false;
        if (!RecordPassInternal(cmd, draws, 0, static_cast<uint32_t>(draws.size()), size))
        {
            result = {};
            return false;
        }
        return true;
    }
};

ModelTile::ModelTile(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
    const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits, VkFormat depthFormat)
    : resources(new Resources(device, getProc, memory, limits, depthFormat))
{
}

ModelTile::~ModelTile() = default;

size_t ModelTile::LastVertexUploadBytes() const { return resources->vertexUploadBytes; }

bool ModelTile::Record(VkCommandBuffer cmd, const ModelTileView& model, VkExtent2D size, BaseImage& result)
{
    return resources->RecordInternal(cmd, {{model, {{0, 0}, size}}}, size, true, result);
}

bool ModelTile::RecordAtlas(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws,
    VkExtent2D size, BaseImage& result)
{
    return resources->RecordInternal(cmd, draws, size, false, result);
}

bool ModelTile::PrepareAtlas(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws,
    VkExtent2D maxSize, BaseImage& result)
{
    return resources->PrepareInternal(cmd, draws, maxSize, false, result);
}

void ModelTile::RecordAtlasReuseBarrier(VkCommandBuffer cmd, bool fromShaderRead)
{
    resources->RecordReuseBarrierInternal(cmd, fromShaderRead);
}

bool ModelTile::RecordAtlasPass(VkCommandBuffer cmd, const std::vector<ModelTileDraw>& draws,
    uint32_t firstDraw, uint32_t drawCount, VkExtent2D passSize)
{
    return resources->RecordPassInternal(cmd, draws, firstDraw, drawCount, passSize);
}

void ModelTile::CommitCache() { resources->CommitCache(); }
void ModelTile::DiscardCache() { resources->DiscardCache(); }
}

#endif // HARDWARE_RENDERER_ENABLE

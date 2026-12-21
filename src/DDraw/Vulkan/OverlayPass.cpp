#include "../config.h"
#if HARDWARE_RENDERER_ENABLE
#include "OverlayPass.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "OverlayPass.vert.spv.h"
#include "OverlayPass.frag.spv.h"
#include "OverlayAtlas.frag.spv.h"
#include "FogPass.comp.spv.h"

namespace TDrawVulkan
{
namespace
{
    struct OverlayCommand
    {
        float rect[4];
        float endpoints[4];
        uint32_t options[4];   // kind, maskOff, spriteOff, flags(bits0-1=maskMode, bit2=spriteCached)
        uint32_t material[4];
        float sourceTile[4];
        uint32_t maskInfo[4];  // mode1: l,t,r,b; mode2: rowBytes,0,0,0
    };
    static_assert(sizeof(OverlayCommand) == 96, "Overlay shader layout");
    constexpr uint32_t NoData = UINT32_MAX;
    constexpr VkDeviceSize PaletteBytes = 256 * sizeof(uint32_t);
    constexpr VkDeviceSize BlendBytes = 256 * 4 * sizeof(float);

    VkDeviceSize Align(VkDeviceSize bytes, VkDeviceSize alignment)
    {
        return (bytes + alignment - 1) & ~(alignment - 1);
    }
}

struct OverlayPass::Resources
{
    #define OVERLAY_FUNCTIONS(X) \
        X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(AllocateMemory) X(FreeMemory) \
        X(BindBufferMemory) X(MapMemory) X(UnmapMemory) X(CreateRenderPass) X(DestroyRenderPass) \
        X(CreateFramebuffer) X(DestroyFramebuffer) X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) \
        X(CreateDescriptorPool) X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
        X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateShaderModule) X(DestroyShaderModule) \
        X(CreateSampler) X(DestroySampler) X(CmdCopyBuffer) \
        X(CreateGraphicsPipelines) X(CreateComputePipelines) X(DestroyPipeline) X(CmdPipelineBarrier) X(CmdBeginRenderPass) \
        X(CmdEndRenderPass) X(CmdBindPipeline) X(CmdSetViewport) X(CmdSetScissor) \
        X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdDraw) X(CmdDispatch)
    #define DECLARE(name) PFN_vk##name name = nullptr;
    OVERLAY_FUNCTIONS(DECLARE)
    #undef DECLARE

    struct UploadSpan { uint32_t offset; size_t bytes; };
    struct CachedSprite { uint32_t offset; size_t bytes; };

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memoryProperties;
    VkPhysicalDeviceLimits limits;
    bool ready = false;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkImageView framebufferView = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptors = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipeline lightPipeline = VK_NULL_HANDLE;
    VkPipeline atlasPipeline = VK_NULL_HANDLE;
    VkSampler atlasSampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout fogSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet fogSet = VK_NULL_HANDLE;
    VkPipelineLayout fogLayout = VK_NULL_HANDLE;
    VkPipeline fogPipeline = VK_NULL_HANDLE;

    // Per-frame host-visible command + staging buffer.
    VkBuffer upload = VK_NULL_HANDLE;
    VkDeviceMemory uploadMemory = VK_NULL_HANDLE;
    VkDeviceSize capacity = 0;
    uint8_t* mapped = nullptr;

    // Persistent device-local GPU cache for immutable sprite pixel arrays.
    VkBuffer spriteCache = VK_NULL_HANDLE;
    VkDeviceMemory spriteCacheMemory = VK_NULL_HANDLE;
    VkDeviceSize spriteCacheCapacity = 0;
    VkDeviceSize spriteCacheUsed = 0;
    bool spriteCacheFailed = false;
    std::unordered_map<uint64_t, CachedSprite> cachedSprites;
    std::vector<std::pair<uint64_t, CachedSprite>> stagedCacheSprites;
    VkDeviceSize stagedCacheUsed = 0;
    bool hasStagedCache = false;

    // Reusable per-frame containers.
    std::unordered_map<const void*, UploadSpan> pieces;
    std::vector<OverlayCommand> entries;

    Resources(VkDevice dev, PFN_vkGetDeviceProcAddr getProc,
        const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& physicalLimits)
        : device(dev), memoryProperties(memory), limits(physicalLimits)
    {
        if (!device || !getProc)
            return;
        #define LOAD(name) name = reinterpret_cast<PFN_vk##name>(getProc(device, "vk" #name)); if (!name) return;
        OVERLAY_FUNCTIONS(LOAD)
        #undef LOAD
        ready = Initialize();
    }
    #undef OVERLAY_FUNCTIONS

    ~Resources()
    {
        ClearTarget();
        ClearUpload();
        ClearSpriteCache();
        if (fogPipeline) DestroyPipeline(device, fogPipeline, nullptr);
        if (fogLayout) DestroyPipelineLayout(device, fogLayout, nullptr);
        if (atlasPipeline) DestroyPipeline(device, atlasPipeline, nullptr);
        if (lightPipeline) DestroyPipeline(device, lightPipeline, nullptr);
        if (pipeline) DestroyPipeline(device, pipeline, nullptr);
        if (layout) DestroyPipelineLayout(device, layout, nullptr);
        if (descriptors) DestroyDescriptorPool(device, descriptors, nullptr);
        if (atlasSampler) DestroySampler(device, atlasSampler, nullptr);
        if (fogSetLayout) DestroyDescriptorSetLayout(device, fogSetLayout, nullptr);
        if (setLayout) DestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (renderPass) DestroyRenderPass(device, renderPass, nullptr);
    }

    bool Allocate(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags flags, VkDeviceMemory& memory)
    {
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        for (uint32_t type = 0; type < memoryProperties.memoryTypeCount; ++type)
        {
            if ((requirements.memoryTypeBits & (1u << type)) &&
                (memoryProperties.memoryTypes[type].propertyFlags & flags) == flags)
            {
                allocation.memoryTypeIndex = type;
                return AllocateMemory(device, &allocation, nullptr, &memory) == VK_SUCCESS;
            }
        }
        return false;
    }

    bool Initialize()
    {
        VkAttachmentDescription attachment{};
        attachment.format = VK_FORMAT_R8G8B8A8_UNORM;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        VkRenderPassCreateInfo passInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        passInfo.attachmentCount = 1;
        passInfo.pAttachments = &attachment;
        passInfo.subpassCount = 1;
        passInfo.pSubpasses = &subpass;
        if (CreateRenderPass(device, &passInfo, nullptr, &renderPass) != VK_SUCCESS)
            return false;

        VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
        };
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 4;
        setInfo.pBindings = bindings;
        if (CreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout) != VK_SUCCESS)
            return false;
        VkDescriptorSetLayoutBinding fogBindings[] = {
            {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
        };
        VkDescriptorSetLayoutCreateInfo fogSetInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        fogSetInfo.bindingCount = 4;
        fogSetInfo.pBindings = fogBindings;
        if (CreateDescriptorSetLayout(device, &fogSetInfo, nullptr, &fogSetLayout) != VK_SUCCESS)
            return false;

        VkDescriptorPoolSize poolSizes[] = {
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 6},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1}
        };
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 2;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = poolSizes;
        if (CreateDescriptorPool(device, &poolInfo, nullptr, &descriptors) != VK_SUCCESS)
            return false;
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = descriptors;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &setLayout;
        if (AllocateDescriptorSets(device, &allocate, &set) != VK_SUCCESS)
            return false;
        allocate.pSetLayouts = &fogSetLayout;
        if (AllocateDescriptorSets(device, &allocate, &fogSet) != VK_SUCCESS)
            return false;
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (CreateSampler(device, &sampler, nullptr, &atlasSampler) != VK_SUCCESS)
            return false;
        const VkPushConstantRange extent{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 2};
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &extent;
        if (CreatePipelineLayout(device, &layoutInfo, nullptr, &layout) != VK_SUCCESS)
            return false;
        const VkPushConstantRange fogPush{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t) * 3 + sizeof(float) * 2};
        VkPipelineLayoutCreateInfo fogLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        fogLayoutInfo.setLayoutCount = 1;
        fogLayoutInfo.pSetLayouts = &fogSetLayout;
        fogLayoutInfo.pushConstantRangeCount = 1;
        fogLayoutInfo.pPushConstantRanges = &fogPush;
        return CreatePipelineLayout(device, &fogLayoutInfo, nullptr, &fogLayout) == VK_SUCCESS && BuildPipeline();
    }

    bool Shader(VkShaderModule& out, const uint32_t* source, size_t bytes)
    {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = bytes;
        info.pCode = source;
        return CreateShaderModule(device, &info, nullptr, &out) == VK_SUCCESS;
    }

    bool BuildPipeline()
    {
        VkShaderModule vertex = VK_NULL_HANDLE, fragment = VK_NULL_HANDLE, resolve = VK_NULL_HANDLE;
        if (!Shader(vertex, OverlayVertexSpirv, sizeof(OverlayVertexSpirv)))
            return false;
        if (!Shader(fragment, OverlayFragmentSpirv, sizeof(OverlayFragmentSpirv)))
        {
            DestroyShaderModule(device, vertex, nullptr);
            return false;
        }

        VkPipelineShaderStageCreateInfo stages[] = {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", nullptr}
        };
        VkPipelineVertexInputStateCreateInfo inputs{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blending.attachmentCount = 1;
        blending.pAttachments = &blend;
        VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = states;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &inputs;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = layout;
        info.renderPass = renderPass;
        bool good = CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) == VK_SUCCESS;
        if (good)
        {
            good = Shader(resolve, OverlayAtlasSpirv, sizeof(OverlayAtlasSpirv));
            if (good)
            {
                stages[1].module = resolve;
                good = CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &atlasPipeline) == VK_SUCCESS;
                stages[1].module = fragment;
            }
        }
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        if (good)
            good = CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &lightPipeline) == VK_SUCCESS;
        VkShaderModule fogShader = VK_NULL_HANDLE;
        if (good)
        {
            good = Shader(fogShader, FogComputeSpirv, sizeof(FogComputeSpirv));
            if (good)
            {
                VkComputePipelineCreateInfo comp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
                comp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, fogShader, "main", nullptr};
                comp.layout = fogLayout;
                good = CreateComputePipelines(device, VK_NULL_HANDLE, 1, &comp, nullptr, &fogPipeline) == VK_SUCCESS;
            }
        }
        if (fogShader) DestroyShaderModule(device, fogShader, nullptr);
        if (resolve) DestroyShaderModule(device, resolve, nullptr);
        DestroyShaderModule(device, fragment, nullptr);
        DestroyShaderModule(device, vertex, nullptr);
        return good;
    }

    void ClearTarget()
    {
        if (framebuffer) DestroyFramebuffer(device, framebuffer, nullptr);
        framebuffer = VK_NULL_HANDLE;
        framebufferView = VK_NULL_HANDLE;
    }

    bool SetTarget(const BaseImage& target)
    {
        if (framebufferView == target.view)
            return true;
        ClearTarget();
        VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        info.renderPass = renderPass;
        info.attachmentCount = 1;
        info.pAttachments = &target.view;
        info.width = target.size.width;
        info.height = target.size.height;
        info.layers = 1;
        if (CreateFramebuffer(device, &info, nullptr, &framebuffer) != VK_SUCCESS)
            return false;
        framebufferView = target.view;
        return true;
    }

    void ClearUpload()
    {
        if (mapped) UnmapMemory(device, uploadMemory);
        if (upload) DestroyBuffer(device, upload, nullptr);
        if (uploadMemory) FreeMemory(device, uploadMemory, nullptr);
        mapped = nullptr;
        upload = VK_NULL_HANDLE;
        uploadMemory = VK_NULL_HANDLE;
        capacity = 0;
    }

    bool CreateUpload(VkDeviceSize size)
    {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (CreateBuffer(device, &info, nullptr, &upload) != VK_SUCCESS)
            return false;
        VkMemoryRequirements requirements;
        GetBufferMemoryRequirements(device, upload, &requirements);
        constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        void* data = nullptr;
        if (!Allocate(requirements, flags, uploadMemory) ||
            BindBufferMemory(device, upload, uploadMemory, 0) != VK_SUCCESS ||
            MapMemory(device, uploadMemory, 0, size, 0, &data) != VK_SUCCESS)
            return false;
        mapped = static_cast<uint8_t*>(data);
        capacity = size;
        return true;
    }

    void ClearSpriteCache()
    {
        if (spriteCache) DestroyBuffer(device, spriteCache, nullptr);
        if (spriteCacheMemory) FreeMemory(device, spriteCacheMemory, nullptr);
        spriteCache = VK_NULL_HANDLE;
        spriteCacheMemory = VK_NULL_HANDLE;
        spriteCacheCapacity = 0;
        spriteCacheUsed = 0;
        cachedSprites.clear();
        stagedCacheSprites.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
    }

    void CommitCache()
    {
        if (!hasStagedCache) return;
        for (const auto& kv : stagedCacheSprites)
            cachedSprites.emplace(kv.first, kv.second);
        spriteCacheUsed = stagedCacheUsed;
        stagedCacheSprites.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
    }

    void DiscardCache()
    {
        stagedCacheSprites.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
    }

    bool EnsureSpriteCache()
    {
        if (spriteCache) return true;
        if (spriteCacheFailed) return false;
        const VkDeviceSize limit = (std::min)(VkDeviceSize(limits.maxStorageBufferRange), VkDeviceSize(16 * 1024 * 1024));
        for (VkDeviceSize trySize : {limit, limit / 2})
        {
            if (trySize < 4 * 1024 * 1024) continue;
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = trySize;
            info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            if (CreateBuffer(device, &info, nullptr, &spriteCache) != VK_SUCCESS) continue;
            VkMemoryRequirements req{};
            GetBufferMemoryRequirements(device, spriteCache, &req);
            if (Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, spriteCacheMemory) &&
                BindBufferMemory(device, spriteCache, spriteCacheMemory, 0) == VK_SUCCESS)
            {
                spriteCacheCapacity = trySize;
                spriteCacheUsed = 0;
                return true;
            }
            ClearSpriteCache();
        }
        spriteCacheFailed = true;
        return false;
    }

    bool Upload(VkCommandBuffer cmd, const BaseImage& target, const std::vector<Overlay>& overlays, const uint32_t* palette, const BaseImage* atlas)
    {
        const VkDeviceSize commands = VkDeviceSize(overlays.size()) * sizeof(OverlayCommand);
        const VkDeviceSize dataStart = Align(commands, limits.minStorageBufferOffsetAlignment);
        VkDeviceSize dataBytes = PaletteBytes;
        constexpr VkDeviceSize byteLimit = 32 * 1024 * 1024;
        pieces.clear();
        entries.clear();
        stagedCacheSprites.clear();
        stagedCacheUsed = 0;
        hasStagedCache = false;
        entries.reserve(overlays.size());
        bool anyFog = false;

        struct StagedSprite { uint64_t serial; const void* src; size_t bytes; VkDeviceSize dstOff; };
        std::vector<StagedSprite> newSprites;
        std::unordered_map<uint64_t, CachedSprite> pendingSprites;
        VkDeviceSize tentativeCacheUsed = spriteCacheUsed;

        auto reserve = [&](const void* source, size_t bytes, uint32_t& offset)
        {
            offset = NoData;
            if (!source) return true;
            const auto old = pieces.find(source);
            if (old != pieces.end())
            {
                offset = old->second.offset;
                return old->second.bytes == bytes;
            }
            if (dataBytes + bytes > byteLimit) return false;
            offset = static_cast<uint32_t>(dataBytes);
            pieces.emplace(source, UploadSpan{offset, bytes});
            dataBytes += Align(bytes, 4);
            return true;
        };

        for (const auto& draw : overlays)
        {
            if (!draw.width || !draw.height || draw.width > 8192 || draw.height > 8192 ||
                !std::isfinite(draw.x) || !std::isfinite(draw.y) ||
                static_cast<uint32_t>(draw.kind) > static_cast<uint32_t>(OverlayKind::GraySprite))
                return false;
            const size_t area = size_t(draw.width) * draw.height;
            uint32_t maskMode = draw.maskMode;
            if (maskMode == 0 && draw.mask != nullptr)
                maskMode = 3; // Legacy 8-bit mask compatibility for replay fixtures.
            OverlayCommand command = {
                {float(draw.x), float(draw.y), float(draw.width), float(draw.height)},
                {draw.x0, draw.y0, draw.x1, draw.y1},
                {static_cast<uint32_t>(draw.kind), NoData, NoData, maskMode & 3u},
                {}, {},
                {draw.maskRect[0], draw.maskRect[1], draw.maskRect[2], draw.maskRect[3]}
            };
            if (maskMode == 2)
            {
                const size_t rowBytes = draw.maskRect[0] ? draw.maskRect[0] : (draw.width + 7) / 8;
                command.maskInfo[0] = static_cast<uint32_t>(rowBytes);
                if (!draw.mask || !reserve(draw.mask, rowBytes * draw.height, command.options[1]))
                    return false;
            }
            else if (maskMode == 3)
            {
                if (!reserve(draw.mask, area, command.options[1]))
                    return false;
            }

            if (draw.kind == OverlayKind::Line)
            {
                if (!std::isfinite(draw.x0) || !std::isfinite(draw.y0) || !std::isfinite(draw.x1) ||
                    !std::isfinite(draw.y1))
                    return false;
                command.material[0] = draw.rgba;
                command.material[1] = draw.antialias;
            }
            else if (draw.kind == OverlayKind::Model)
            {
                const auto& tile = draw.tile;
                const auto& source = draw.sourceTile;
                if (!atlas || !tile.extent.width || !tile.extent.height || tile.offset.x < 0 || tile.offset.y < 0 ||
                    uint64_t(tile.offset.x) + tile.extent.width >= atlas->size.width ||
                    uint64_t(tile.offset.y) + tile.extent.height >= atlas->size.height ||
                    source.offset.x < 0 || source.offset.y < 0 ||
                    uint64_t(source.offset.x) + tile.extent.width > source.extent.width ||
                    uint64_t(source.offset.y) + tile.extent.height > source.extent.height ||
                    !std::isfinite(draw.opacity) || draw.opacity < 0 || draw.opacity > 1 ||
                    !std::isfinite(draw.travelX) || !std::isfinite(draw.travelY))
                    return false;
                command.endpoints[0] = float(tile.offset.x);
                command.endpoints[1] = float(tile.offset.y);
                command.endpoints[2] = float(tile.extent.width);
                command.endpoints[3] = float(tile.extent.height);
                command.sourceTile[0] = float(draw.sourceTile.offset.x);
                command.sourceTile[1] = float(draw.sourceTile.offset.y);
                command.sourceTile[2] = float(draw.sourceTile.extent.width);
                command.sourceTile[3] = float(draw.sourceTile.extent.height);
                command.material[0] = draw.clipTravel;
                std::memcpy(&command.material[1], &draw.opacity, sizeof(float));
                std::memcpy(&command.material[2], &draw.travelX, sizeof(float));
                std::memcpy(&command.material[3], &draw.travelY, sizeof(float));
            }
            else if (draw.kind == OverlayKind::Polygon)
            {
                if (draw.colorIndex > 255) return false;
                for (int k = 0; k < 6; ++k)
                    if (!std::isfinite(draw.quadVerts[k])) return false;
                command.endpoints[0] = draw.quadVerts[0];
                command.endpoints[1] = draw.quadVerts[1];
                command.endpoints[2] = draw.quadVerts[2];
                command.endpoints[3] = draw.quadVerts[3];
                command.sourceTile[0] = draw.quadVerts[4];
                command.sourceTile[1] = draw.quadVerts[5];
                command.material[0] = draw.colorIndex;
            }
            else if (draw.kind == OverlayKind::TexturedQuad)
            {
                if (!draw.sprite || !draw.spriteWidth || !draw.spriteHeight ||
                    draw.spriteWidth > 2048 || draw.spriteHeight > 2048)
                    return false;
                for (int k = 0; k < 8; ++k)
                    if (!std::isfinite(draw.quadVerts[k])) return false;
                const size_t spriteArea = size_t(draw.spriteWidth) * draw.spriteHeight;
                bool spriteCached = false;
                if (draw.spriteSerial != 0 && EnsureSpriteCache())
                {
                    auto it = cachedSprites.find(draw.spriteSerial);
                    if (it != cachedSprites.end() && it->second.bytes == spriteArea)
                    {
                        command.options[2] = it->second.offset;
                        command.options[3] |= 4u;
                        spriteCached = true;
                    }
                    else if (it == cachedSprites.end())
                    {
                        auto pit = pendingSprites.find(draw.spriteSerial);
                        if (pit != pendingSprites.end() && pit->second.bytes == spriteArea)
                        {
                            command.options[2] = pit->second.offset;
                            command.options[3] |= 4u;
                            spriteCached = true;
                        }
                        else if (pit == pendingSprites.end())
                        {
                            const VkDeviceSize aligned = Align(tentativeCacheUsed, 4);
                            const VkDeviceSize padded = Align(spriteArea, 4);
                            if (aligned + padded <= spriteCacheCapacity && aligned + padded <= UINT32_MAX)
                            {
                                const uint32_t off = static_cast<uint32_t>(aligned);
                                pendingSprites.emplace(draw.spriteSerial, CachedSprite{off, spriteArea});
                                newSprites.push_back({draw.spriteSerial, draw.sprite, spriteArea, aligned});
                                tentativeCacheUsed = aligned + padded;
                                command.options[2] = off;
                                command.options[3] |= 4u;
                                spriteCached = true;
                            }
                        }
                    }
                }
                if (!spriteCached && !reserve(draw.sprite, spriteArea, command.options[2]))
                    return false;
                command.options[3] |= ((draw.spriteWidth & 0x1FFFu) << 3u) | ((draw.spriteHeight & 0x1FFFu) << 16u);
                command.endpoints[0] = draw.quadVerts[0];
                command.endpoints[1] = draw.quadVerts[1];
                command.endpoints[2] = draw.quadVerts[2];
                command.endpoints[3] = draw.quadVerts[3];
                command.sourceTile[0] = draw.quadVerts[4];
                command.sourceTile[1] = draw.quadVerts[5];
                command.sourceTile[2] = draw.quadVerts[6];
                command.sourceTile[3] = draw.quadVerts[7];
                for (int c = 0; c < 4; ++c)
                {
                    const uint32_t u = static_cast<uint16_t>(draw.quadUV[c * 2]);
                    const uint32_t v = static_cast<uint16_t>(draw.quadUV[c * 2 + 1]);
                    command.material[c] = u | (v << 16u);
                }
            }
            else if (draw.kind == OverlayKind::GrayRect)
            {
                anyFog = true;
                command.material[1] = draw.fogDither;
            }
            else if (draw.kind == OverlayKind::GraySprite)
            {
                anyFog = true;
                if (!draw.sprite || draw.key > 255)
                    return false;
                bool spriteCached = false;
                if (draw.spriteSerial != 0 && EnsureSpriteCache())
                {
                    auto it = cachedSprites.find(draw.spriteSerial);
                    if (it != cachedSprites.end() && it->second.bytes == area)
                    {
                        command.options[2] = it->second.offset;
                        command.options[3] |= 4u;
                        spriteCached = true;
                    }
                    else if (it == cachedSprites.end())
                    {
                        auto pit = pendingSprites.find(draw.spriteSerial);
                        if (pit != pendingSprites.end() && pit->second.bytes == area)
                        {
                            command.options[2] = pit->second.offset;
                            command.options[3] |= 4u;
                            spriteCached = true;
                        }
                        else if (pit == pendingSprites.end())
                        {
                            const VkDeviceSize aligned = Align(tentativeCacheUsed, 4);
                            const VkDeviceSize padded = Align(area, 4);
                            if (aligned + padded <= spriteCacheCapacity && aligned + padded <= UINT32_MAX)
                            {
                                const uint32_t off = static_cast<uint32_t>(aligned);
                                pendingSprites.emplace(draw.spriteSerial, CachedSprite{off, area});
                                newSprites.push_back({draw.spriteSerial, draw.sprite, area, aligned});
                                tentativeCacheUsed = aligned + padded;
                                command.options[2] = off;
                                command.options[3] |= 4u;
                                spriteCached = true;
                            }
                        }
                    }
                }
                if (!spriteCached && !reserve(draw.sprite, area, command.options[2]))
                    return false;
                command.material[0] = draw.key;
                command.material[1] = draw.fogDither;
            }
            else
            {
                if (!draw.sprite || draw.key > 255 || !std::isfinite(draw.opacity) ||
                    draw.opacity < 0 || draw.opacity > 2)
                    return false;
                bool spriteCached = false;
                if (draw.spriteSerial != 0 && EnsureSpriteCache())
                {
                    auto it = cachedSprites.find(draw.spriteSerial);
                    if (it != cachedSprites.end() && it->second.bytes == area)
                    {
                        command.options[2] = it->second.offset;
                        command.options[3] |= 4u;
                        spriteCached = true;
                    }
                    else if (it == cachedSprites.end())
                    {
                        auto pit = pendingSprites.find(draw.spriteSerial);
                        if (pit != pendingSprites.end() && pit->second.bytes == area)
                        {
                            command.options[2] = pit->second.offset;
                            command.options[3] |= 4u;
                            spriteCached = true;
                        }
                        else if (pit == pendingSprites.end())
                        {
                            const VkDeviceSize aligned = Align(tentativeCacheUsed, 4);
                            const VkDeviceSize padded = Align(area, 4);
                            if (aligned + padded <= spriteCacheCapacity && aligned + padded <= UINT32_MAX)
                            {
                                const uint32_t off = static_cast<uint32_t>(aligned);
                                pendingSprites.emplace(draw.spriteSerial, CachedSprite{off, area});
                                newSprites.push_back({draw.spriteSerial, draw.sprite, area, aligned});
                                tentativeCacheUsed = aligned + padded;
                                command.options[2] = off;
                                command.options[3] |= 4u;
                                spriteCached = true;
                            }
                        }
                    }
                }
                if (!spriteCached && !reserve(draw.sprite, area, command.options[2]))
                    return false;
                if (draw.kind == OverlayKind::BlendedSprite &&
                    (!draw.blendPalette || !reserve(draw.blendPalette, size_t(BlendBytes), command.material[2])))
                    return false;
                command.material[0] = draw.key;
                std::memcpy(&command.material[1], &draw.opacity, sizeof(float));
            }
            entries.push_back(command);
        }

        VkDeviceSize totalSize = dataStart + dataBytes;
        struct CopyJob { const void* src; size_t bytes; VkDeviceSize stageOff; VkDeviceSize dstOff; size_t padded; };
        std::vector<CopyJob> copyJobs;
        copyJobs.reserve(newSprites.size());
        for (const auto& s : newSprites)
        {
            const VkDeviceSize stageOff = Align(totalSize, 4);
            const size_t padded = size_t(Align(s.bytes, 4));
            if (stageOff + padded > byteLimit) return false;
            copyJobs.push_back({s.src, s.bytes, stageOff, s.dstOff, padded});
            totalSize = stageOff + padded;
        }

        if (commands > limits.maxStorageBufferRange || dataBytes > limits.maxStorageBufferRange || totalSize > byteLimit)
            return false;
        if (capacity < totalSize)
        {
            const VkDeviceSize grown = (std::max)(Align(totalSize, 65536), (std::min)(byteLimit, capacity * 2));
            ClearUpload();
            if (!CreateUpload(grown))
            {
                ClearUpload();
                return false;
            }
        }

        std::memcpy(mapped, entries.data(), size_t(commands));
        auto* uploadData = mapped + dataStart;
        std::memcpy(uploadData, palette, size_t(PaletteBytes));
        for (const auto& piece : pieces)
        {
            const auto& span = piece.second;
            std::memcpy(uploadData + span.offset, piece.first, span.bytes);
            std::memset(uploadData + span.offset + span.bytes, 0, size_t(Align(span.bytes, 4) - span.bytes));
        }

        if (!copyJobs.empty())
        {
            stagedCacheSprites.reserve(pendingSprites.size());
            for (const auto& kv : pendingSprites)
                stagedCacheSprites.emplace_back(kv.first, kv.second);
            stagedCacheUsed = tentativeCacheUsed;
            hasStagedCache = true;
            std::vector<VkBufferCopy> regions;
            regions.reserve(copyJobs.size());
            for (const auto& job : copyJobs)
            {
                std::memcpy(mapped + job.stageOff, job.src, job.bytes);
                if (job.padded > job.bytes)
                    std::memset(mapped + job.stageOff + job.bytes, 0, job.padded - job.bytes);
                regions.push_back({job.stageOff, job.dstOff, job.padded});
            }
            CmdCopyBuffer(cmd, upload, spriteCache, uint32_t(regions.size()), regions.data());
            VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = spriteCache;
            barrier.offset = 0;
            barrier.size = spriteCacheCapacity;
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                0, 0, nullptr, 1, &barrier, 0, nullptr);
        }

        const VkBuffer activeSpriteCache = spriteCache ? spriteCache : upload;
        const VkDeviceSize activeSpriteCacheRange = spriteCache ? spriteCacheCapacity : dataBytes;
        VkDescriptorBufferInfo buffers[] = {
            {upload, 0, commands},
            {upload, dataStart, dataBytes},
            {activeSpriteCache, spriteCache ? 0 : dataStart, activeSpriteCacheRange}
        };
        VkDescriptorImageInfo atlasInfo{atlasSampler, atlas ? atlas->view : VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo fogTargetInfo{VK_NULL_HANDLE, target.view, VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet writes[8];
        uint32_t writeCount = 0;
        writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[0], nullptr};
        writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[1], nullptr};
        if (atlas)
            writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &atlasInfo, nullptr, nullptr};
        writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[2], nullptr};
        if (anyFog)
        {
            writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fogSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[0], nullptr};
            writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fogSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[1], nullptr};
            writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fogSet, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[2], nullptr};
            writes[writeCount++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, fogSet, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &fogTargetInfo, nullptr, nullptr};
        }
        UpdateDescriptorSets(device, writeCount, writes, 0, nullptr);
        return true;
    }
};

OverlayPass::OverlayPass(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
    const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits)
    : resources(new Resources(device, getProc, memory, limits))
{
}

OverlayPass::~OverlayPass() = default;

void OverlayPass::ReleaseTarget()
{
    resources->ClearTarget();
}

bool OverlayPass::Prepare(VkCommandBuffer cmd, const BaseImage& target, VkExtent2D sourceSize,
    const std::vector<Overlay>& overlays, const uint32_t* palette, const BaseImage* atlas)
{
    auto& r = *resources;
    if (!r.ready || !cmd || !target.image || !target.view || !sourceSize.width || !sourceSize.height || !palette ||
        !target.size.width || !target.size.height || overlays.empty() || overlays.size() > 65536 ||
        (atlas && (!atlas->image || !atlas->view || atlas->image == target.image)) || !r.SetTarget(target))
        return false;
    try
    {
        return r.Upload(cmd, target, overlays, palette, atlas);
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }
}

bool OverlayPass::RecordPass(VkCommandBuffer cmd, const BaseImage& target, VkExtent2D sourceSize,
    const std::vector<Overlay>& overlays, uint32_t firstOverlay, uint32_t overlayCount,
    VkImageLayout& targetLayout, VkPipelineStageFlags& targetStage, VkAccessFlags& targetAccess,
    const BaseImage* transitionAtlas, bool atlasBound, uint32_t fogFlags)
{
    auto& r = *resources;
    if (!r.ready || !cmd || !r.framebuffer || !target.image || !sourceSize.width || !sourceSize.height ||
        !targetStage || !overlayCount || uint64_t(firstOverlay) + overlayCount > overlays.size())
        return false;

    auto isFog = [](OverlayKind k) { return k == OverlayKind::GrayRect || k == OverlayKind::GraySprite; };
    bool atlasTransitioned = false;
    uint32_t cursor = firstOverlay;
    const uint32_t limit = firstOverlay + overlayCount;
    const float scaleX = float(target.size.width) / float(sourceSize.width);
    const float scaleY = float(target.size.height) / float(sourceSize.height);
    const uint32_t maxZ = (std::max)(1u, r.limits.maxComputeWorkGroupCount[2]);

    while (cursor < limit)
    {
        const bool fogRun = isFog(overlays[cursor].kind);
        uint32_t runEnd = cursor + 1;
        while (runEnd < limit && isFog(overlays[runEnd].kind) == fogRun)
            ++runEnd;

        if (!fogRun)
        {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.srcAccessMask = targetAccess;
            barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.oldLayout = targetLayout;
            barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = target.image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            r.CmdPipelineBarrier(cmd, targetStage, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                0, 0, nullptr, 0, nullptr, 1, &barrier);
            if (transitionAtlas && !atlasTransitioned)
            {
                barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.image = transitionAtlas->image;
                r.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    0, 0, nullptr, 0, nullptr, 1, &barrier);
                atlasTransitioned = true;
            }

            VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass = r.renderPass;
            pass.framebuffer = r.framebuffer;
            pass.renderArea = {{0, 0}, target.size};
            r.CmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
            const VkViewport viewport{0, 0, float(target.size.width), float(target.size.height), 0, 1};
            r.CmdSetViewport(cmd, 0, 1, &viewport);
            r.CmdSetScissor(cmd, 0, 1, &pass.renderArea);
            r.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r.layout, 0, 1, &r.set, 0, nullptr);
            const float originalExtent[] = {float(sourceSize.width), float(sourceSize.height)};
            r.CmdPushConstants(cmd, r.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(originalExtent), originalExtent);
            uint32_t begin = cursor;
            while (begin < runEnd)
            {
                const bool lighting = overlays[begin].kind == OverlayKind::Light;
                uint32_t end = begin + 1;
                while (end < runEnd && (overlays[end].kind == OverlayKind::Light) == lighting)
                    ++end;
                r.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, lighting ? r.lightPipeline : atlasBound ? r.atlasPipeline : r.pipeline);
                r.CmdDraw(cmd, 6, end - begin, 0, begin);
                begin = end;
            }
            r.CmdEndRenderPass(cmd);
            targetLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            targetStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            targetAccess = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        }
        else
        {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.srcAccessMask = targetAccess;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            barrier.oldLayout = targetLayout;
            barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = target.image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            r.CmdPipelineBarrier(cmd, targetStage, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                0, 0, nullptr, 0, nullptr, 1, &barrier);

            r.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.fogPipeline);
            r.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.fogLayout, 0, 1, &r.fogSet, 0, nullptr);

            auto tileGroups = [&](const Overlay& o, uint32_t& gx, uint32_t& gy)
            {
                const int x0 = (std::max)(0, static_cast<int>(std::floor(o.x * scaleX)));
                const int y0 = (std::max)(0, static_cast<int>(std::floor(o.y * scaleY)));
                const int x1 = (std::min)(int(target.size.width), static_cast<int>(std::ceil((o.x + float(o.width)) * scaleX)));
                const int y1 = (std::min)(int(target.size.height), static_cast<int>(std::ceil((o.y + float(o.height)) * scaleY)));
                const uint32_t w = x1 > x0 ? uint32_t(x1 - x0) : 0u;
                const uint32_t h = y1 > y0 ? uint32_t(y1 - y0) : 0u;
                gx = (w + 7u) / 8u;
                gy = (h + 7u) / 8u;
            };

            uint32_t batchBegin = cursor;
            bool dispatchedAny = false;
            while (batchBegin < runEnd)
            {
                if (dispatchedAny)
                {
                    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
                    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
                    r.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                        0, 1, &mb, 0, nullptr, 0, nullptr);
                }
                uint32_t batchGx = 0, batchGy = 0;
                tileGroups(overlays[batchBegin], batchGx, batchGy);
                uint32_t batchEnd = batchBegin + 1;
                while (batchEnd < runEnd && batchEnd - batchBegin < maxZ)
                {
                    const auto& cand = overlays[batchEnd];
                    uint32_t gx = 0, gy = 0;
                    tileGroups(cand, gx, gy);
                    if (gx != batchGx || gy != batchGy)
                        break;
                    bool overlaps = false;
                    for (uint32_t prev = batchBegin; prev < batchEnd; ++prev)
                    {
                        const auto& p = overlays[prev];
                        if (cand.x < p.x + float(p.width) && cand.x + float(cand.width) > p.x &&
                            cand.y < p.y + float(p.height) && cand.y + float(cand.height) > p.y)
                        {
                            overlaps = true;
                            break;
                        }
                    }
                    if (overlaps)
                        break;
                    ++batchEnd;
                }
                if (batchGx > 0 && batchGy > 0)
                {
                    struct FogPush { uint32_t firstLayer; uint32_t layerCount; float sourceW; float sourceH; uint32_t flags; };
                    const FogPush push{batchBegin, batchEnd - batchBegin, float(sourceSize.width), float(sourceSize.height), fogFlags};
                    r.CmdPushConstants(cmd, r.fogLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
                    r.CmdDispatch(cmd, batchGx, batchGy, batchEnd - batchBegin);
                    dispatchedAny = true;
                }
                batchBegin = batchEnd;
            }
            targetLayout = VK_IMAGE_LAYOUT_GENERAL;
            targetStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
            targetAccess = VK_ACCESS_SHADER_WRITE_BIT;
        }
        cursor = runEnd;
    }
    return true;
}

bool OverlayPass::RestoreOpaqueAlpha(VkCommandBuffer cmd, const BaseImage& target,
    VkImageLayout& targetLayout, VkPipelineStageFlags& targetStage, VkAccessFlags& targetAccess)
{
    auto& r = *resources;
    if (!r.ready || !cmd || !target.image || !target.size.width || !target.size.height || !targetStage)
        return false;
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = targetAccess;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    barrier.oldLayout = targetLayout;
    barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = target.image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    r.CmdPipelineBarrier(cmd, targetStage, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    r.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.fogPipeline);
    r.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.fogLayout, 0, 1, &r.fogSet, 0, nullptr);
    struct FogPush { uint32_t firstLayer; uint32_t layerCount; float sourceW; float sourceH; uint32_t flags; };
    const FogPush push{0u, 0u, 0.f, 0.f, 0u};
    r.CmdPushConstants(cmd, r.fogLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
    r.CmdDispatch(cmd, (target.size.width + 7u) / 8u, (target.size.height + 7u) / 8u, 1u);
    targetLayout = VK_IMAGE_LAYOUT_GENERAL;
    targetStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    targetAccess = VK_ACCESS_SHADER_WRITE_BIT;
    return true;
}

bool OverlayPass::Record(VkCommandBuffer cmd, const BaseImage& target, VkExtent2D sourceSize,
    const std::vector<Overlay>& overlays, const uint32_t* palette,
    VkImageLayout& targetLayout, VkPipelineStageFlags& targetStage, VkAccessFlags& targetAccess,
    const BaseImage* atlas, uint32_t fogFlags)
{
    if (!Prepare(cmd, target, sourceSize, overlays, palette, atlas))
        return false;
    return RecordPass(cmd, target, sourceSize, overlays, 0, static_cast<uint32_t>(overlays.size()),
        targetLayout, targetStage, targetAccess, atlas, atlas != nullptr, fogFlags);
}

void OverlayPass::CommitCache() { resources->CommitCache(); }
void OverlayPass::DiscardCache() { resources->DiscardCache(); }
}

#endif // HARDWARE_RENDERER_ENABLE

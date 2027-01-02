#include "../config.h"
#if HARDWARE_RENDERER_ENABLE
#include "WorldRenderer.h"
#include <algorithm>

namespace TDrawVulkan
{
WorldRenderer::WorldRenderer(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
    const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits, VkFormat depthFormat)
    : indexedBase(device, getProc, memory, limits), modelTiles(device, getProc, memory, limits, depthFormat),
      orderedLayers(device, getProc, memory, limits)
{
}

bool WorldRenderer::Record(VkCommandBuffer cmd, const IndexedFrameView& base, VkExtent2D output,
    const WorldLayers* layers, RecordedWorld& result, uint32_t filterMode)
{
    result = {};
    if (layers && layers->painterOrder.empty() && !layers->models.empty())
        return false;
    const bool runScale = (base.size.width != output.width || base.size.height != output.height || filterMode == 4u);
    if (base.size.width != previousSource.width || base.size.height != previousSource.height ||
        output.width != previousOutput.width || output.height != previousOutput.height ||
        runScale != previousRunScale)
        orderedLayers.ReleaseTarget();
    bool hasDitherFog = false;
    if (layers)
    {
        for (const auto& o : layers->painterOrder)
        {
            if (o.fogDither != 0u && (o.kind == OverlayKind::GrayRect || o.kind == OverlayKind::GraySprite))
            {
                hasDitherFog = true;
                break;
            }
        }
    }
    // Match ScaleBase.comp: bits 0..7 = filterMode, bit 8 = scaled (ScaleBase ran).
    const uint32_t fogFlags = (filterMode & 255u) | (runScale ? 256u : 0u);
    BaseImage color{};
    if (!indexedBase.Record(cmd, base, output, color, filterMode, hasDitherFog))
        return false;
    previousSource = base.size;
    previousOutput = output;
    previousRunScale = runScale;

    if (!layers || layers->painterOrder.empty())
    {
        result = {color, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT};
        return true;
    }

    if (!layers->chunks || layers->chunks->empty())
    {
        BaseImage atlas{};
        if (!layers->models.empty() && !modelTiles.RecordAtlas(cmd, layers->models, layers->atlasSize, atlas))
            return false;
        VkImageLayout targetLayout = VK_IMAGE_LAYOUT_GENERAL;
        VkPipelineStageFlags targetStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        VkAccessFlags targetAccess = VK_ACCESS_SHADER_WRITE_BIT;
        if (!orderedLayers.Record(cmd, color, base.size, layers->painterOrder, base.palette,
                targetLayout, targetStage, targetAccess, atlas.image ? &atlas : nullptr, fogFlags))
            return false;
        if (hasDitherFog && !orderedLayers.RestoreOpaqueAlpha(cmd, color, targetLayout, targetStage, targetAccess))
            return false;
        result = {color, targetLayout, targetStage, targetAccess};
        return true;
    }

    const auto& chunks = *layers->chunks;
    VkExtent2D maxAtlas = layers->atlasSize;
    bool anyModel = false;
    bool anyLayer = false;
    for (const auto& chunk : chunks)
    {
        if (uint64_t(chunk.layerFirst) + chunk.layerCount > layers->painterOrder.size() ||
            uint64_t(chunk.modelFirst) + chunk.modelCount > layers->models.size())
            return false;
        if (chunk.modelCount)
        {
            if (!chunk.atlasSize.width || !chunk.atlasSize.height)
                return false;
            maxAtlas.width = (std::max)(maxAtlas.width, chunk.atlasSize.width);
            maxAtlas.height = (std::max)(maxAtlas.height, chunk.atlasSize.height);
            anyModel = true;
        }
        if (chunk.layerCount)
            anyLayer = true;
    }
    if (!anyLayer)
        return false;

    BaseImage atlas{};
    if (anyModel)
    {
        if (layers->models.empty() || !modelTiles.PrepareAtlas(cmd, layers->models, maxAtlas, atlas))
            return false;
    }
    if (!orderedLayers.Prepare(cmd, color, base.size, layers->painterOrder, base.palette, anyModel ? &atlas : nullptr))
        return false;

    bool atlasReadyForOverlay = false;
    bool atlasReadByOverlay = false;
    VkImageLayout targetLayout = VK_IMAGE_LAYOUT_GENERAL;
    VkPipelineStageFlags targetStage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    VkAccessFlags targetAccess = VK_ACCESS_SHADER_WRITE_BIT;
    for (const auto& chunk : chunks)
    {
        if (chunk.modelCount)
        {
            if (atlasReadByOverlay || atlasReadyForOverlay)
                modelTiles.RecordAtlasReuseBarrier(cmd, atlasReadByOverlay);
            if (!modelTiles.RecordAtlasPass(cmd, layers->models, chunk.modelFirst, chunk.modelCount, chunk.atlasSize))
                return false;
            atlasReadyForOverlay = true;
            atlasReadByOverlay = false;
        }
        if (chunk.layerCount)
        {
            const BaseImage* transitionAtlas = atlasReadyForOverlay ? &atlas : nullptr;
            bool transitioned = false;
            if (!orderedLayers.RecordPass(cmd, color, base.size, layers->painterOrder,
                    chunk.layerFirst, chunk.layerCount, targetLayout, targetStage, targetAccess,
                    transitionAtlas, anyModel, fogFlags, &transitioned))
                return false;
            if (transitionAtlas && transitioned)
            {
                atlasReadyForOverlay = false;
                atlasReadByOverlay = true;
            }
        }
    }

    if (hasDitherFog && !orderedLayers.RestoreOpaqueAlpha(cmd, color, targetLayout, targetStage, targetAccess))
        return false;
    result = {color, targetLayout, targetStage, targetAccess};
    return true;
}

void WorldRenderer::FinishSubmit(bool submitted)
{
    if (submitted)
    {
        modelTiles.CommitCache();
        orderedLayers.CommitCache();
    }
    else
    {
        modelTiles.DiscardCache();
        orderedLayers.DiscardCache();
    }
}

size_t WorldRenderer::LastVertexUploadBytes() const { return modelTiles.LastVertexUploadBytes(); }
}

#endif // HARDWARE_RENDERER_ENABLE

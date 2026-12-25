#pragma once

#include "IndexedBase.h"
#include "ModelTile.h"
#include "OverlayPass.h"

namespace TDrawVulkan
{
    struct WorldChunk
    {
        uint32_t layerFirst = 0;
        uint32_t layerCount = 0;
        uint32_t modelFirst = 0;
        uint32_t modelCount = 0;
        VkExtent2D atlasSize = {};
    };

    struct WorldLayers
    {
        const std::vector<Overlay>& painterOrder;
        const std::vector<ModelTileDraw>& models;
        VkExtent2D atlasSize;
        const std::vector<WorldChunk>* chunks = nullptr;
    };

    struct RecordedWorld
    {
        BaseImage color;
        VkImageLayout layout;
        VkPipelineStageFlags producer;
        VkAccessFlags written;
    };

    // A GPU frame slot. The host keeps each slot idle while recording and
    // submits only a complete recording. Models are rasterised by atlas
    // region. Their placement among effects follows the frame's painter order.
    class WorldRenderer
    {
    public:
        WorldRenderer(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
            const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits, VkFormat depthFormat);
        bool Record(VkCommandBuffer cmd, const IndexedFrameView& base, VkExtent2D output,
            const WorldLayers* layers, RecordedWorld& result, uint32_t filterMode = 0);
        void FinishSubmit(bool submitted);
        size_t LastVertexUploadBytes() const;
    private:
        IndexedBase indexedBase;
        ModelTile modelTiles;
        OverlayPass orderedLayers;
        VkExtent2D previousSource = {}, previousOutput = {};
        bool previousRunScale = false;
    };
}

#pragma once

#include "IndexedBase.h"
#include "ModelTileInput.h"
#include "../GpuModels.h"

namespace TDrawVulkan
{
    struct ModelTileView
    {
        ModelTileParams params;
        const GpuModels::Vertex* vertices;
        unsigned vertexCount;
        const GpuModels::Vertex* animVertices = nullptr;
        unsigned animVertexCount = 0;
        const UnitPose::Matrix* bones;
        const float* shadeFlags;
        unsigned boneCount;
        const uint32_t* palette;
        const uint8_t* shadeTable;
        const uint8_t* waterTable;
        const uint8_t* atlas;
        bool constructing;
        bool attached = false;
        float depthBias = 0.0f;
        uint64_t meshSerial = 0;
    };

    struct ModelTileDraw
    {
        ModelTileView model;
        VkRect2D region;
        // Optional original viewport for a cropped tile. The scissor remains
        // the atlas region so no other model's colour or depth can be touched.
        VkRect2D viewport = {};
    };

    // Computes an R79 model tile. The caller retains the slot until the GPU
    // completes. The returned image is in COLOR_ATTACHMENT_OPTIMAL.
    class ModelTile
    {
    public:
        ModelTile(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
            const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits, VkFormat depthFormat);
        ~ModelTile();
        ModelTile(const ModelTile&) = delete;
        ModelTile& operator=(const ModelTile&) = delete;
        bool Record(VkCommandBuffer commands, const ModelTileView& model, VkExtent2D size, BaseImage& result);
        // Separate tiles occupy disjoint regions. Attached pieces sharing a
        // tile use the same region and depth in their original order.
        bool RecordAtlas(VkCommandBuffer commands, const std::vector<ModelTileDraw>& draws,
            VkExtent2D size, BaseImage& result);
        // Multi-chunk atlas support: prepare atlas target and shader buffers
        // once for the whole frame, then record one or more disjoint draw spans
        // reusing the same atlas image across passes.
        bool PrepareAtlas(VkCommandBuffer commands, const std::vector<ModelTileDraw>& draws,
            VkExtent2D maxSize, BaseImage& result);
        void RecordAtlasReuseBarrier(VkCommandBuffer commands, bool fromShaderRead = true);
        bool RecordAtlasPass(VkCommandBuffer commands, const std::vector<ModelTileDraw>& draws,
            uint32_t firstDraw, uint32_t drawCount, VkExtent2D passSize);
        void CommitCache();
        void DiscardCache();
        size_t LastVertexUploadBytes() const;
    private:
        struct Resources;
        std::unique_ptr<Resources> resources;
    };
}

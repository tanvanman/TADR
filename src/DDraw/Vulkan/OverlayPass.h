#pragma once

#include "IndexedBase.h"
#include <vector>

namespace TDrawVulkan
{
    enum class OverlayKind : uint32_t { Line, Sprite, BlendedSprite, Light, Model, Polygon, TexturedQuad, GrayRect, GraySprite };

    struct Overlay
    {
        float x = 0, y = 0;
        uint32_t width = 0, height = 0;
        const uint8_t* mask = nullptr;
        OverlayKind kind = OverlayKind::Line;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        uint32_t rgba = 0;
        bool antialias = false;
        const uint8_t* sprite = nullptr;
        uint32_t key = 0;
        float opacity = 1;
        const float* blendPalette = nullptr; // R79 fitted palette, 256 RGBA float entries
        VkRect2D tile = {};
        VkRect2D sourceTile = {}; // Offset of the crop in the complete supersampled tile and the original extent.
        float travelX = 0, travelY = 0;
        bool clipTravel = false;
        // R83 fast paths: default values preserve legacy 8-bit mask & uncached sprite behavior.
        uint32_t maskMode = 0;       // 0=none/auto(byte if mask!=null), 1=compact rect, 2=1-bit packed, 3=8-bit byte
        uint32_t maskRect[4] = {};   // left, top, right, bottom when maskMode==1; [0]=rowBytes when maskMode==2
        uint64_t spriteSerial = 0;   // monotonic cache key for persistent GPU sprite buffer (0=per-frame)
        // R97 GPU world polygon (triangle) and opaque textured quad (0x4C0310 / 0x4C7580):
        float quadVerts[8] = {};     // Polygon: v0(0,1), v1(2,3), v2(4,5) | TexturedQuad: d0..d3
        int16_t quadUV[8] = {};      // TexturedQuad: s0..s3 pixel coordinates in sprite
        uint32_t spriteWidth = 0;    // TexturedQuad: source sprite width (1..2048)
        uint32_t spriteHeight = 0;   // TexturedQuad: source sprite height (1..2048)
        uint32_t colorIndex = 0;     // Polygon: 8-bit palette index (0..255)
        uint32_t fogDither = 0;      // GrayRect/GraySprite: 0=grayscale, 1=dither parity 0, 2=dither parity 1
    };

    // Draw one contiguous span in the order recorded by TADR. Command data is
    // retained until this frame slot is retired. Updates targetLayout,
    // targetStage, and targetAccess to reflect the final sub-pass (graphics or
    // compute fog).
    class OverlayPass
    {
    public:
        OverlayPass(VkDevice device, PFN_vkGetDeviceProcAddr getProc,
            const VkPhysicalDeviceMemoryProperties& memory, const VkPhysicalDeviceLimits& limits);
        ~OverlayPass();
        OverlayPass(const OverlayPass&) = delete;
        OverlayPass& operator=(const OverlayPass&) = delete;

        bool Record(VkCommandBuffer commands, const BaseImage& target, VkExtent2D sourceSize,
            const std::vector<Overlay>& overlays, const uint32_t* palette,
            VkImageLayout& targetLayout, VkPipelineStageFlags& targetStage, VkAccessFlags& targetAccess,
            const BaseImage* atlas = nullptr, uint32_t fogFlags = 0);

        // Multi-chunk support: upload all frame overlays and bind descriptors
        // once, then record painter-order sub-ranges across atlas chunks.
        bool Prepare(VkCommandBuffer commands, const BaseImage& target, VkExtent2D sourceSize,
            const std::vector<Overlay>& overlays, const uint32_t* palette, const BaseImage* atlas = nullptr);
        bool RecordPass(VkCommandBuffer commands, const BaseImage& target, VkExtent2D sourceSize,
            const std::vector<Overlay>& overlays, uint32_t firstOverlay, uint32_t overlayCount,
            VkImageLayout& targetLayout, VkPipelineStageFlags& targetStage, VkAccessFlags& targetAccess,
            const BaseImage* transitionAtlas, bool atlasBound, uint32_t fogFlags = 0,
            bool* atlasTransitionedOut = nullptr);
        bool RestoreOpaqueAlpha(VkCommandBuffer commands, const BaseImage& target,
            VkImageLayout& targetLayout, VkPipelineStageFlags& targetStage, VkAccessFlags& targetAccess);

        // Release the framebuffer before resizing or freeing its image view.
        // Call after the slot completes.
        void ReleaseTarget();
        void CommitCache();
        void DiscardCache();
    private:
        struct Resources;
        std::unique_ptr<Resources> resources;
    };
}

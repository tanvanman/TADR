#pragma once

#include "NativeStockDraws.h"
#include <array>
#include <emmintrin.h>
#include <memory>
#include <utility>
#include <vector>

// Prototype for destination-independent battle effects. Each order value is
// the number of preceding scene layers. A renderer can submit consecutive
// runs at those positions without recovering the models beneath the effects.
namespace OrderedBattleEffects
{
    using Target = NativeStockDraws::Target;
    using Gaf = NativeStockDraws::Gaf;
    using Polygon = void (__stdcall*)(Target*, const LONG*, int, BYTE);
    using Quad = void (__stdcall*)(Target*, const Gaf*, const LONG*, const LONG*);

    struct Texture
    {
        WORD width = 0, height = 0;
        BYTE key = 0, sentinel = 0;
        std::vector<BYTE> colors;
    };

    inline std::shared_ptr<const Texture> CopyRawTexture(const Gaf& gaf)
    {
        if (!gaf.width || !gaf.height || gaf.width > 64 || gaf.height > 64 ||
            gaf.compressed || gaf.subimages || !gaf.color) return {};

        bool used[256] = {};
        auto texture = std::make_shared<Texture>();
        texture->width = gaf.width;
        texture->height = gaf.height;
        texture->key = gaf.key;
        texture->colors.assign(gaf.color, gaf.color + size_t(gaf.width) * gaf.height);
        for (BYTE color : texture->colors) used[color] = true;
        for (unsigned color = 0; color < 256; ++color)
        {
            if (used[color]) continue;
            texture->sentinel = static_cast<BYTE>(color);
            return texture;
        }
        return {};
    }

    struct Command
    {
        unsigned order;
        RECT bounds;
        std::array<LONG, 8> points;
        std::array<LONG, 8> uv;
        std::shared_ptr<const Texture> texture;
        unsigned count;
        BYTE color;
        bool customUv;
    };

    class Queue
    {
        static constexpr size_t MaxCommands = 4096;
        static constexpr size_t MaxRasterArea = 4 * 1024 * 1024;
        unsigned width, height;
        size_t rasterArea = 0;
        std::vector<Command> commands;
    public:
        Queue(unsigned width, unsigned height)
            : width(width), height(height) { commands.reserve(MaxCommands); }

        void Clear() { commands.clear(); rasterArea = 0; }
        const std::vector<Command>& Commands() const { return commands; }

        // The hook caller owns pointer validation. Capture no borrowed pointers.
        bool Push(unsigned order, const LONG* points, unsigned count, BYTE color,
                  const RECT& clip, const std::shared_ptr<const Texture>& texture = {},
                  const LONG* uv = nullptr)
        {
            if (!points || count < 3 || count > 4 || (texture && count != 4) ||
                (uv && !texture) || commands.size() == MaxCommands ||
                (!commands.empty() && order < commands.back().order)) return false;
            if (!width || !height || width > 8192 || height > 8192 ||
                clip.left < 0 || clip.top < 0 || clip.right > static_cast<LONG>(width) ||
                clip.bottom > static_cast<LONG>(height)) return false;
            if (uv)
            {
                for (unsigned n = 0; n < 4; ++n)
                    if (uv[n * 2] < 0 || uv[n * 2] >= texture->width ||
                        uv[n * 2 + 1] < 0 || uv[n * 2 + 1] >= texture->height) return false;
            }
            NativeStockDraws::PolygonFootprint footprint;
            int status = NativeStockDraws::PolygonBounds(points, count, clip, footprint);
            if (status < 0 || footprint.wide || footprint.arithmeticRisk) return false;
            if (status == 0) return true;
            const RECT& bounds = footprint.rect;
            if (bounds.right - bounds.left > 128 || bounds.bottom - bounds.top > 128) return false;
            const size_t area = size_t(bounds.right - bounds.left) * (bounds.bottom - bounds.top);
            if (area > MaxRasterArea - rasterArea) return false;

            Command command{};
            command.order = order;
            command.bounds = bounds;
            std::copy_n(points, count * 2, command.points.begin());
            if (uv) std::copy_n(uv, command.uv.size(), command.uv.begin());
            command.count = count;
            command.color = color;
            command.texture = texture;
            command.customUv = uv != nullptr;
            commands.push_back(std::move(command));
            rasterArea += area;
            return true;
        }
    };

    struct Pixel { BYTE color, alpha; };
    static_assert(sizeof(Pixel) == 2, "Atlas uses tightly packed index and coverage pairs");
    struct Patch { RECT bounds; unsigned x, y; };
    struct Run { unsigned order; size_t first, end; };
    struct RasterBatch
    {
        static constexpr unsigned AtlasWidth = 1024;
        static constexpr unsigned MaxAtlasHeight = 8192;
        std::vector<Patch> patches;
        std::vector<Pixel> atlas;
        std::vector<Run> runs;
        unsigned atlasHeight = 0;

        // Rasterize on the consumer thread. A run can be submitted as a set of
        // quads with indexed color and explicit coverage in one atlas.
        bool Build(const Queue& queue, Polygon polygon, Quad quad)
        {
            patches.clear();
            runs.clear();
            atlasHeight = 1;
            if (!polygon || !quad) return false;

            std::array<BYTE, 128 * 128> scratch;
            unsigned x = 0, y = 0, rowHeight = 0;
            for (const auto& command : queue.Commands())
            {
                const auto& bounds = command.bounds;
                const LONG width = bounds.right - bounds.left;
                const LONG height = bounds.bottom - bounds.top;
                const BYTE sentinel = command.texture ? command.texture->sentinel : BYTE(command.color ^ 0xff);
                std::fill_n(scratch.data(), size_t(width) * height, sentinel);
                auto points = command.points;
                for (unsigned n = 0; n < command.count; ++n)
                {
                    points[n * 2] -= bounds.left;
                    points[n * 2 + 1] -= bounds.top;
                }
                Target target{width, height, width, scratch.data(), {}, {0, 0, width - 1, height - 1}, 0};
                if (command.texture)
                {
                    const auto& texture = *command.texture;
                    Gaf frame{texture.width, texture.height, 0, 0, texture.key, 0, 0, 0, texture.colors.data(), nullptr};
                    quad(&target, &frame, points.data(), command.customUv ? command.uv.data() : nullptr);
                }
                else polygon(&target, points.data(), command.count, command.color);

                if (x + width > AtlasWidth) { x = 0; y += rowHeight; rowHeight = 0; }
                if (y + height > MaxAtlasHeight) return false;
                atlasHeight = (std::max)(atlasHeight, y + static_cast<unsigned>(height));
                if (atlas.size() < size_t(AtlasWidth) * atlasHeight)
                    atlas.resize(size_t(AtlasWidth) * ((atlasHeight + 127) & ~127u));
                const __m128i key = _mm_set1_epi8(static_cast<char>(sentinel));
                const __m128i opaque = _mm_set1_epi8(-1);
                for (LONG row = 0; row < height; ++row)
                {
                    const BYTE* source = scratch.data() + size_t(row) * width;
                    Pixel* destination = atlas.data() + size_t(y + row) * AtlasWidth + x;
                    LONG col = 0;
                    for (; col + 16 <= width; col += 16)
                    {
                        const __m128i pixels = _mm_loadu_si128(reinterpret_cast<const __m128i*>(source + col));
                        const __m128i alpha = _mm_xor_si128(_mm_cmpeq_epi8(pixels, key), opaque);
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(destination + col), _mm_unpacklo_epi8(pixels, alpha));
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(destination + col + 8), _mm_unpackhi_epi8(pixels, alpha));
                    }
                    for (; col < width; ++col)
                    {
                        destination[col] = {source[col], source[col] == sentinel ? BYTE(0) : BYTE(255)};
                    }
                }
                if (runs.empty() || runs.back().order != command.order)
                    runs.push_back({command.order, patches.size(), patches.size()});
                patches.push_back({bounds, x, y});
                runs.back().end = patches.size();
                x += width;
                rowHeight = (std::max)(rowHeight, static_cast<unsigned>(height));
            }
            return true;
        }
    };
}

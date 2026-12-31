#version 450

// Ported from GpuModels.cpp, including Code-Herder's MIT-licensed quad inversion.
layout(set = 0, binding = 0, std430) readonly buffer FrameData {
    uint frameWords[];
};
layout(set = 0, binding = 1, std430) readonly buffer CachedData {
    uint cachedWords[];
};
layout(push_constant) uniform Model {
    vec4 extentAndHotspot;
    vec4 raster;
    vec4 sun;
    vec4 origin;
    vec4 cuts;
    vec4 nanos;
    uvec4 flags;
    uvec4 atlas; // x=width, y=height, z=buildStage, w=drawIndex
};
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 qh;
layout(location = 2) flat in vec2 qab;
layout(location = 3) flat in vec4 bounds;
layout(location = 4) flat in vec2 indexAndTexture;
layout(location = 5) in float row;
layout(location = 6) in float heightKey;
layout(location = 7) in float localHeight;
layout(location = 8) in vec3 edgeBary;
layout(location = 9) flat in vec3 edgeBoundary;
layout(location = 0) out vec4 color;

uint byteAtFrame(uint offset)
{
    return (frameWords[offset >> 2u] >> (8u * (offset & 3u))) & 255u;
}

uint byteAtCached(uint offset)
{
    return (cachedWords[offset >> 2u] >> (8u * (offset & 3u))) & 255u;
}

vec2 quadST(vec2 h, vec2 ab)
{
    vec2 g = ab - 1.0;
    float k = 1.0 + h.x * g.y - h.y * g.x;
    float t = 2.0 * h.y / max(k + sqrt(max(k * k + 4.0 * g.x * h.y, 0.0)), 1e-6);
    return vec2(h.x / max(1.0 + g.x * t, 1e-6), t);
}

float plane()
{
    return mod(floor(localHeight) + cuts.x, 256.0);
}

vec4 palette(uint palBase, uint entry)
{
    return vec4(unpackUnorm4x8(frameWords[palBase + entry]).rgb, 1);
}

vec4 lookup(uint palBase, uint shadeOff, uint waterOff, uint entry)
{
    if (row >= 0.0)
        entry = byteAtFrame(shadeOff + uint(clamp(floor(row + 0.0001), 0.0, 31.0)) * 256u + entry);
    if (entry == flags.w)
        return vec4(0);
    if (atlas.z == 1u)
    {
        float replacement;
        if (cuts.y < 0.0)
            replacement = abs(uv.x + cuts.y) <= 2.0 ? nanos.y : nanos.x;
        else
            replacement = plane() < max(cuts.y - 4.0, 0.0) ? nanos.z : (plane() < cuts.y ? nanos.y : nanos.x);
        if (replacement < -1.5)
            return vec4(0);
        if (replacement >= 0.0)
            entry = uint(replacement);
    }
    if (atlas.z == 2u)
        entry = uint(nanos.w);
    if (flags.z == 2u && plane() <= cuts.z)
        entry = byteAtFrame(waterOff + entry);
    return palette(palBase, entry);
}

vec4 tap(uint palBase, uint shadeOff, uint waterOff, uint atlasOff, uint atlasSrc, vec2 pixel)
{
    uvec2 texel = uvec2(clamp(pixel, bounds.xy, bounds.xy + bounds.zw - 1.0));
    uint offset = atlasOff + texel.y * atlas.x + texel.x;
    uint entry = atlasSrc != 0u ? byteAtCached(offset) : byteAtFrame(offset);
    return lookup(palBase, shadeOff, waterOff, entry);
}

void main()
{
    gl_FragDepth = clamp(0.5 - heightKey / 4096.0, 0.0, 1.0);
    uint header = atlas.w * 8u;
    uint palBase = frameWords[header + 2u];
    if (flags.y == 1u)
    {
        color = palette(palBase, 0u);
        return;
    }
    if (flags.y == 2u || flags.y == 3u)
    {
        if (flags.z == 1u && plane() <= cuts.z)
            discard;
        if (indexAndTexture.y > 0.5)
        {
            uint atlasOff = frameWords[header + 5u];
            uint atlasSrc = frameWords[header + 6u];
            vec2 st = clamp(qab.x > 0.0 ? quadST(qh, qab) : uv, 0.0, 1.0);
            vec2 pixel = bounds.xy + st * (bounds.zw - 1.0);
            uvec2 texel = uvec2(clamp(floor(pixel + 0.5), bounds.xy, bounds.xy + bounds.zw - 1.0));
            uint offset = atlasOff + texel.y * atlas.x + texel.x;
            uint entry = atlasSrc != 0u ? byteAtCached(offset) : byteAtFrame(offset);
            if (entry == flags.w)
                discard;
        }
        else if (uint(indexAndTexture.x) == flags.w)
            discard;
        vec4 shadowColor = palette(palBase, 0u);
        color = (flags.y == 3u) ? vec4(shadowColor.rgb * 0.5, 0.5) : shadowColor;
        return;
    }
    if ((cuts.w >= 0.0 && plane() <= cuts.w) || (flags.z == 1u && plane() <= cuts.z))
        discard;
    if (atlas.z == 2u)
    {
        vec3 edgeDistance = edgeBary / max(abs(dFdx(edgeBary)) * raster.x + abs(dFdy(edgeBary)) * raster.y, vec3(1e-8));
        if (min(edgeBoundary.x > 0.5 ? edgeDistance.x : 1e9,
            min(edgeBoundary.y > 0.5 ? edgeDistance.y : 1e9, edgeBoundary.z > 0.5 ? edgeDistance.z : 1e9)) > 0.5)
            discard;
    }
    uint shadeOff = frameWords[header + 3u];
    uint waterOff = frameWords[header + 4u];
    if (indexAndTexture.y > 0.5)
    {
        uint atlasOff = frameWords[header + 5u];
        uint atlasSrc = frameWords[header + 6u];
        vec2 st = clamp(qab.x > 0.0 ? quadST(qh, qab) : uv, 0.0, 1.0);
        vec2 pixel = bounds.xy + st * (bounds.zw - 1.0);
        vec2 base = floor(pixel);
        vec2 f = fract(pixel);
        color = raster.w > 0.5 ? tap(palBase, shadeOff, waterOff, atlasOff, atlasSrc, floor(pixel + 0.5)) :
            mix(mix(tap(palBase, shadeOff, waterOff, atlasOff, atlasSrc, base),
                    tap(palBase, shadeOff, waterOff, atlasOff, atlasSrc, base + vec2(1, 0)), f.x),
                mix(tap(palBase, shadeOff, waterOff, atlasOff, atlasSrc, base + vec2(0, 1)),
                    tap(palBase, shadeOff, waterOff, atlasOff, atlasSrc, base + vec2(1, 1)), f.x), f.y);
    }
    else
        color = lookup(palBase, shadeOff, waterOff, uint(indexAndTexture.x));
    // Retail unit rasterizers (0x4C0B10/0x4C7A20/0x4C8020) write color-key
    // pixels to both color and depth without discarding, which lets models use
    // color-key polygons (e.g. popup-turret underground covers) as Z-masks.
    // Keep discard for build-color/wireframe overlays (1/2) and attached units
    // (3) that share a carrier's tile/depth buffer.
    if (atlas.z != 0u && color.a <= 0.0)
        discard;
}

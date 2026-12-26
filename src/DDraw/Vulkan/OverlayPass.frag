#version 450

struct Overlay {
    vec4 rect;
    vec4 endpoints;
    uvec4 options;
    uvec4 material;
    vec4 sourceTile;
    uvec4 maskInfo;
};
layout(set = 0, binding = 0, std430) readonly buffer Overlays {
    Overlay overlays[];
};
layout(set = 0, binding = 1, std430) readonly buffer Data {
    uint data[];
};
#ifdef MODEL_ATLAS
layout(set = 0, binding = 2) uniform sampler2D modelAtlas;
#endif
layout(set = 0, binding = 3, std430) readonly buffer SpriteCache {
    uint cachedSprites[];
};
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint index;
layout(location = 2) in vec2 ownUv;
layout(location = 0) out vec4 color;

uint byteAt(uint offset)
{
    return (data[offset >> 2u] >> (8u * (offset & 3u))) & 255u;
}

uint byteAtCached(uint offset)
{
    return (cachedSprites[offset >> 2u] >> (8u * (offset & 3u))) & 255u;
}

bool maskReject(Overlay item, uvec2 p)
{
    uint mode = item.options.w & 3u;
    if (mode == 0u) return false;
    if (mode == 1u)
        return p.x < item.maskInfo.x || p.y < item.maskInfo.y ||
               p.x >= item.maskInfo.z || p.y >= item.maskInfo.w;
    if (mode == 2u)
    {
        uint offset = item.options.y + p.y * item.maskInfo.x + (p.x >> 3u);
        return ((byteAt(offset) >> (p.x & 7u)) & 1u) == 0u;
    }
    return byteAt(item.options.y + p.y * uint(item.rect.z) + p.x) < 128u;
}

vec4 sampleSprite(Overlay sprite, vec2 pixel)
{
    uvec2 texel = uvec2(clamp(pixel, vec2(0), sprite.rect.zw - 1.0));
    uint offset = sprite.options.z + texel.y * uint(sprite.rect.z) + texel.x;
    uint entry = (sprite.options.w & 4u) != 0u ? byteAtCached(offset) : byteAt(offset);
    if (entry == sprite.material.x)
        return vec4(0);
    if (sprite.options.x == 3u)
        return vec4(vec3((float(entry) - 79.0) / 30.0), 1);
    if (sprite.options.x == 2u)
    {
        uint start = (sprite.material.z >> 2u) + entry * 4u;
        vec4 rgba = uintBitsToFloat(uvec4(data[start], data[start + 1u], data[start + 2u], data[start + 3u]));
        return vec4(rgba.rgb * rgba.a, rgba.a);
    }
    return vec4(unpackUnorm4x8(data[entry]).rgb, 1);
}

vec4 drawLine(Overlay line)
{
    vec2 pixel = line.rect.xy + uv * line.rect.zw;
    vec2 direction = line.endpoints.zw - line.endpoints.xy;
    vec2 relative = pixel - line.endpoints.xy;
    float fraction = clamp(dot(relative, direction) / max(dot(direction, direction), 0.0001), 0.0, 1.0);
    vec2 distanceVector = relative - direction * fraction;
    float distanceToLine = length(distanceVector);
    vec2 normal = distanceVector / max(distanceToLine, 0.0001);
    float width = max(dot(abs(normal), fwidth(pixel)), 0.001);

    float alpha = line.material.y != 0u ?
        1.0 - smoothstep(0.5 - width * 0.5, 0.5 + width * 0.5, distanceToLine) :
        1.0 - step(0.501, distanceToLine);
    return vec4(unpackUnorm4x8(line.material.x).rgb * alpha, alpha);
}

#ifdef MODEL_ATLAS
vec4 modelTap(Overlay item, vec2 location)
{
    // The page has a transparent pixel at the far side of each tile. Clamp
    // taps to that gutter, so the next model cannot influence the resolve.
    vec4 tile = item.endpoints;
    vec2 relative = location * item.sourceTile.zw - item.sourceTile.xy;
    vec2 texel = tile.xy + clamp(relative, vec2(0.5), tile.zw + 0.5);
    return textureLod(modelAtlas, texel / vec2(textureSize(modelAtlas, 0)), 0.0);
}

void drawModel(Overlay item)
{
    // Match the 2x2 bilinear resolve spread to actual atlas texels per output
    // pixel so AA=Off (ratio<=1) and scaled displays (1<ratio<2) avoid
    // over-blurring neighboring texels, while 2x2/4x4 1:1 (ratio>=2) keep exact
    // quarter-pixel tap spacing.
    vec2 ratio = fwidth(uv) * item.sourceTile.zw;
    vec2 spreadTexels = clamp((ratio - 1.0) * 0.5, vec2(0.0), ratio * 0.25);
    float opacity = uintBitsToFloat(item.material.y);
    if (spreadTexels.x <= 0.001 && spreadTexels.y <= 0.001)
    {
        color = modelTap(item, uv) * opacity;
    }
    else
    {
        vec2 step = spreadTexels / max(item.sourceTile.zw, vec2(1.0));
        color = (modelTap(item, uv + vec2(-step.x, -step.y)) +
            modelTap(item, uv + vec2(step.x, -step.y)) +
            modelTap(item, uv + vec2(-step.x, step.y)) +
            modelTap(item, uv + vec2(step.x, step.y))) *
            (0.25 * opacity);
    }
    vec2 own = uv * item.rect.zw + uintBitsToFloat(item.material.zw);
    if (item.material.x != 0u && (any(lessThan(own, vec2(0))) || any(greaterThanEqual(own, item.rect.zw))))
        discard;
    if ((item.options.w & 3u) != 0u)
    {
        uvec2 p = uvec2(clamp(floor(own + 0.0001), vec2(0), item.rect.zw - 1.0));
        if (maskReject(item, p))
            discard;
    }
}
#endif

void main()
{
    Overlay item = overlays[index];
#ifdef MODEL_ATLAS
    if (item.options.x == 4u)
    {
        drawModel(item);
        return;
    }
#endif
    // Compute the derivative before any discard, including the stencil-like
    // ownership check inherited from TADR's stock compositor.
    if (item.options.x == 0u)
    {
        color = drawLine(item);
        vec2 own = ownUv * item.rect.zw;
        if (color.a <= 0.0 || any(lessThan(own, vec2(0.0))) || any(greaterThanEqual(own, item.rect.zw)))
            discard;
    }
    else if (item.options.x == 5u)
    {
        vec2 own = ownUv * item.rect.zw;
        if (any(lessThan(own, vec2(0.0))) || any(greaterThanEqual(own, item.rect.zw)))
            discard;
        color = vec4(unpackUnorm4x8(data[item.material.x]).rgb, 1.0);
    }
    else if (item.options.x == 6u)
    {
        vec2 own = ownUv * item.rect.zw;
        if (any(lessThan(own, vec2(0.0))) || any(greaterThanEqual(own, item.rect.zw)))
            discard;
        uint sw = (item.options.w >> 3u) & 0x1FFFu;
        uint sh = (item.options.w >> 16u) & 0x1FFFu;
        uvec2 texel = uvec2(clamp(floor(uv + 0.5), vec2(0.0), vec2(float(sw - 1u), float(sh - 1u))));
        uint offset = item.options.z + texel.y * sw + texel.x;
        uint entry = (item.options.w & 4u) != 0u ? byteAtCached(offset) : byteAt(offset);
        color = vec4(unpackUnorm4x8(data[entry]).rgb, 1.0);
    }
    else
    {
        vec2 location = uv * item.rect.zw - 0.5;
        vec2 texel = floor(location);
        vec2 f = fract(location);
        color = mix(mix(sampleSprite(item, texel), sampleSprite(item, texel + vec2(1, 0)), f.x),
            mix(sampleSprite(item, texel + vec2(0, 1)), sampleSprite(item, texel + vec2(1, 1)), f.x), f.y);
        if (color.a <= 0.0)
            discard;
        color *= uintBitsToFloat(item.material.y);
    }
    if ((item.options.w & 3u) != 0u)
    {
        uvec2 xy = uvec2(clamp(floor(ownUv * item.rect.zw + 0.0001), vec2(0), item.rect.zw - 1.0));
        if (maskReject(item, xy))
            discard;
    }
}

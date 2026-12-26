#version 450

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec4 material;
layout(location = 3) in vec4 quad;
layout(location = 4) in vec4 rect;
layout(location = 5) in float textured;
layout(location = 6) in vec3 bary;
layout(location = 7) in vec3 boundary;

layout(set = 0, binding = 0, std430) readonly buffer FrameData {
    uint frameWords[];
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
layout(location = 0) out vec2 uv;
layout(location = 1) out vec2 qh;
layout(location = 2) flat out vec2 qab;
layout(location = 3) flat out vec4 bounds;
layout(location = 4) flat out vec2 indexAndTexture;
layout(location = 5) out float row;
layout(location = 6) out float heightKey;
layout(location = 7) out float localHeight;
layout(location = 8) out vec3 edgeBary;
layout(location = 9) flat out vec3 edgeBoundary;

vec4 readVec4(uint wordBase)
{
    return uintBitsToFloat(uvec4(
        frameWords[wordBase],
        frameWords[wordBase + 1u],
        frameWords[wordBase + 2u],
        frameWords[wordBase + 3u]));
}

void main()
{
    uint header = atlas.w * 8u;
    uint boneBase = frameWords[header];
    uint flagBase = frameWords[header + 1u];
    float depthBias = uintBitsToFloat(frameWords[header + 7u]);

    int piece = int(material.z + 0.5);
    uint bone = boneBase + uint(piece) * 12u;
    vec4 row0 = readVec4(bone);
    vec4 row1 = readVec4(bone + 4u);
    vec4 row2 = readVec4(bone + 8u);
    vec4 vertex = vec4(position, 1);
    vec3 transformed = vec3(dot(row0, vertex), dot(row1, vertex), dot(row2, vertex));
    transformed = floor(transformed * 65536.0 + 0.5) / 65536.0;
    float shadeFlags = uintBitsToFloat(frameWords[flagBase + uint(piece)]);
    row = -1.0;
    if (flags.x != 0 && mod(shadeFlags, 2.0) > 0.5)
    {
        vec3 n = vec3(dot(row0.xyz, normal), dot(row1.xyz, normal), dot(row2.xyz, normal));
        int shaded = int(dot(n, sun.xyz) * sun.w) & 31;
        row = float(shaded == 0 ? int(origin.w) : shaded);
    }
    if ((flags.y == 1u || flags.y == 2u) && shadeFlags < 2.0)
        transformed = vec3(0);
    localHeight = transformed.y;
    transformed += origin.xyz;
    vec2 pixel = (flags.y == 1u ?
        vec2(transformed.x + transformed.y * 0.25, -transformed.z - transformed.y * 0.25) :
        vec2(transformed.x, -transformed.z - transformed.y * 0.5)) + extentAndHotspot.zw;
    vec2 snap = raster.xy * raster.z;
    pixel = floor(pixel * snap + 0.5) / snap;
    gl_Position = vec4(pixel / extentAndHotspot.xy * 2.0 - 1.0, 0, 1);
    uv = material.xy;
    qh = quad.xy;
    qab = quad.zw;
    bounds = rect;
    indexAndTexture = vec2(material.w, textured);
    heightKey = (flags.y == 3u) ? (origin.y + depthBias) : (transformed.y + depthBias);
    edgeBary = bary;
    edgeBoundary = boundary;
}

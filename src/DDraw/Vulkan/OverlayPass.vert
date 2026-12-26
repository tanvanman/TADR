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
layout(push_constant) uniform Frame {
    vec2 sourceSize;
};
layout(location = 0) out vec2 uv;
layout(location = 1) flat out uint index;
layout(location = 2) out vec2 ownUv;

const vec2 corners[6] = vec2[6](
    vec2(0, 0), vec2(1, 0), vec2(1, 1),
    vec2(0, 0), vec2(1, 1), vec2(0, 1));

const int quadCorner[6] = int[6](0, 1, 2, 0, 2, 3);

void main()
{
    index = uint(gl_InstanceIndex);
    Overlay item = overlays[index];
    uint kind = item.options.x;
    vec2 p;
    if (kind == 5u)
    {
        vec2 verts[3] = vec2[3](item.endpoints.xy, item.endpoints.zw, item.sourceTile.xy);
        p = gl_VertexIndex < 3 ? verts[gl_VertexIndex] : verts[0];
        ownUv = (p - item.rect.xy) / max(item.rect.zw, vec2(1.0));
        uv = ownUv;
    }
    else if (kind == 6u)
    {
        int c = quadCorner[gl_VertexIndex];
        vec2 dVerts[4] = vec2[4](item.endpoints.xy, item.endpoints.zw, item.sourceTile.xy, item.sourceTile.zw);
        p = dVerts[c];
        uint packed = item.material[c];
        uv = vec2(float(bitfieldExtract(int(packed), 0, 16)), float(bitfieldExtract(int(packed), 16, 16)));
        ownUv = (p - item.rect.xy) / max(item.rect.zw, vec2(1.0));
    }
    else if (kind == 0u)
    {
        vec2 a = item.endpoints.xy;
        vec2 b = item.endpoints.zw;
        vec2 d = b - a;
        float len = length(d);
        vec2 dir = len > 0.0001 ? d / len : vec2(1.0, 0.0);
        vec2 nrm = vec2(-dir.y, dir.x);
        const float pad = 2.5;
        vec2 c = corners[gl_VertexIndex];
        p = mix(a - dir * pad, b + dir * pad, c.x) + nrm * ((c.y * 2.0 - 1.0) * pad);
        uv = (p - item.rect.xy) / max(item.rect.zw, vec2(1.0));
        ownUv = uv;
    }
    else
    {
        uv = corners[gl_VertexIndex];
        ownUv = uv;
        p = item.rect.xy + uv * item.rect.zw;
    }
    gl_Position = vec4(2.0 * p / sourceSize - 1.0, 0, 1);
}

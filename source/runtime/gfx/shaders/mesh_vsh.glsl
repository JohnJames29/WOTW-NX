#version 460
// WOTW-NX v0.90 deko3d mesh vertex shader.
// Mirrors the v0.81 CPU path of draw3D() (main.cpp) operation by operation:
// static world geometry, CPU-skinned characters (now GPU), two-light
// character lighting with 8-bit quantization, particles and the raw D3D
// world transform. Flags (u.flags.x):
//   1 skinned   2 light normals   4 particle   8 has UV   16 has color
//   32 has UV2 (particle billboard offsets)
layout (location = 0) in vec3 inPos;
layout (location = 1) in vec2 inUV;
layout (location = 2) in vec4 inColor;
layout (location = 3) in vec3 inNormal;
layout (location = 4) in ivec4 inBones;
layout (location = 5) in vec4 inWeights;
layout (location = 6) in vec2 inUV2;

layout (location = 0) out vec2 outUV;
layout (location = 1) out vec4 outColor;

layout (std140, binding = 0) uniform Draw
{
    vec4 m[4];     // vsc[100..103]: rows of the guest clip transform
    vec4 origin;   // vsc[126].xyz (zero for particles)
    vec4 uvScale;  // xy: linear-texture UV scale; zw: vsc[116].x, -vsc[117].y
    vec4 L1;       // vsc[136]
    vec4 C1;       // vsc[137]
    vec4 L2;       // vsc[138]
    vec4 C2;       // vsc[139]
    vec4 A;        // vsc[135]
    ivec4 flags;
} u;

layout (std140, binding = 1) uniform Palette
{
    vec4 reg[304]; // snapshot of all guest vertex-shader constants at draw time
} pal;

void main()
{
    const int f = u.flags.x;
    vec3 p = inPos;
    vec3 n = inNormal;
    if ((f & 1) != 0)
    {
        vec3 s = vec3(0.0);
        vec3 mn = vec3(0.0);
        float tw = 0.0;
        for (int b = 0; b < 4; ++b)
        {
            int raw = inBones[b];
            float w = inWeights[b];
            if (raw == -12851 || w == 0.0) continue; // 0xCDCD padding, zero weight
            int hw = raw + 96;
            if (hw < 0 || hw + 2 >= 304) continue;
            vec4 r0 = pal.reg[hw];
            vec4 r1 = pal.reg[hw + 1];
            vec4 r2 = pal.reg[hw + 2];
            tw += w;
            s += w * vec3(r0.x*p.x + r0.y*p.y + r0.z*p.z + r0.w,
                          r1.x*p.x + r1.y*p.y + r1.z*p.z + r1.w,
                          r2.x*p.x + r2.y*p.y + r2.z*p.z + r2.w);
            mn += w * vec3(r0.x*n.x + r0.y*n.y + r0.z*n.z,
                           r1.x*n.x + r1.y*n.y + r1.z*n.z,
                           r2.x*n.x + r2.y*n.y + r2.z*n.z);
        }
        if (tw > 0.05)
        {
            float inv = 1.0 / tw;
            p = s * inv;
            n = mn * inv;
        }
    }

    vec4 col = (f & 16) != 0 ? inColor : vec4(1.0);
    if ((f & 2) != 0)
    {
        float d1 = max(0.0, n.x*u.L1.x + n.y*u.L1.y + n.z*u.L1.z);
        float d2 = max(0.0, n.x*u.L2.x + n.y*u.L2.y + n.z*u.L2.z);
        vec3 c = d1*u.C1.xyz + d2*u.C2.xyz + u.A.xyz;
        col = vec4(clamp(floor(c*255.0 + 0.5), 0.0, 255.0) / 255.0, 1.0);
    }
    outColor = col;
    outUV = (f & 8) != 0 ? inUV * u.uvScale.xy : vec2(0.0);

    if ((f & 4) != 0)
    {
        vec4 clip = vec4(u.m[0].x*p.x + u.m[0].y*p.y + u.m[0].z*p.z + u.m[0].w,
                         u.m[1].x*p.x + u.m[1].y*p.y + u.m[1].z*p.z + u.m[1].w,
                         u.m[2].x*p.x + u.m[2].y*p.y + u.m[2].z*p.z + u.m[2].w,
                         u.m[3].x*p.x + u.m[3].y*p.y + u.m[3].z*p.z + u.m[3].w);
        if ((f & 32) != 0)
        {
            clip.x += inUV2.x * u.uvScale.z;
            clip.y += inUV2.y * u.uvScale.w;
        }
        float w = clip.w != 0.0 ? clip.w : 1.0;
        gl_Position = vec4(clip.x / w, clip.y / w, clip.z / w, 1.0);
    }
    else
    {
        vec4 q = vec4(p - u.origin.xyz, 1.0);
        gl_Position = vec4(dot(u.m[0], q), dot(u.m[1], q), dot(u.m[2], q), dot(u.m[3], q));
    }
}

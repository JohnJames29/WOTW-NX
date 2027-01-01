#version 460
// Pre-transformed vertices (UI, host menus, overlays): v0.81 RenderVertex.
// GL mapped clip z in [-w,w] to depth; deko3d uses [0,w]: z' = (z+w)/2.
layout (location = 0) in vec4 inPos;
layout (location = 1) in vec2 inUV;
layout (location = 2) in vec4 inColor;
layout (location = 0) out vec2 outUV;
layout (location = 1) out vec4 outColor;
void main()
{
    gl_Position = vec4(inPos.x, inPos.y, (inPos.z + inPos.w) * 0.5, inPos.w);
    outUV = inUV;
    outColor = inColor;
}

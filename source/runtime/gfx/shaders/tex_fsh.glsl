#version 460
// texture * interpolated color, identical to the v0.81 GLES fragment shader.
layout (location = 0) in vec2 inUV;
layout (location = 1) in vec4 inColor;
layout (location = 0) out vec4 outColor;
layout (binding = 0) uniform sampler2D tex0;
void main()
{
    outColor = texture(tex0, inUV) * inColor;
}

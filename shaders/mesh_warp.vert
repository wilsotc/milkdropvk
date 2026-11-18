#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUVOffset;
layout(location = 0) out vec2 vUV;
layout(location = 1) out vec2 vUVOffset;
layout(location = 2) out vec2 vGlobalUV;
layout(location = 3) out vec2 vPolar;
void main() {
    gl_Position = vec4(inPosition, 0.0, 1.0);
    vUV = inPosition * 0.5 + 0.5;
    vUVOffset = inUVOffset;
    vGlobalUV = globalWarpUV(vUV);
    vPolar = mdShaderWarpVertexPolar(vUV,gl_VertexIndex);
}

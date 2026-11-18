#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(set = 0, binding = 1) uniform sampler2D currentFrame;
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec2 vUVOffset;
layout(location = 2) in vec2 vGlobalUV;
layout(location = 0) out vec4 outColor;
#include "uv_stage_common.glsl"
void main() {
    outColor = uvStageColor(vUV, vGlobalUV, vUVOffset);
}

#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(set = 0, binding = 1) uniform sampler2D previousFrame;
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec2 vUVOffset;
layout(location = 2) in vec2 vGlobalUV;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 center = ubo.motion.zw;
    vec2 p = (vUV - center) / max(ubo.style.xy, vec2(0.1));
    float radius = length(p);
    float theta = atan(p.y, p.x);
    vec2 prevUV = vGlobalUV + vUVOffset;
    // Original black-border mode, clamped-edge mode, or true repeat-sampling.
    // Repeat uses the renderer's repeat sampler; border/clamp use border sampler.
    if (ubo.meshDebug.w > 0.5 && ubo.meshDebug.w < 1.5) {
        vec2 halfTexel = 0.5 / vec2(textureSize(previousFrame, 0));
        prevUV = clamp(prevUV, halfTexel, vec2(1.0) - halfTexel);
    }
    vec3 history = texture(previousFrame, prevUV).rgb;

    float glimmer = 0.5 + 0.5 * sin(12.0 * radius - ubo.time * 1.3 + 3.0 * theta);
    vec3 tint = 0.5 + 0.5 * cos(ubo.time * 0.17 + vec3(0.0, 2.1, 4.2) + radius * 3.0);
    // feedback.w is 1 when a .milk preset is active. Keep the original
    // procedural color seed only for the built-in no-preset demonstration.
    vec3 seed = (1.0 - clamp(ubo.feedback.w, 0.0, 1.0)) *
        (0.004 + 0.018 * ubo.audio.w) * glimmer * tint;
    outColor = vec4(clamp(history * ubo.feedback.z + seed, 0.0, 1.0), 1.0);
}

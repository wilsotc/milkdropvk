// Shared *actual GPU* global transform for feedback, mesh feedback, and
// presentation-only UV diagnostics. Keep the CPU mirror in warp_uv_math.h.
#ifndef MILKDROPVK_WARP_UV_COMMON
#define MILKDROPVK_WARP_UV_COMMON
layout(std140, set = 0, binding = 0) uniform GlobalUniforms {
    float time;
    vec2 resolution;
    vec4 audio;
    vec4 feedback;      // zoom, rotation, decay, preset-active flag (w)
    vec4 motion;        // dx, dy, cx, cy
    vec4 style;         // sx, sy, warp, reserved
    vec4 meshDebug;     // cols, rows, destination grid, address mode
    vec4 uvDiagnostic;  // stage diagnostic, invert, gamma, classic filter flags
    vec4 echoParams; // alpha, zoom, signed orientation, classic hue amount
    vec4 shaderTiming; // fps, frame index, reserved
    vec4 shaderAudio; // bass, mid, treb, vol relative beat readings
    vec4 shaderAudioAtt; // attenuated levels
    vec4 blurRanges12; // blur 1/2 min/max
    vec4 blurRanges3Edge; // blur 3 min/max and blur1 edge darken
    vec4 shaderQ[8]; // EEL q1..q32, four packed per vec4
    vec4 shaderPreset;
    vec4 shaderRandPreset;
    mat4x3 shaderRotations[24];
    vec4 shaderHueCorners[4];
} ubo;

vec2 globalWarpUV(vec2 uv) {
    vec2 center = ubo.motion.zw;
    vec2 p = (uv - center) / max(ubo.style.xy, vec2(0.1));
    float zoom = max(ubo.feedback.x + 0.012 * ubo.audio.x, 0.1);
    float angle = ubo.feedback.y + 0.006 * ubo.audio.y;
    float c = cos(angle), s = sin(angle);
    mat2 rotation = mat2(c, s, -s, c);
    float radius = length(p);
    float theta = atan(p.y, p.x);
    float distortion = 1.0 + 0.003 * ubo.style.z *
        sin(14.0 * radius - ubo.time * 0.7 + 5.0 * theta);
    return rotation * (p * distortion / zoom) + center + ubo.motion.xy;
}

// The EEL mesh supplies an *offset*, relative to a preset-only global map;
// adding it to the live global warp preserves manual Q/E, A/D adjustments.
vec2 finalWarpUV(vec2 uv, vec2 meshOffset) {
    return globalWarpUV(uv) + meshOffset;
}
#endif

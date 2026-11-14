#version 450

// Mesh fragment: interpolation of CPU per-pixel EEL offsets is added to
// the existing uniform transform (so keyboard offsets still work).
layout(std140, set = 0, binding = 0) uniform GlobalUniforms {
    float time;
    vec2 resolution;
    vec4 audio;
    vec4 feedback; // zoom, rotation, decay, unused
    vec4 motion;   // dx, dy, cx, cy
    vec4 style;
    vec4 meshDebug; // cols, rows, wireframe, address mode    // sx, sy, warp, unused
} ubo;
layout(set = 0, binding = 1) uniform sampler2D previousFrame;
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec2 vUVOffset;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 center = ubo.motion.zw;
    vec2 p = vUV - center;
    vec2 stretch = max(ubo.style.xy, vec2(0.1));
    p /= stretch;
    float zoom = max(ubo.feedback.x + 0.012 * ubo.audio.x, 0.1);
    float angle = ubo.feedback.y + 0.006 * ubo.audio.y;
    float c = cos(angle), s = sin(angle);
    mat2 rotation = mat2(c, s, -s, c);
    float radius = length(p);
    float theta = atan(p.y, p.x);
    float distortion = 1.0 + 0.003 * ubo.style.z * sin(14.0 * radius - ubo.time * 0.7 + 5.0 * theta);
    vec2 prevUV = rotation * (p * distortion / zoom) + center + ubo.motion.xy + vUVOffset;
    // TEMPORARY UV DIAGNOSTIC (delete/revert after investigating).
    // Inspect the *unmodified* source UV before address-mode clamping or repeat.
    // Yellow = non-finite UV; magenta = outside [0, 1].
    // This diagnostic is rendered into the ping-pong feedback texture, so the
    // colors can leave trails. Restart after reverting it to clear those trails.
#define MILKDROPVK_DEBUG_UV_RANGE 1
#if MILKDROPVK_DEBUG_UV_RANGE
    if (any(isnan(prevUV)) || any(isinf(prevUV))) {
        outColor = vec4(1.0, 1.0, 0.0, 1.0);
        return;
    }
    if (any(lessThan(prevUV, vec2(0.0))) ||
        any(greaterThan(prevUV, vec2(1.0)))) {
        outColor = vec4(1.0, 0.0, 1.0, 1.0);
        return;
    }
#endif

    // Original black-border mode, clamped-edge mode, or true repeat-sampling.
    // Repeat uses the renderer's repeat sampler; border/clamp use border sampler.
    if (ubo.meshDebug.w > 0.5 && ubo.meshDebug.w < 1.5) {
        vec2 halfTexel = 0.5 / vec2(textureSize(previousFrame, 0));
        prevUV = clamp(prevUV, halfTexel, vec2(1.0) - halfTexel);
    }
    vec3 history = texture(previousFrame, prevUV).rgb;

    float glimmer = 0.5 + 0.5 * sin(12.0 * radius - ubo.time * 1.3 + 3.0 * theta);
    vec3 tint = 0.5 + 0.5 * cos(ubo.time * 0.17 + vec3(0.0, 2.1, 4.2) + radius * 3.0);
    vec3 seed = (0.004 + 0.018 * ubo.audio.w) * glimmer * tint;
    outColor = vec4(clamp(history * ubo.feedback.z + seed, 0.0, 1.0), 1.0);
}

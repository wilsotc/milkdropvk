#version 450

layout(std140, set = 0, binding = 0) uniform GlobalUniforms {
    float time;
    vec2 resolution;
} ubo;

layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = vUV * 0.5;
    vec2 centered = uv - vec2(0.5);

    float aspect = ubo.resolution.x / max(ubo.resolution.y, 1.0);
    centered.x *= aspect;

    float r = length(centered);
    float angle = atan(centered.y, centered.x);

    float pulse = 0.5 + 0.5 * sin(10.0 * r - ubo.time * 2.5);
    float swirl = 0.5 + 0.5 * sin(angle * 6.0 + ubo.time * 1.7);
    float bands = 0.5 + 0.5 * sin((uv.x + uv.y) * 8.0 + ubo.time * 1.2);

    vec3 color = vec3(
        0.15 + 0.65 * pulse,
        0.10 + 0.55 * swirl,
        0.20 + 0.50 * bands
    );

    outColor = vec4(color, 1.0);
}

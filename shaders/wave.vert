#version 450

layout(std140, set = 0, binding = 0) uniform GlobalUniforms {
    float time;
    vec2 resolution;
} ubo;

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec4 inColor;

layout(location = 0) out vec4 vColor;

void main() {
    gl_Position = vec4(inPos, 0.0, 1.0);
    gl_PointSize = 2.0; // Used by MilkDrop's dotted builtin waveform
    vColor = inColor;
}

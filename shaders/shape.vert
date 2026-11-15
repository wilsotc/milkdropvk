#version 450

layout(std140, set = 0, binding = 0) uniform GlobalUniforms {
    float time;
    vec2 resolution;
} ubo;

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec4 inColor;

layout(location = 2) in vec2 inUV;
layout(location = 3) in float inTextured;
layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;
layout(location = 2) flat out int vTextured;

void main() {
    gl_Position = vec4(inPos, 0.0, 1.0);
    vColor = inColor;
    vUV = inUV;
    vTextured = inTextured > 0.5 ? 1 : 0;
}

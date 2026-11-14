#version 450
layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUVOffset;
layout(location = 0) out vec2 vUV;
layout(location = 1) out vec2 vUVOffset;
void main() {
    gl_Position = vec4(inPosition, 0.0, 1.0);
    vUV = inPosition * 0.5 + 0.5;
    vUVOffset = inUVOffset;
}

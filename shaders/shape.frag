#version 450
// Feedback texturing must sample last frame, never the active attachment.
layout(set = 0, binding = 1) uniform sampler2D previousFeedback;
layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUV;
layout(location = 2) flat in int vTextured;
layout(location = 0) out vec4 outColor;
void main() {
    outColor = vColor;
    if (vTextured != 0)
        outColor *= texture(previousFeedback, vUV);
}

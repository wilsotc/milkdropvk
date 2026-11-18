#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
#include "hdr_present.glsl"
layout(set = 0, binding = 1) uniform sampler2D currentFrame;
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 result = texture(currentFrame, vUV).rgb;
    // Video echo is the FIRST classic composite operation. Re-sample the
    // already-rendered current feedback image, not a previous feedback image.
    // Only the swapchain receives this effect; recursion stays untouched.
    if (ubo.echoParams.x > 0.001) {
        int orient = int(ubo.echoParams.z);
        vec2 uv = vUV;
        if ((orient % 2) != 0) uv.x = 1.0 - uv.x;
        if (orient == 2 || orient == 3) uv.y = 1.0 - uv.y;
        uv = vec2(0.5) + (uv - vec2(0.5)) / ubo.echoParams.y;
        vec3 echoed = texture(currentFrame, uv).rgb;
        result = mix(result, echoed, clamp(ubo.echoParams.x, 0.0, 1.0));
    }
    // MilkDrop fGammaAdj redraws the image additively: the resulting color
    // is min(1, image * gamma), NOT pow(image, 1/gamma). One multiply
    // is equivalent to all whole-unit and fractional additive passes,
    // ignoring intermediate 8-bit quantization. It never enters feedback.
    // For the classic composite, reproduce the animated diffuse tint on
    // the two triangles of the original screen quad. The raw corner array
    // is shared with programmable hue_shader, but the original fixed path
    // assigns its four phase indices TL, TR, BL, BR instead.
    vec3 tint = vec3(1.0);
    if (ubo.echoParams.w > 0.001) {
        vec2 p = clamp(vUV, vec2(0.0), vec2(1.0));
        vec3 tl = ubo.shaderHueCorners[0].rgb;
        vec3 tr = ubo.shaderHueCorners[1].rgb;
        vec3 bl = ubo.shaderHueCorners[2].rgb;
        vec3 br = ubo.shaderHueCorners[3].rgb;
        vec3 hue = p.x + p.y <= 1.0
            ? (1.0 - p.x - p.y)*tl + p.x*tr + p.y*bl
            : (p.x + p.y - 1.0)*br + (1.0 - p.y)*tr + (1.0 - p.x)*bl;
        tint = mix(vec3(1.0), hue, clamp(ubo.echoParams.w, 0.0, 1.0));
    }
    vec3 gammaAdjusted = result * ubo.uvDiagnostic.z * tint;
    // Original SDR precision/clipping is retained; HDR headroom is display-only.
    int filters = int(ubo.uvDiagnostic.w + 0.5);
    if (ubo.shaderTiming.z < 0.5 || ubo.shaderTiming.z > 2.5 ||
        filters != 0 || ubo.uvDiagnostic.y > 0.5)
        result = clamp(gammaAdjusted, vec3(0.0), vec3(1.0));
    else
        result = gammaAdjusted;
    // Classic fixed-function filters run in this exact order after gamma.
    // The bit mask is packed by classic_composite::flags into the spare
    // fourth component of the existing std140 vec4 (no UBO layout change).
    if ((filters & 1) != 0) { // bBrighten
        vec3 inverted = vec3(1.0) - result;
        result = vec3(1.0) - inverted * inverted;
    }
    if ((filters & 2) != 0) { // bDarken
        result *= result;
    }
    if ((filters & 4) != 0) { // bSolarize
        result = 2.0 * result * (vec3(1.0) - result);
    }
    // bInvert is a presentation-only MilkDrop output operation. Apply it
    // after the feedback buffer is rendered, never during feedback sampling.
    if (ubo.uvDiagnostic.y > 0.5) {
        result = vec3(1.0) - result;
    }
    // Screen-space *destination* mesh grid. It is drawn after feedback so
    // diagnostic lines never accumulate in the recursive feedback textures.
    if (ubo.meshDebug.z > 0.5) {
        vec2 cells = vUV * max(ubo.meshDebug.xy, vec2(2.0));
        vec2 f = fract(cells);
        vec2 distanceToGrid = min(f, 1.0 - f);
        vec2 pixelFootprint = max(fwidth(cells), vec2(0.0001));
        float gridLine = 1.0 - smoothstep(0.0, 1.4,
            min(distanceToGrid.x / pixelFootprint.x,
                distanceToGrid.y / pixelFootprint.y));
        result = mix(result, vec3(1.0, 0.85, 0.18), gridLine * 0.65);
    }
    outColor = vec4(mdPresentColor(result), 1.0);
}

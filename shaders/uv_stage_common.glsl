// Presentation-only UV inspection. Never written into ping-pong feedback.
// Requires warp_uv_common.glsl and currentFrame sampler.
#ifndef MILKDROPVK_UV_STAGE_COMMON
#define MILKDROPVK_UV_STAGE_COMMON
bool uvInvalid(vec2 p) { return any(isnan(p)) || any(isinf(p)); }
bool uvOutside(vec2 p) {
    return any(lessThan(p, vec2(0.0))) || any(greaterThan(p, vec2(1.0)));
}
vec4 uvStageColor(vec2 baseUV, vec2 delta) {
    vec2 globalUV = globalWarpUV(baseUV);
    vec2 finalUV = globalUV + delta;
    int mode = int(ubo.uvDiagnostic.x + 0.5);
    vec3 color = vec3(0.0);
    if (mode == 1) {
        color = vec3(baseUV, 0.16); // base destination UV
    } else if (mode == 2 || mode == 3) {
        vec2 shown = mode == 2 ? globalUV : finalUV;
        if (uvInvalid(shown)) return vec4(1.0, 1.0, 0.0, 1.0);
        if (uvOutside(shown)) return vec4(1.0, 0.0, 1.0, 1.0);
        color = vec3(shown, 0.18); // show the mapped UV explicitly
    } else if (mode == 4) {
        if (uvInvalid(finalUV)) return vec4(1.0, 1.0, 0.0, 1.0);
        // Offset visualization: neutral grey is no difference.
        color = clamp(vec3(0.5 + 8.0 * delta.x,
                           0.5 + 8.0 * delta.y, 0.5), 0.0, 1.0);
    } else { // 5: magenta current-frame out-of-range, no trail pollution
        color = texture(currentFrame, baseUV).rgb;
        if (uvInvalid(finalUV)) return vec4(1.0, 1.0, 0.0, 1.0);
        if (uvOutside(finalUV)) color = vec3(1.0, 0.0, 1.0);
    }
    // Optional grid is screen/destination space, never source-UV geometry.
    if (ubo.meshDebug.z > 0.5) {
        vec2 cells = baseUV * max(ubo.meshDebug.xy, vec2(2.0));
        vec2 f = fract(cells);
        vec2 edge = min(f, 1.0 - f);
        vec2 width = max(fwidth(cells), vec2(0.0001));
        float alpha = 1.0 - smoothstep(0.0, 1.4,
             min(edge.x / width.x, edge.y / width.y));
        color = mix(color, vec3(1.0, 0.85, 0.18), alpha * 0.65);
    }
    return vec4(color, 1.0);
}
#endif

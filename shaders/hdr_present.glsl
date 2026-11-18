// Optional Vulkan display conversion, not part of Ryan Geiss's .milk language.
// Geiss's 2.25c feedback canvas remains RGBA8 UNORM and clamps at [0,1].
// The presentation shader may produce values >1; preserve them only when
// the OS actually negotiated an HDR swapchain.
#ifndef MILKDROPVK_HDR_PRESENT_GLSL
#define MILKDROPVK_HDR_PRESENT_GLSL

vec3 mdSrgbToLinear(vec3 c) {
    c = max(c, vec3(0.0));
    return mix(c / 12.92,
               pow((c + vec3(0.055)) / 1.055, vec3(2.4)),
               greaterThan(c, vec3(0.04045)));
}

float mdPqChannel(float nits) {
    // SMPTE ST 2084 (PQ): input is absolute light in cd/m^2.
    const float m1 = 2610.0 / 16384.0;
    const float m2 = 2523.0 / 32.0;
    const float c1 = 3424.0 / 4096.0;
    const float c2 = 2413.0 / 128.0;
    const float c3 = 2392.0 / 128.0;
    float l = pow(clamp(nits / 10000.0, 0.0, 1.0), m1);
    return pow((c1 + c2 * l) / (1.0 + c3 * l), m2);
}

vec3 mdPresentColor(vec3 color) {
    // The uniform is intentionally in an existing reserved std140 slot:
    // 0=SDR UNORM; 1=scRGB FP16 linear; 2=HDR10 BT.2020/PQ;
    // 3=SDR SRGB attachment (hardware performs the linear->sRGB OETF).
    int mode = int(ubo.shaderTiming.z + 0.5);
    if (mode == 0) return clamp(color, vec3(0.0), vec3(1.0));
    vec3 linear709 = mdSrgbToLinear(color);
    if (mode == 3) return clamp(linear709, vec3(0.0), vec3(1.0));

    float paperWhiteNits = clamp(ubo.shaderTiming.w, 80.0, 400.0);
    if (mode == 1) {
        // scRGB: unit 1.0 represents 80 cd/m^2.
        return linear709 * (paperWhiteNits / 80.0);
    }
    // IEC 61966-2-1/BT.709 linear primaries -> BT.2020 linear primaries.
    vec3 bt2020 = vec3(
        dot(linear709, vec3(0.627404, 0.329283, 0.043313)),
        dot(linear709, vec3(0.069097, 0.919540, 0.011362)),
        dot(linear709, vec3(0.016391, 0.088013, 0.895595)));
    return vec3(mdPqChannel(bt2020.r * paperWhiteNits),
                mdPqChannel(bt2020.g * paperWhiteNits),
                mdPqChannel(bt2020.b * paperWhiteNits));
}
#endif

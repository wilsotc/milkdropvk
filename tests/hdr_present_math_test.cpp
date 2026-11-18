#include "renderer/vulkan/hdr_present_math.h"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace hdr_present;

static void close(float a, float b, float tolerance = 0.0002f) {
    assert(std::abs(a-b) <= tolerance);
}

int main() {
    // Original shader output is clamped to eight-bit-compatible [0,1] for SDR.
    auto sdr = encode({1.8f, -0.25f, 0.5f}, Mode::SdrUnorm);
    close(sdr[0], 1.0f);
    close(sdr[1], 0.0f);
    close(sdr[2], 0.5f);

    // A hardware-sRGB framebuffer receives linear data, not encoded data.
    auto srgb = encode({0.5f, 0.0f, 1.0f}, Mode::SdrSrgb);
    close(srgb[0], 0.214041f);
    close(srgb[2], 1.0f);

    // scRGB uses linear Rec.709 primaries and 80 nits / 1.0; 200-nit white
    // is represented by 2.5, and superwhite shader outputs remain >2.5.
    auto sc = encode({1.0f, 1.0f, 1.0f}, Mode::ScRgbLinear, 200.0f);
    close(sc[0], 2.5f);
    close(sc[1], 2.5f);
    close(sc[2], 2.5f);
    const auto over = encode({1.8f, 0.0f, 0.0f}, Mode::ScRgbLinear, 200.0f);
    assert(over[0] > sc[0]);
    close(over[1], 0.0f);

    // 200-nit neutral white maps to the ST2084 code value for 200 cd/m^2.
    auto pqWhite = encode({1.0f, 1.0f, 1.0f}, Mode::Hdr10Pq, 200.0f);
    const float target = pqEncodeNits(200.0f);
    for (const float c : pqWhite) close(c, target, 0.0002f);
    assert(target > 0.5f && target < 0.65f);
    close(pqEncodeNits(10000.0f), 1.0f);
    close(pqEncodeNits(0.0f), 0.00000073096f, 0.0000001f);
    auto pqRed = encode({1.0f, 0.0f, 0.0f}, Mode::Hdr10Pq, 200.0f);
    assert(pqRed[0] > pqRed[1] && pqRed[1] > pqRed[2]);
    auto bright = encode({2.0f, 0.0f, 0.0f}, Mode::Hdr10Pq, 200.0f);
    assert(bright[0] > pqRed[0]);
    // Defensive host policy rejects paper-white outside 80..400 nits;
    // GLSL/CPU conversion also clamps in case of invalid UBO contents.
    auto bounded = encode({1.0f, 1.0f, 1.0f}, Mode::ScRgbLinear, 999.0f);
    close(bounded[0], 5.0f);

    std::cout << "HDR color conversion reference tests passed\n";
}

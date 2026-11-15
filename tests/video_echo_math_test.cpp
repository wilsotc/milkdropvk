#include "milkdrop/classic_video_echo_math.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

static bool near(float a, float b) { return std::abs(a - b) < 1e-5f; }
int main() {
    using namespace classic_video_echo;
    assert(orientation(4.8) == 0);
    assert(orientation(7.9) == 3);
    assert(orientation(-5.8) == -1);
    assert(orientation(std::numeric_limits<double>::infinity()) == 0);
    assert(orientation(1e30) == 0); // finite and safe to reduce modulo 4
    assert(!active(0.0f));
    assert(!active(0.001f));
    assert(active(0.002f));
    auto check = [&](int mode, float x, float y) {
        const auto p = uv(0.2f, 0.7f, 1.0f, mode);
        assert(near(p[0], x) && near(p[1], y));
    };
    check(0, 0.2f, 0.7f);
    check(1, 0.8f, 0.7f);
    check(2, 0.2f, 0.3f);
    check(3, 0.8f, 0.3f);
    check(7, 0.8f, 0.3f);
    check(-1, 0.8f, 0.7f); // signed odd mode only flips X
    const auto zoom2 = uv(0.2f, 0.7f, 2.0f, 0);
    assert(near(zoom2[0], 0.35f) && near(zoom2[1], 0.6f));
    const auto zoomOut = uv(0.2f, 0.7f, 0.5f, 0);
    assert(near(zoomOut[0], -0.1f) && near(zoomOut[1], 0.9f));
    const auto tiny = uv(0.2f, 0.7f, 0.0f, 0);
    assert(near(tiny[0], -299.5f)); // zoom floor 0.001
    const auto big = uv(0.2f, 0.7f, 1e5f, 0);
    assert(near(big[0], 0.4997f)); // zoom ceiling 1000
    const std::array<float, 3> main{0.2f, 0.4f, 0.8f};
    const std::array<float, 3> second{0.8f, 0.6f, 0.2f};
    assert(blend(main, second, 0.0f) == main);
    assert(blend(main, second, 0.001f) == main);
    const auto full = blend(main, second, 1.0f);
    for (int i = 0; i < 3; ++i) assert(near(full[i], second[i]));
    const auto half = blend(main, second, 0.5f);
    assert(near(half[0], 0.5f) && near(half[1], 0.5f) && near(half[2], 0.5f));
    std::cout << "video_echo_math_test passed\n";
}

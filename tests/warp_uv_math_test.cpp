#include "renderer/warp_uv_math.h"

#include <cassert>
#include <cmath>
#include <iostream>

namespace {
bool near(double a, double b, double tolerance = 1e-5) {
    return std::fabs(a - b) < tolerance;
}
}

int main() {
    WarpUvParameters p{};
    p.zoom = 1.0;
    p.rotation = 0.0;
    const auto identity = warpUvStages({0.25, 0.75}, {0.0, 0.0}, p);
    assert(near(identity.global.u, 0.25));
    assert(near(identity.finalUv.v, 0.75));
    assert(!warpUvOutside(identity.finalUv));

    p.dx = 0.1;
    p.dy = -0.2;
    const auto shifted = warpUvStages({0.25, 0.75}, {0.02, 0.03}, p);
    assert(near(shifted.global.u, 0.35));
    assert(near(shifted.global.v, 0.55));
    assert(near(shifted.finalUv.u, 0.37));
    assert(near(shifted.finalUv.v, 0.58));

    // Global source UV may be outside even with ZERO per-pixel displacement.
    p.dx = 0.4;
    p.dy = 0;
    const auto outside = warpUvStages({0.9, 0.5}, {}, p);
    assert(warpUvOutside(outside.global));
    assert(warpUvOutside(outside.finalUv));

    // Rotating the x-axis by 90 degrees turns right into up.
    p.dx = 0;
    p.rotation = 3.14159265358979323846 / 2.0;
    const auto rotated = warpUvStages({0.75, 0.5}, {}, p);
    assert(near(rotated.global.u, 0.5));
    assert(near(rotated.global.v, 0.75));

    // The manual global rotation/zoom is applied first, then the mesh delta.
    p.rotation = 0;
    p.zoom = 2.0;
    p.audioBass = 0.5;
    p.audioMid = 0.0;
    const auto zoomed = warpUvStages({0.75, 0.5}, {0.08, 0.0}, p);
    assert(near(zoomed.global.u, 0.5 + 0.25 / (2.0 + 0.006)));
    assert(near(zoomed.finalUv.u - zoomed.global.u, 0.08));

    // Reversed source mapping is detected using final source UV triangles.
    assert(warpUvTriangleArea({0,0}, {1,0}, {0,1}) > 0);
    assert(warpUvTriangleArea({0,0}, {-1,0}, {0,1}) < 0);
    assert(near(warpUvTriangleArea({0,0}, {1,0}, {2,0}), 0));
    std::cout << "warp_uv_math_test passed\n";
}

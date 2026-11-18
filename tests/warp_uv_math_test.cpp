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
    assert(near(shifted.global.u, 0.15));
    assert(near(shifted.global.v, 0.95));
    assert(near(shifted.finalUv.u, 0.17));
    assert(near(shifted.finalUv.v, 0.98));

    // Global source UV may be outside even with ZERO per-pixel displacement.
    p.dx = -0.4;
    p.dy = 0;
    const auto outside = warpUvStages({0.9, 0.5}, {}, p);
    assert(warpUvOutside(outside.global));
    assert(warpUvOutside(outside.finalUv));

    // Source UV uses top-down coordinates: positive rotation maps right to down.
    p.dx = 0;
    p.rotation = 3.14159265358979323846 / 2.0;
    const auto rotated = warpUvStages({0.75, 0.5}, {}, p);
    assert(near(rotated.global.u, 0.5));
    assert(near(rotated.global.v, 0.75));

    // No implicit audio offset for a loaded preset; mesh delta is added last.
    p.rotation = 0;
    p.zoom = 2.0;
    p.audioBass = 0.5;
    p.audioMid = 0.0;
    const auto zoomed = warpUvStages({0.75, 0.5}, {0.08, 0.0}, p);
    assert(near(zoomed.global.u, 0.5 + 0.25 / 2.0));
    assert(near(zoomed.finalUv.u - zoomed.global.u, 0.08));

    // Zoom is about the screen center, then stretch is about the authored center.
    p = {}; p.zoom=2; p.rotation=0; p.cx=0.25; p.sx=2;
    assert(near(warpUvGlobal({0.75,0.5},p).u,0.4375));
    const auto a=warpAspect(1600,900);
    assert(near(a.u,1) && near(a.v,0.5625));
    assert(near(warpMathRadius({0,0},a),1));
    assert(near(warpMathPosition({0,0},a).v,0.21875));
    p={}; p.zoom=2; p.rotation=0; p.zoomExponent=2;
    const auto corner=warpUvGlobal({1,1},p);
    assert(near(corner.u,0.625) && near(corner.v,0.625));
    p.zoomExponent=1; p.zoom=1; p.aspectX=a.u; p.aspectY=a.v;
    p.dy=0.1;
    assert(near(warpUvGlobal({0.5,0.5},p).v,0.5-0.1/0.5625));
    // Frozen warp: varying wall-clock time has no effect when speed=0.
    p.dy=0; p.warp=1; p.warpAnimSpeed=0;
    const auto frozen=warpUvGlobal({0.75,0.4},p);
    p.time=17;
    assert(near(warpUvGlobal({0.75,0.4},p).u,frozen.u));
    p.warpAnimSpeed=1;
    assert(!near(warpUvGlobal({0.75,0.4},p).u,frozen.u));
    // Reversed source mapping is detected using final source UV triangles.
    assert(warpUvTriangleArea({0,0}, {1,0}, {0,1}) > 0);
    assert(warpUvTriangleArea({0,0}, {-1,0}, {0,1}) < 0);
    assert(near(warpUvTriangleArea({0,0}, {1,0}, {2,0}), 0));
    std::cout << "warp_uv_math_test passed\n";
}

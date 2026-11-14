#pragma once

// CPU mirror of shaders/warp_uv_common.glsl. This deliberately consumes the
// renderer's effective uniform values (including audio and manual offsets),
// rather than the preset's original state. Tests exercise this numeric mirror;
// only the shader evaluates actual fragments.
#include <algorithm>
#include <cmath>

struct WarpUvPoint {
    double u = 0.0;
    double v = 0.0;
};

struct WarpUvParameters {
    double time = 0.0;
    double zoom = 1.004;
    double rotation = 0.002;
    double dx = 0.0, dy = 0.0;
    double cx = 0.5, cy = 0.5;
    double sx = 1.0, sy = 1.0;
    double warp = 0.0;
    double audioBass = 0.0, audioMid = 0.0;
};

inline WarpUvPoint warpUvGlobal(WarpUvPoint uv, const WarpUvParameters& p) {
    const double x = (uv.u - p.cx) / std::max(p.sx, 0.1);
    const double y = (uv.v - p.cy) / std::max(p.sy, 0.1);
    const double zoom = std::max(p.zoom + 0.012 * p.audioBass, 0.1);
    const double angle = p.rotation + 0.006 * p.audioMid;
    const double radius = std::hypot(x, y);
    const double theta = std::atan2(y, x);
    const double distortion = 1.0 + 0.003 * p.warp *
        std::sin(14.0 * radius - p.time * 0.7 + 5.0 * theta);
    const double xx = x * distortion / zoom;
    const double yy = y * distortion / zoom;
    const double c = std::cos(angle), s = std::sin(angle);
    return {c * xx - s * yy + p.cx + p.dx,
            s * xx + c * yy + p.cy + p.dy};
}

struct WarpUvStages {
    WarpUvPoint base;
    WarpUvPoint global;
    WarpUvPoint finalUv;
};

inline WarpUvStages warpUvStages(WarpUvPoint base, WarpUvPoint delta,
                                  const WarpUvParameters& params) {
    const auto global = warpUvGlobal(base, params);
    return {base, global, {global.u + delta.u, global.v + delta.v}};
}

inline bool warpUvInvalid(WarpUvPoint uv) {
    return !std::isfinite(uv.u) || !std::isfinite(uv.v);
}

inline bool warpUvOutside(WarpUvPoint uv) {
    return warpUvInvalid(uv) || uv.u < 0.0 || uv.u > 1.0 ||
           uv.v < 0.0 || uv.v > 1.0;
}

inline double warpUvTriangleArea(WarpUvPoint a, WarpUvPoint b, WarpUvPoint c) {
    return (b.u-a.u) * (c.v-a.v) - (b.v-a.v) * (c.u-a.u);
}

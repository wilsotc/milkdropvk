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
    double zoomExponent = 1.0, warpScale = 1.0, warpAnimSpeed = 1.0;
    double aspectX = 1.0, aspectY = 1.0;
    bool preset = true;
    double audioBass = 0.0, audioMid = 0.0;
};

// Original preset space uses the longer canvas dimension as unit scale.
inline WarpUvPoint warpAspect(double width, double height) {
    if (width <= 0 || height <= 0) return {1,1};
    return {std::min(1.0,width/height),std::min(1.0,height/width)};
}
inline WarpUvPoint warpMathPosition(WarpUvPoint uv, WarpUvPoint aspect) {
    return {(uv.u-0.5)*aspect.u+0.5,(uv.v-0.5)*aspect.v+0.5};
}
inline double warpMathRadius(WarpUvPoint uv, WarpUvPoint aspect) {
    return std::hypot((2*uv.u-1)*aspect.u,(2*uv.v-1)*aspect.v) /
           std::hypot(aspect.u,aspect.v);
}
inline double warpMathAngle(WarpUvPoint uv, WarpUvPoint aspect) {
    const auto pos=warpMathPosition(uv,aspect);
    const double angle=std::atan2(pos.v-0.5,pos.u-0.5);
    return angle<0 ? angle+6.28318530717958647692 : angle;
}
// Reference transform order: zoom about the screen center, stretch about
// cx/cy, animated displacement, rotation, reverse translation, inverse aspect.
// Positive zoom domain and finite safety bounds are deliberate port policy.
inline WarpUvPoint warpUvPreset(WarpUvPoint uv, const WarpUvParameters& p) {
    const WarpUvPoint aspect{p.aspectX,p.aspectY};
    const double x=2*uv.u-1, y=1-2*uv.v;
    const double exponent=std::pow(p.zoomExponent,2*warpMathRadius(uv,aspect)-1);
    const double z=std::clamp(std::pow(p.zoom,exponent),0.0001,10000.0);
    auto q=warpMathPosition(uv,aspect);
    q.u=((q.u-0.5)/z+0.5-p.cx)/p.sx+p.cx;
    q.v=((q.v-0.5)/z+0.5-p.cy)/p.sy+p.cy;
    const double t=p.time*p.warpAnimSpeed, k=1/p.warpScale;
    const double a=11.68+4*std::cos(1.413*t+10);
    const double b=8.77+3*std::cos(1.113*t+7);
    const double c=10.54+3*std::cos(1.233*t+3);
    const double d=11.49+4*std::cos(0.933*t+5);
    q.u+=0.0035*p.warp*(std::sin(0.333*t+k*(x*a-y*d))+std::cos(0.753*t-k*(x*b-y*c)));
    q.v+=0.0035*p.warp*(std::cos(0.375*t-k*(x*c+y*b))+std::sin(0.825*t+k*(x*a+y*d)));
    const double u=q.u-p.cx,v=q.v-p.cy, cs=std::cos(p.rotation),sn=std::sin(p.rotation);
    return {(cs*u-sn*v+p.cx-p.dx-0.5)/aspect.u+0.5,
            (sn*u+cs*v+p.cy-p.dy-0.5)/aspect.v+0.5};
}
inline WarpUvPoint warpUvGlobal(WarpUvPoint uv, const WarpUvParameters& p) {
    if (p.preset) return warpUvPreset(uv,p);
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

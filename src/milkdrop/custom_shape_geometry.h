#pragma once

#include "milkdrop/classic_overlay_geometry.h"
#include "renderer/render_types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Initial MilkDrop custom-shape subset: untextured, non-additive, single-instance
// polygons with centre/edge RGBA gradients and a one-pixel outline. The shape
// interpreter supplies one evaluated parameter block per enabled shape slot.
namespace custom_shape {
struct Params {
    bool enabled = false;
    int sides = 4;
    double x = 0.5, y = 0.5, rad = 0.1, ang = 0.0;
    std::array<float, 4> center{1, 1, 1, 1};
    std::array<float, 4> edge{1, 1, 1, 1};
    std::array<float, 4> border{1, 1, 1, 0};
};

inline std::vector<ShapeVertex> triangles(const Params& p, const FrameInfo& frame) {
    std::vector<ShapeVertex> out;
    if (!p.enabled || frame.width == 0 || frame.height == 0) return out;
    const int sides = std::clamp(p.sides, 3, 100);
    const double radius = std::clamp(p.rad, 0.0, 8.0);
    const double aspect = double(frame.height) / double(frame.width);
    if (!std::isfinite(p.x) || !std::isfinite(p.y) ||
        !std::isfinite(p.ang) || !std::isfinite(radius)) return out;
    out.reserve(static_cast<std::size_t>(sides) * (p.border[3] > 0 ? 9u : 3u));
    const auto make = [](double u, double v, const std::array<float,4>& rgba) {
        return classic_overlay::vertex(u, v, rgba[0], rgba[1], rgba[2], rgba[3]);
    };
    const auto point = [&](int i) -> WarpUvPoint {
        constexpr double twoPi = 6.28318530717958647692;
        const double angle = p.ang + (twoPi * i) / sides;
        return {p.x + radius * aspect * std::cos(angle),
                p.y + radius * std::sin(angle)};
    };
    if (radius > 0) {
        for (int i = 0; i < sides; ++i) {
            const auto a = point(i), b = point(i+1);
            // Each triangle has centre/edge RGBA to allow radial gradients.
            out.push_back(make(p.x,p.y,p.center));
            out.push_back(make(a.u,a.v,p.edge));
            out.push_back(make(b.u,b.v,p.edge));
        }
        if (p.border[3] > 0) {
            for (int i = 0; i < sides; ++i)
                classic_overlay::stroke(out, point(i), point(i+1), frame,
                    p.border[0], p.border[1], p.border[2], p.border[3]);
        }
    }
    return out;
}
} // namespace custom_shape

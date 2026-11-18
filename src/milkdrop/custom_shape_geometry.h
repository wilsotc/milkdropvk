#pragma once

#include "milkdrop/classic_overlay_geometry.h"
#include "renderer/render_types.h"
#include "renderer/wave_raster_passes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Each custom-shape instance supplies its own evaluated properties and texture
// coordinates. The shader samples the *previous* feedback image, not the image
// currently being written; additive mode is selected for each triangle batch.
namespace custom_shape {
struct Params {
    bool enabled = false;
    int sides = 4;
    bool textured = false;
    bool additive = false;
    bool thick = false;
    double texZoom = 1.0, texAng = 0.0;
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
        !std::isfinite(p.ang) || !std::isfinite(radius) ||
        !std::isfinite(p.texZoom) || !std::isfinite(p.texAng)) return out;
    out.reserve(static_cast<std::size_t>(sides) *
        (3u + (p.border[3] > 0 ? 6u * wave_raster::passCount(p.thick) : 0u)));
    const auto make = [&](double u, double v, const std::array<float,4>& rgba,
                          double tu, double tv, bool textureFill) {
        ShapeVertex result = classic_overlay::vertex(
            u, v, rgba[0], rgba[1], rgba[2], rgba[3]);
        result.u = static_cast<float>(tu);
        result.v = static_cast<float>(tv);
        result.textured = textureFill ? 1.0f : 0.0f;
        result.additive = p.additive ? 1.0f : 0.0f;
        return result;
    };
    // Shape-local UVs map the previous feedback texture onto the fan.
    // Zoom=1 covers the texture across the diameter; higher zoom samples
    // a smaller, centered region. UV v is down while .milk y is up.
    const double zoom = std::clamp(p.texZoom, 0.001, 1000.0);
    const auto texPoint = [&](int i) -> WarpUvPoint {
        constexpr double twoPi = 6.28318530717958647692;
        const double angle = p.texAng + twoPi * i / sides;
        return {0.5 + 0.5 * std::cos(angle) / zoom,
                0.5 - 0.5 * std::sin(angle) / zoom};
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
            const auto ta = texPoint(i), tb = texPoint(i+1);
            out.push_back(make(p.x,p.y,p.center,0.5,0.5,p.textured));
            out.push_back(make(a.u,a.v,p.edge,ta.u,ta.v,p.textured));
            out.push_back(make(b.u,b.v,p.edge,tb.u,tb.v,p.textured));
        }
        if (p.border[3] > 0) {
            // MilkDrop's thick border repeats the entire outline four times
            // at pixel offsets. Keep the fill single-pass, the original alpha
            // per stroke, and the ordering relative to the next instance.
            // Reuse the wave raster offsets in canvas pixels, not NDC units.
            for (std::size_t pass = 0; pass < wave_raster::passCount(p.thick); ++pass) {
                const auto offset = wave_raster::passOffset(pass);
                const double dx = double(offset.x) / frame.width;
                const double dy = double(offset.y) / frame.height;
                for (int i = 0; i < sides; ++i) {
                    auto a = point(i), b = point(i+1);
                    a.u += dx; a.v += dy;
                    b.u += dx; b.v += dy;
                    const std::size_t start = out.size();
                    classic_overlay::stroke(out, a, b, frame,
                        p.border[0], p.border[1], p.border[2], p.border[3]);
                    // Outlines stay untextured, even for a textured fill.
                    for (std::size_t j = start; j < out.size(); ++j)
                        out[j].additive = p.additive ? 1.0f : 0.0f;
                }
            }
        }
    }
    return out;
}
} // namespace custom_shape

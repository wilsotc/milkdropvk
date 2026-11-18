#pragma once

#include "renderer/render_types.h"
#include "renderer/warp_uv_math.h"

#include <algorithm>
#include <cmath>
#include <vector>

// Geometry for classic MilkDrop augmentation layers. All vertices use NDC,
// all colors use straight alpha, and the caller draws these into the feedback
// attachment (not the final composite). No Vulkan dependencies.
namespace classic_overlay {
inline ShapeVertex vertex(double u, double v, float r, float g, float b, float a) {
    return {static_cast<float>(2.0 * u - 1.0),
            static_cast<float>(2.0 * v - 1.0), r, g, b, a};
}
inline void rect(std::vector<ShapeVertex>& out, double x0, double y0,
                 double x1, double y1, float r, float g, float b, float a) {
    const auto bl = vertex(x0, y0, r, g, b, a);
    const auto br = vertex(x1, y0, r, g, b, a);
    const auto tl = vertex(x0, y1, r, g, b, a);
    const auto tr = vertex(x1, y1, r, g, b, a);
    out.insert(out.end(), {bl, br, tl, tl, br, tr});
}
inline void ring(std::vector<ShapeVertex>& out, float outerInset, float thickness,
                 float r, float g, float b, float a) {
    if (!(thickness > 0.0f) || !(a > 0.0f)) return;
    const double outside = std::clamp(double(outerInset), 0.0, 0.5);
    const double inside = std::clamp(outside + thickness, outside, 0.5);
    if (inside <= outside) return;
    const double left = outside, right = 1.0 - outside;
    const double innerL = inside, innerR = 1.0 - inside;
    // Nonoverlapping side and top/bottom quads: translucent corners must
    // not be shaded twice by ordinary source-alpha blending.
    rect(out, left, left, innerL, right, r, g, b, a);
    rect(out, innerR, left, right, right, r, g, b, a);
    rect(out, innerL, left, innerR, innerL, r, g, b, a);
    rect(out, innerL, innerR, innerR, right, r, g, b, a);
}
inline std::vector<ShapeVertex> borders(const PresetFeedback& p) {
    std::vector<ShapeVertex> out;
    out.reserve(48);
    ring(out, 0.0f, p.outerBorderSize,
         p.outerBorderR, p.outerBorderG, p.outerBorderB, p.outerBorderA);
    ring(out, p.outerBorderSize, p.innerBorderSize,
         p.innerBorderR, p.innerBorderG, p.innerBorderB, p.innerBorderA);
    return out;
}

// MilkDrop 2 DrawSprites: a black diamond with linear alpha falloff.
// The packed 8-bit vertex alpha truncates 3/32 * 255 to 23.
inline std::vector<ShapeVertex> centerDarkening(const PresetFeedback& p,
                                                 const FrameInfo& frame) {
    if (!p.darkenCenter || frame.width == 0 || frame.height == 0) return {};
    constexpr double halfY = 0.025; // 0.05 in clip coordinates
    const double halfX = halfY * std::min(1.0, double(frame.height) / frame.width);
    const auto c = vertex(0.5, 0.5, 0, 0, 0, 23.0f / 255.0f);
    const auto l = vertex(0.5-halfX, 0.5, 0, 0, 0, 0);
    const auto t = vertex(0.5, 0.5-halfY, 0, 0, 0, 0);
    const auto r = vertex(0.5+halfX, 0.5, 0, 0, 0, 0);
    const auto b = vertex(0.5, 0.5+halfY, 0, 0, 0, 0);
    return {c,l,t, c,t,r, c,r,b, c,b,l};
}

inline void stroke(std::vector<ShapeVertex>& out, WarpUvPoint from,
                   WarpUvPoint to, const FrameInfo& frame,
                   float r, float g, float b, float a) {
    // Make a one-screen-pixel wide quad; LINE_STRIP between independent
    // vectors would incorrectly join all grid points together.
    const double w = std::max(frame.width, 1u);
    const double h = std::max(frame.height, 1u);
    double ax = from.u * w, ay = from.v * h;
    double bx = to.u * w, by = to.v * h;
    const double len = std::hypot(bx - ax, by - ay);
    if (len < 0.5) { bx = ax + 0.5; by = ay + 0.5; }
    const double norm = std::max(std::hypot(bx-ax,by-ay), 1e-9);
    const double px = -(by-ay) * 0.5 / norm;
    const double py = (bx-ax) * 0.5 / norm;
    const auto a0 = vertex((ax-px)/w, (ay-py)/h, r,g,b,a);
    const auto a1 = vertex((ax+px)/w, (ay+py)/h, r,g,b,a);
    const auto b0 = vertex((bx-px)/w, (by-py)/h, r,g,b,a);
    const auto b1 = vertex((bx+px)/w, (by+py)/h, r,g,b,a);
    out.insert(out.end(), {a0, a1, b0, b0, a1, b1});
}
inline bool motionVisible(const PresetFeedback& p, const FrameInfo& frame) {
    return p.mvA >= 0.001f && p.mvX >= 1.0f && p.mvY >= 1.0f &&
           frame.width > 0 && frame.height > 0;
}

// Reconstruct the four local UVs from the same row-major triangle list
// submitted for warp. MilkDrop's motion vectors use bilinear interpolation
// of the grid, even though the rasterized warp uses triangles.
inline WarpUvPoint sampleMotionGrid(WarpUvPoint pos, const WarpUvParameters& warp,
                                    const std::vector<WarpMeshVertex>& mesh,
                                    unsigned cols, unsigned rows) {
    cols = std::clamp(cols, 2u, 128u);
    rows = std::clamp(rows, 2u, 96u);
    const double x = std::clamp(pos.u, 0.0, 1.0) * cols;
    const double y = std::clamp(pos.v, 0.0, 1.0) * rows;
    const auto ix = std::min(static_cast<unsigned>(x), cols - 1);
    const auto iy = std::min(static_cast<unsigned>(y), rows - 1);
    const double fx = x - ix, fy = y - iy;
    const bool local = mesh.size() == std::size_t(cols) * rows * 6;
    const std::size_t first = (std::size_t(iy) * cols + ix) * 6;
    auto corner = [&](unsigned dx, unsigned dy, unsigned offset) {
        auto uv = warpUvGlobal({double(ix + dx) / cols, double(iy + dy) / rows}, warp);
        if (local) {
            uv.u += mesh[first + offset].du;
            uv.v += mesh[first + offset].dv;
        }
        return uv;
    };
    const auto a = corner(0,0,0), b = corner(1,0,1);
    const auto c = corner(0,1,2), d = corner(1,1,5);
    const auto blend = [&](double a, double b, double c, double d) {
        return std::lerp(std::lerp(a,b,fx), std::lerp(c,d,fx), fy);
    };
    return {blend(a.u,b.u,c.u,d.u), blend(a.v,b.v,c.v,d.v)};
}

inline std::vector<ShapeVertex> motionVectors(
    const PresetFeedback& p, const FrameInfo& frame, const SoundInfo& sound,
    const std::vector<WarpMeshVertex>& mesh = {}, unsigned meshCols = 64,
    unsigned meshRows = 48) {
    std::vector<ShapeVertex> out;
    if (!motionVisible(p, frame)) return out;
    const double countX = std::clamp(double(p.mvX), 1.0, 64.0);
    const double countY = std::clamp(double(p.mvY), 1.0, 48.0);
    const unsigned cols = static_cast<unsigned>(countX);
    const unsigned rows = static_cast<unsigned>(countY);
    out.reserve(std::size_t(cols) * rows * 6);
    WarpUvParameters warp{};
    warp.time = frame.timeSeconds;
    warp.zoom = p.zoom; warp.rotation = p.rot;
    warp.dx = p.dx; warp.dy = p.dy;
    warp.cx = p.cx; warp.cy = p.cy;
    warp.sx = p.sx; warp.sy = p.sy; warp.warp = p.warp;
    warp.zoomExponent=p.zoomExponent; warp.warpScale=p.warpScale; warp.warpAnimSpeed=p.warpAnimSpeed;
    const auto aspect=warpAspect(frame.width,frame.height);
    warp.aspectX=aspect.u; warp.aspectY=aspect.v;
    (void)sound;
    const double minLength = 1.0 / frame.width;
    for (unsigned j = 0; j < rows; ++j) {
        for (unsigned i = 0; i < cols; ++i) {
            // Reference grid is bottom-up; Vulkan feedback UVs are top-down.
            // Fractional counts change spacing, not alpha. Exclude the edges.
            const WarpUvPoint pos{(double(i) + 0.25) / (countX - 0.75) + p.mvDX,
                1.0 - (double(j) + 0.25) / (countY - 0.75) + p.mvDY};
            if (pos.u <= 0.0001 || pos.u >= 0.9999 ||
                pos.v <= 0.0001 || pos.v >= 0.9999) continue;
            const auto sampled = sampleMotionGrid(pos, warp, mesh, meshCols, meshRows);
            // The reference draws from the anchor toward the *source* UV,
            // not the inverse delta. Do not clamp or wrap the endpoint.
            double dx = (sampled.u - pos.u) * p.mvL;
            double dy = (sampled.v - pos.v) * p.mvL;
            const double len = std::hypot(dx, dy);
            if (len <= 1e-8) { dx = minLength; dy = -minLength; }
            else if (len < minLength) { dx *= minLength / len; dy *= minLength / len; }
            stroke(out, pos, {pos.u + dx, pos.v + dy}, frame,
                   p.mvR, p.mvG, p.mvB, p.mvA);
        }
    }
    return out;
}
inline std::vector<ShapeVertex> generate(const PresetFeedback& p,
                                          const FrameInfo& frame, const SoundInfo& sound) {
    auto out = centerDarkening(p, frame);
    auto border = borders(p);
    out.insert(out.end(), border.begin(), border.end());
    auto motion = motionVectors(p, frame, sound);
    out.insert(out.end(), motion.begin(), motion.end());
    return out;
}
} // namespace classic_overlay

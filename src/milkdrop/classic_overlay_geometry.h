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
inline std::vector<ShapeVertex> motionVectors(
    const PresetFeedback& p, const FrameInfo& frame, const SoundInfo& sound) {
    std::vector<ShapeVertex> out;
    if (p.mvA <= 0.0f || p.mvX <= 0.0f || p.mvY <= 0.0f ||
        frame.width == 0 || frame.height == 0) return out;
    const unsigned cols = std::min(64u, static_cast<unsigned>(std::ceil(p.mvX)));
    const unsigned rows = std::min(48u, static_cast<unsigned>(std::ceil(p.mvY)));
    out.reserve(std::size_t(cols) * rows * 6);
    WarpUvParameters warp{};
    warp.time = frame.timeSeconds;
    warp.zoom = p.zoom; warp.rotation = p.rot;
    warp.dx = p.dx; warp.dy = p.dy;
    warp.cx = p.cx; warp.cy = p.cy;
    warp.sx = p.sx; warp.sy = p.sy; warp.warp = p.warp;
    warp.audioBass = std::clamp(2.5 *
        (double(sound.avg[0][0]) + sound.avg[1][0]), 0.0, 1.0);
    warp.audioMid = std::clamp(2.5 *
        (double(sound.avg[0][1]) + sound.avg[1][1]), 0.0, 1.0);
    for (unsigned j = 0; j < rows; ++j) {
        const float rowAlpha = std::min(1.0f, p.mvY - float(j));
        for (unsigned i = 0; i < cols; ++i) {
            const float colAlpha = std::min(1.0f, p.mvX - float(i));
            const float alpha = p.mvA * rowAlpha * colAlpha;
            if (alpha <= 0.0f) continue;
            const WarpUvPoint pos{(double(i) + 0.5) / cols + p.mvDX,
                                  (double(j) + 0.5) / rows + p.mvDY};
            if (pos.u < 0.0 || pos.u > 1.0 || pos.v < 0.0 || pos.v > 1.0)
                continue;
            // The feedback sampler is a backward UV map. Its inverse delta
            // points along the apparent forward screen motion. The actual
            // GPU per-pixel mesh correction is NOT included in this first
            // classic motion-vector implementation (see documentation).
            const auto sampled = warpUvGlobal(pos, warp);
            const double dx = std::clamp((pos.u - sampled.u) * double(p.mvL), -0.5, 0.5);
            const double dy = std::clamp((pos.v - sampled.v) * double(p.mvL), -0.5, 0.5);
            stroke(out, pos, {pos.u + dx, pos.v + dy}, frame,
                   p.mvR, p.mvG, p.mvB, alpha);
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

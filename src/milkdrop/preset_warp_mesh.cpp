#include "milkdrop/preset_script.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace {
using Vars = PresetProgram::Variables;
constexpr double kPi = 3.14159265358979323846;
struct Point { double u, v; };
double value(const Vars& v, const char* name, double fallback) {
    if (const auto it = v.find(name); it != v.end() && std::isfinite(it->second))
        return it->second;
    return fallback;
}
double bounded(const Vars& v, const char* name, double lo, double hi, double fallback) {
    return std::clamp(value(v, name, fallback), lo, hi);
}
// Mirrors feedback.frag's uniform transform. The difference between pixel
// and frame-level transforms is interpolated by mesh_feedback.frag.
Point sampleUV(const Vars& v, double u, double w, const FrameInfo& frame,
               double bass, double mid) {
    const double cx = bounded(v, "cx", 0.0, 1.0, 0.5);
    const double cy = bounded(v, "cy", 0.0, 1.0, 0.5);
    const double px = (u - cx) / bounded(v, "sx", 0.1, 10.0, 1.0);
    const double py = (w - cy) / bounded(v, "sy", 0.1, 10.0, 1.0);
    const double zoom = std::max(0.1, bounded(v, "zoom", 0.1, 10.0, 1.0) + 0.012 * bass);
    const double angle = bounded(v, "rot", -kPi, kPi, 0.0) + 0.006 * mid;
    const double radius = std::hypot(px, py);
    const double theta = std::atan2(py, px);
    const double warp = bounded(v, "warp", 0.0, 10.0, 0.0);
    const double distortion = 1.0 + 0.003 * warp *
        std::sin(14.0 * radius - frame.timeSeconds * 0.7 + 5.0 * theta);
    const double x = px * distortion / zoom;
    const double y = py * distortion / zoom;
    return {std::cos(angle) * x - std::sin(angle) * y + cx +
                bounded(v, "dx", -0.5, 0.5, 0.0),
            std::sin(angle) * x + std::cos(angle) * y + cy +
                bounded(v, "dy", -0.5, 0.5, 0.0)};
}
} // namespace

std::vector<WarpMeshVertex> PresetScript::buildWarpMesh(
    const FrameInfo& frame, const SoundInfo& sound,
    unsigned cols, unsigned rows, WarpMeshDiagnostics* diagnostics, float maxOffset) const {
    if (diagnostics) *diagnostics = {};
    if (!loaded_ || perPixel_.empty()) return {};
    // Fixed maximum matches the renderer's bounded per-frame upload buffer.
    cols = std::clamp(cols, 2u, 128u);
    rows = std::clamp(rows, 2u, 96u);
    const double audioBass = std::clamp(5.0 * 0.5 *
        (double(sound.avg[0][0]) + sound.avg[1][0]), 0.0, 1.0);
    const double audioMid = std::clamp(5.0 * 0.5 *
        (double(sound.avg[0][1]) + sound.avg[1][1]), 0.0, 1.0);
    const std::size_t width = std::size_t(cols) + 1;
    const std::size_t height = std::size_t(rows) + 1;
    std::vector<WarpMeshVertex> nodes(width * height);
    std::vector<Point> sampled;
    if (diagnostics) sampled.resize(width * height);
    const double limit = std::clamp(double(maxOffset), 0.001, 4.0);
    if (diagnostics) diagnostics->evaluatedNodes = width * height;
    // Each point starts from per-frame variables. Pixel-local q variables do
    // NOT leak into the next point or back into the per-frame state.
    for (unsigned j = 0; j <= rows; ++j) {
        const double y = double(j) / double(rows);
        for (unsigned i = 0; i <= cols; ++i) {
            const double x = double(i) / double(cols);
            Vars local = variables_;
            local["x"] = x;
            local["y"] = y;
            local["rad"] = std::hypot(x - 0.5, y - 0.5);
            local["ang"] = std::atan2(y - 0.5, x - 0.5);
            // CPU-only rand() fallback needs distinct deterministic values
            // per grid point, not one copied seed for every vertex. The
            // seed also varies across frames; pixel-local writes do not
            // mutate persistent per-frame RNG state.
            const std::uint32_t seed =
                (i + 1u) * 0x9e3779b9u ^ (j + 1u) * 0x85ebca6bu ^
                static_cast<std::uint32_t>(frame.frameIndex) * 0xc2b2ae35u;
            local["__md_rng_state"] = double(seed == 0 ? 1u : seed);
            perPixel_.execute(local);
            const Point baseline = sampleUV(variables_, x, y, frame, audioBass, audioMid);
            const Point modified = sampleUV(local, x, y, frame, audioBass, audioMid);
            double du = modified.u - baseline.u;
            double dv = modified.v - baseline.v;
            if (!std::isfinite(du)) du = 0.0;
            if (!std::isfinite(dv)) dv = 0.0;
            du = std::clamp(du, -4.0, 4.0);
            dv = std::clamp(dv, -4.0, 4.0);
            // Optional safety bound is on the length of the UV displacement.
            // The default (4.0) preserves the existing per-component clamp.
            if (limit < 4.0) {
                const double length = std::hypot(du, dv);
                if (length > limit) { du *= limit / length; dv *= limit / length; }
            }
            const std::size_t idx = std::size_t(j) * width + i;
            nodes[idx] = WarpMeshVertex{
                float(2.0 * x - 1.0), float(2.0 * y - 1.0), float(du), float(dv)};
            if (diagnostics) {
                const Point uv{baseline.u + du, baseline.v + dv};
                sampled[idx] = uv;
                diagnostics->maximumOffset = std::max(diagnostics->maximumOffset, std::hypot(du, dv));
                if (uv.u < 0.0 || uv.u > 1.0 || uv.v < 0.0 || uv.v > 1.0)
                    ++diagnostics->outsideUvNodes;
            }
        }
    }
    // Triangle list avoids an index buffer in the initial Vulkan stage.
    std::vector<WarpMeshVertex> triangles;
    triangles.reserve(std::size_t(cols) * rows * 6);
    for (unsigned j = 0; j < rows; ++j) {
        for (unsigned i = 0; i < cols; ++i) {
            const auto& bl = nodes[std::size_t(j)*width+i];
            const auto& br = nodes[std::size_t(j)*width+i+1];
            const auto& tl = nodes[std::size_t(j+1)*width+i];
            const auto& tr = nodes[std::size_t(j+1)*width+i+1];
            if (diagnostics) {
                const Point a = sampled[std::size_t(j)*width+i];
                const Point b = sampled[std::size_t(j)*width+i+1];
                const Point c = sampled[std::size_t(j+1)*width+i];
                const Point d = sampled[std::size_t(j+1)*width+i+1];
                const auto check = [&](Point v0, Point v1, Point v2) {
                    const double determinant = (v1.u-v0.u)*(v2.v-v0.v) -
                                               (v1.v-v0.v)*(v2.u-v0.u);
                    if (determinant < -1e-9) ++diagnostics->reversedTriangles;
                    else if (determinant <= 1e-9) ++diagnostics->degenerateTriangles;
                };
                check(a,b,c);
                check(c,b,d);
            }
            triangles.insert(triangles.end(), {bl, br, tl, tl, br, tr});
        }
    }
    return triangles;
}

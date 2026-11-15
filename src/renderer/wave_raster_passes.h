#pragma once

#include <array>
#include <cstddef>

// Classic MilkDrop bWaveThick/bDrawThick: re-rasterize the same line/points
// four times with integer pixel offsets, rather than relying on optional
// Vulkan wideLines support. Draw order and alpha/additive blending are kept.
namespace wave_raster {
struct PixelOffset { float x, y; };
inline constexpr std::array<PixelOffset, 4> kThickOffsets{{
    {0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}
}};
constexpr std::size_t passCount(bool thick) { return thick ? kThickOffsets.size() : 1; }
constexpr PixelOffset passOffset(std::size_t i) { return kThickOffsets[i]; }
}  // namespace wave_raster

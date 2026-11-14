#pragma once

#include <array>
#include <cstdint>
#include <cmath>

// Five GPU timestamp boundaries, all on the same graphics queue.
// Read only after the associated per-frame fence signals.
inline constexpr std::uint32_t kGpuTimingQueryCount = 5;
inline constexpr std::uint32_t kGpuQueryWarpStart = 0;
inline constexpr std::uint32_t kGpuQueryWarpEnd = 1;
inline constexpr std::uint32_t kGpuQueryGeometryEnd = 2;
inline constexpr std::uint32_t kGpuQueryCompositeStart = 3;
inline constexpr std::uint32_t kGpuQueryCompositeEnd = 4;

struct GpuTimingIntervals {
    bool valid = false;
    double warpMs = 0.0;
    double geometryMs = 0.0;
    double barrierMs = 0.0;
    double compositeMs = 0.0;
    double totalMs = 0.0;
};

// GPU timestamps wrap at timestampValidBits, not necessarily 64 bits.
inline std::uint64_t gpuElapsedTicks(std::uint64_t start, std::uint64_t end,
                                     std::uint32_t validBits) {
    if (validBits == 0 || validBits > 64) return 0;
    const std::uint64_t diff = end - start;
    return validBits == 64 ? diff : (diff & ((std::uint64_t{1} << validBits) - 1));
}

inline GpuTimingIntervals gpuTimingIntervals(
    const std::array<std::uint64_t, kGpuTimingQueryCount>& ticks,
    std::uint32_t validBits, double timestampPeriodNs) {
    GpuTimingIntervals timing{};
    if (validBits == 0 || validBits > 64 ||
        !(timestampPeriodNs > 0.0) || !std::isfinite(timestampPeriodNs)) return timing;
    const double nsToMs = timestampPeriodNs / 1'000'000.0;
    const auto elapsed = [&](std::uint32_t begin, std::uint32_t end) {
        return static_cast<double>(gpuElapsedTicks(ticks[begin], ticks[end], validBits)) * nsToMs;
    };
    timing.warpMs = elapsed(kGpuQueryWarpStart, kGpuQueryWarpEnd);
    timing.geometryMs = elapsed(kGpuQueryWarpEnd, kGpuQueryGeometryEnd);
    timing.barrierMs = elapsed(kGpuQueryGeometryEnd, kGpuQueryCompositeStart);
    timing.compositeMs = elapsed(kGpuQueryCompositeStart, kGpuQueryCompositeEnd);
    timing.totalMs = elapsed(kGpuQueryWarpStart, kGpuQueryCompositeEnd);
    timing.valid = std::isfinite(timing.totalMs);
    return timing;
}

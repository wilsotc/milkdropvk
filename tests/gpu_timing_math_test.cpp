#include "renderer/vulkan/gpu_timing_math.h"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    // Example query boundaries in GPU ticks, period=2ns per tick.
    const std::array<std::uint64_t, kGpuTimingQueryCount> ticks{1000, 3000, 3500, 4000, 8000};
    const auto intervals = gpuTimingIntervals(ticks, 64, 2.0);
    assert(intervals.valid);
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    assert(near(intervals.warpMs, 0.004));
    assert(near(intervals.geometryMs, 0.001));
    assert(near(intervals.barrierMs, 0.001));
    assert(near(intervals.compositeMs, 0.008));
    assert(near(intervals.totalMs, 0.014));

    // Timestamp wrap on a queue with just 8 valid bits.
    assert(gpuElapsedTicks(250, 5, 8) == 11);
    assert(gpuElapsedTicks(100, 200, 64) == 100);
    assert(!gpuTimingIntervals(ticks, 0, 2.0).valid);
    assert(!gpuTimingIntervals(ticks, 64, 0.0).valid);
    std::cout << "gpu timing math passed\n";
}

#pragma once

#include <array>
#include <cstdint>

// Backend-independent draw segmentation. A split line strip must be issued
// as two VkDraw calls; a single draw would introduce an erroneous bridge.
struct WaveDrawRange {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};
struct WaveDrawPlan {
    std::array<WaveDrawRange, 2> ranges{};
    std::uint32_t rangeCount = 0;
};
inline WaveDrawPlan planWaveDraws(std::uint32_t count, std::uint32_t split) {
    WaveDrawPlan plan{};
    if (count < 2) return plan;
    if (split >= 2 && split <= count - 2) {
        plan.ranges[0] = {0, split};
        plan.ranges[1] = {split, count - split};
        plan.rangeCount = 2;
    } else {
        plan.ranges[0] = {0, count};
        plan.rangeCount = 1;
    }
    return plan;
}

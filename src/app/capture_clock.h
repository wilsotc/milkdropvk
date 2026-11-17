#pragma once
// Opt-in deterministic MilkDropVK capture clock. Ordinary/live rendering is
// unchanged; a fixed-step capture uses the submitted frame index rather than
// wall-clock time and deliberately supplies a silent audio sample.
#include <cstdint>

namespace milkdrop_capture {
struct FrameTime {
    double seconds = 0.0;
    double delta = 0.0;
    float fps = 0.0f;
};

inline FrameTime frameTime(bool fixed, std::uint64_t frameIndex,
                           unsigned requestedFps, double realTime,
                           double realDelta) {
    if (!fixed)
        return {realTime, realDelta,
                realDelta > 0.0 ? static_cast<float>(1.0 / realDelta) : 0.0f};
    // Uncapped capture still needs a reproducible virtual frame rate.
    const unsigned rate = requestedFps ? requestedFps : 60u;
    const double step = 1.0 / static_cast<double>(rate);
    return {static_cast<double>(frameIndex) * step, step,
            static_cast<float>(rate)};
}
} // namespace milkdrop_capture

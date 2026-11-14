#pragma once

#include <chrono>
#include <cstdint>

// Uses a monotonic clock and PipeWire's published stereo-frame counter.
// Capture remains continuous; only the expensive analysis is rate-limited.
// This class is independent of PipeWire and can be tested with a fake clock.
enum class AudioAnalysisAction {
    None,
    Analyze,
    Silence
};

class AudioAnalysisScheduler {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    // Maximum ~60 FFT updates/s, independent of render FPS.
    static constexpr auto kAnalysisPeriod = std::chrono::microseconds(16667);
    static constexpr auto kSilenceTimeout = std::chrono::milliseconds(250);

    AudioAnalysisAction poll(TimePoint now, std::uint64_t totalFrames) noexcept {
        if (totalFrames != observedFrames_) {
            observedFrames_ = totalFrames;
            lastCaptureTime_ = now;
            silenceReported_ = false;
            if (!hasAnalyzed_ || now - lastAnalysisTime_ >= kAnalysisPeriod) {
                lastAnalysisTime_ = now;
                hasAnalyzed_ = true;
                return AudioAnalysisAction::Analyze;
            }
            return AudioAnalysisAction::None;
        }
        if (hasAnalyzed_ && !silenceReported_ &&
            now - lastCaptureTime_ >= kSilenceTimeout) {
            silenceReported_ = true;
            return AudioAnalysisAction::Silence;
        }
        return AudioAnalysisAction::None;
    }

    void reset() noexcept { *this = {}; }

private:
    std::uint64_t observedFrames_ = 0;
    TimePoint lastCaptureTime_{};
    TimePoint lastAnalysisTime_{};
    bool hasAnalyzed_ = false;
    bool silenceReported_ = false;
};

#pragma once

#include "milkdrop/audio_analysis.h"
#include "milkdrop/audio_analysis_scheduler.h"
#include "platform/audio_sample_ring.h"
#include "renderer/render_types.h"

#include <memory>

// Captures the default PipeWire sink monitor (desktop playback), not the mic.
// Audio RT callback writes only into AudioSampleRing; FFT runs in update().
class PipeWireAudioCapture {
public:
    PipeWireAudioCapture();
    ~PipeWireAudioCapture();
    PipeWireAudioCapture(const PipeWireAudioCapture&) = delete;
    PipeWireAudioCapture& operator=(const PipeWireAudioCapture&) = delete;

    bool initialize();
    void shutdown();
    void update();
    const SoundInfo& soundInfo() const noexcept { return soundInfo_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    AudioSampleRing ring_;
    AudioAnalyzer analyzer_;
    AudioAnalysisScheduler analysisSchedule_;
    SoundInfo soundInfo_{};
    int lastReportedState_ = -1;
    bool reportedFirstSamples_ = false;
};

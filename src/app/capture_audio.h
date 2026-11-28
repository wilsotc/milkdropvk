#pragma once

#include "milkdrop/audio_analysis.h"

#include <SDL_audio.h>
#include <cstdint>
#include <memory>

namespace milkdrop_capture {

// Supplies the normal analyzer with file PCM on a virtual 60 Hz analysis clock.
class CaptureAudio {
public:
    bool load(const char* path);
    const SoundInfo& update(std::uint64_t frame, unsigned fps);

private:
    std::unique_ptr<Uint8, decltype(&SDL_FreeWAV)> pcm_{nullptr, SDL_FreeWAV};
    std::uint32_t sampleRate_ = 0;
    std::uint32_t sampleCount_ = 0;
    std::uint64_t analysisTick_ = 0;
    AudioSampleRing ring_;
    AudioAnalyzer analyzer_;
    SoundInfo sound_{};
};

} // namespace milkdrop_capture

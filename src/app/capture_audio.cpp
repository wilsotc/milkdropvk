#include "app/capture_audio.h"

#include <SDL_endian.h>
#include <SDL_error.h>

#include <cstring>
#include <iostream>

namespace milkdrop_capture {
namespace {
constexpr unsigned kAnalysisHz = 60;
constexpr unsigned kStereoFrameBytes = 2 * sizeof(Sint16);

float readSample(const Uint8* bytes) {
    Uint16 sample;
    std::memcpy(&sample, bytes, sizeof(sample));
    return static_cast<Sint16>(SDL_SwapLE16(sample)) / 32768.0f;
}
}

bool CaptureAudio::load(const char* path) {
    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 size = 0;
    if (!SDL_LoadWAV(path, &spec, &data, &size)) {
        std::cerr << "[capture] cannot load audio " << path << ": " << SDL_GetError() << '\n';
        return false;
    }
    pcm_.reset(data);
    if (spec.format != AUDIO_S16LSB || spec.channels != 2 || spec.freq < 8000 ||
        spec.freq > 192000 || size == 0 || size % kStereoFrameBytes != 0) {
        std::cerr << "[capture] expected a nonempty stereo PCM16 WAV at 8–192 kHz\n";
        return false;
    }
    sampleRate_ = spec.freq;
    sampleCount_ = size / kStereoFrameBytes;
    std::cerr << "[capture] WAV audio: " << sampleRate_ << " Hz, " << sampleCount_ << " stereo frames\n";
    return true;
}

const SoundInfo& CaptureAudio::update(std::uint64_t frame, unsigned fps) {
    // At simulation time frame/fps, consume only PCM at completed analyzer ticks.
    const auto targetTick = frame * kAnalysisHz / fps;
    while (analysisTick_ < targetTick) {
        const auto targetSample = ++analysisTick_ * sampleRate_ / kAnalysisHz;
        for (auto index = ring_.totalFrames(); index < targetSample; ++index) {
            if (index < sampleCount_) {
                const auto* stereo = pcm_.get() + index * kStereoFrameBytes;
                ring_.push(readSample(stereo), readSample(stereo + sizeof(Sint16)));
            } else {
                ring_.push(0.0f, 0.0f);
            }
        }
        analyzer_.update(ring_, sampleRate_, sound_);
    }
    return sound_;
}

} // namespace milkdrop_capture

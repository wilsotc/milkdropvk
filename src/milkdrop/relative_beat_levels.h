#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// Audio levels for classic MilkDrop EEL are ratios relative to recent sound,
// not absolute FFT magnitudes. Keep the detector separate from the display
// spectrum and from the original SoundInfo absolute band arrays.
//
// This is a bounded, time-based relative-level estimator, not a claim of
// bit-identical Winamp BeatDetect behavior (band boundaries and input gain
// still differ). It makes stable audio approach ~1.0 and exposes a lagged
// _att level, with no startup spike or NaNs after silence.
namespace milkdrop_beat {
struct Levels {
    float immediate = 0.0f;
    float attenuated = 0.0f;
};

class RelativeBeatLevels {
public:
    void reset() noexcept { states_ = {}; }

    Levels update(int channel, int band, float energy, float dt) noexcept {
        if (channel < 0 || channel >= 2 || band < 0 || band >= 3)
            return {};
        if (!std::isfinite(energy) || energy < 0.0f) energy = 0.0f;
        if (!std::isfinite(dt) || dt < 0.0f) dt = 0.0f;
        dt = std::min(dt, 0.25f);
        State& s = states_[channel * 3 + band];
        constexpr float kSilence = 1e-7f;
        constexpr float kCeiling = 30.0f;
        if (!s.initialized) {
            if (energy <= kSilence) return {};
            s.initialized = true;
            s.longTerm = energy;
            s.att = energy;
            return {1.0f, 1.0f};
        }
        // Slow normalization (~4 s). _att is an asymmetric envelope: onset
        // rises rapidly, release more gradually; both are dt-invariant.
        const float slow = -std::expm1(-dt / 4.0f);
        const float tau = energy > s.att ? 0.08f : 0.28f;
        const float fast = -std::expm1(-dt / tau);
        s.longTerm += slow * (energy - s.longTerm);
        s.att += fast * (energy - s.att);
        const float normalizer = std::max(s.longTerm, kSilence);
        return {
            std::clamp(energy / normalizer, 0.0f, kCeiling),
            std::clamp(s.att / normalizer, 0.0f, kCeiling)
        };
    }

private:
    struct State {
        float longTerm = 0.0f;
        float att = 0.0f;
        bool initialized = false;
    };
    std::array<State, 6> states_{};
};
} // namespace milkdrop_beat

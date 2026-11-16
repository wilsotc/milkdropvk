#include "milkdrop/audio_analysis.h"
#include "milkdrop/relative_beat_levels.h"

#include <cassert>
#ifdef NDEBUG
#error "relative_beat_levels tests require assertions in Release builds"
#endif
#include <cmath>
#include <iostream>
#include <numbers>

namespace {
bool close(float a, float b, float eps = 0.04f) {
    return std::fabs(a-b) <= eps;
}
} // namespace

int main() {
    using milkdrop_beat::RelativeBeatLevels;
    RelativeBeatLevels tracker;
    auto silence = tracker.update(0, 0, 0.0f, 1.0f / 60.0f);
    assert(silence.immediate == 0.0f && silence.attenuated == 0.0f);
    for (int ch = 0; ch < 2; ++ch)
        for (int band = 0; band < 3; ++band) {
            auto base = tracker.update(ch, band, 0.2f, 1.0f / 60.0f);
            assert(close(base.immediate, 1.0f, 1e-5f));
            assert(close(base.attenuated, 1.0f, 1e-5f));
        }
    auto attack = tracker.update(0, 0, 0.8f, 1.0f / 60.0f);
    assert(attack.immediate > 3.5f);
    assert(attack.attenuated < attack.immediate);
    for (int i = 0; i < 1200; ++i)
        attack = tracker.update(0, 0, 0.8f, 1.0f / 60.0f);
    assert(close(attack.immediate, 1.0f, 0.02f));
    assert(close(attack.attenuated, 1.0f, 0.02f));
    silence = tracker.update(0, 0, 0.0f, 1.0f / 60.0f);
    assert(silence.immediate == 0.0f && silence.attenuated > 0.0f);
    auto nan = tracker.update(0, 0, std::nanf(""), 1.0f / 60.0f);
    assert(std::isfinite(nan.immediate) && std::isfinite(nan.attenuated));
    // Band and channel state must not cross-contaminate.
    assert(close(tracker.update(1, 2, 0.2f, 0.0f).immediate, 1.0f));

    // Time-based coefficients should be approximately frame-rate independent.
    RelativeBeatLevels sixty, oneTwenty;
    (void)sixty.update(0, 0, 0.2f, 1.0f / 60.0f);
    (void)oneTwenty.update(0, 0, 0.2f, 1.0f / 120.0f);
    milkdrop_beat::Levels a, b;
    for (int i=0; i<60; ++i) a=sixty.update(0,0,0.8f,1.0f/60.0f);
    for (int i=0; i<120; ++i) b=oneTwenty.update(0,0,0.8f,1.0f/120.0f);
    assert(close(a.immediate,b.immediate,0.01f));
    assert(close(a.attenuated,b.attenuated,0.01f));

    // Verify AudioAnalyzer exposes live relative values on top of the
    // unchanged absolute arrays (the latter still drive debug audio bars).
    AudioSampleRing ring;
    AudioAnalyzer analyzer;
    SoundInfo sound{};
    constexpr int N=AudioAnalyzer::kFftSize;
    for (int i=0; i<N; ++i) {
        const float tone = std::sin(2.0f*std::numbers::pi_v<float>*7*i/N);
        ring.push(0.2f*tone, 0.2f*tone);
    }
    assert(analyzer.update(ring,48000,sound));
    assert(sound.hasRelativeBeat);
    assert(sound.imm[0][0]>0.0f);
    assert(close(sound.beatImmediate[0][0],1.0f));
    for (int i=0; i<N; ++i) {
        const float tone = std::sin(2.0f*std::numbers::pi_v<float>*7*i/N);
        ring.push(0.8f*tone, 0.8f*tone);
    }
    assert(analyzer.update(ring,48000,sound));
    assert(sound.beatImmediate[0][0]>1.2f);
    assert(sound.beatAttenuated[0][0]<sound.beatImmediate[0][0]);
    analyzer.reset();
    assert(!analyzer.update(AudioSampleRing{},48000,sound));
    assert(!sound.hasRelativeBeat);
    std::cout << "relative_beat_levels_test passed\n";
}

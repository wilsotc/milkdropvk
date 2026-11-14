#include "milkdrop/audio_analysis.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr float kPi = std::numbers::pi_v<float>;

float smooth(float previous, float current, float coefficient) {
    return previous + coefficient * (current - previous);
}
} // namespace

void AudioAnalyzer::fft(std::array<std::complex<float>, kFftSize>& data) const {
    // Iterative radix-2 Cooley-Tukey transform; kFftSize is a power of 2.
    for (unsigned i = 1, j = 0; i < kFftSize; ++i) {
        unsigned bit = kFftSize >> 1;
        for (; (j & bit) != 0; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) std::swap(data[i], data[j]);
    }
    for (unsigned len = 2; len <= kFftSize; len <<= 1) {
        const float angle = -2.0f * kPi / static_cast<float>(len);
        const std::complex<float> delta(std::cos(angle), std::sin(angle));
        for (unsigned i = 0; i < kFftSize; i += len) {
            std::complex<float> factor(1.0f, 0.0f);
            for (unsigned j = 0; j < len / 2; ++j) {
                const auto a = data[i + j];
                const auto b = data[i + j + len / 2] * factor;
                data[i + j] = a + b;
                data[i + j + len / 2] = a - b;
                factor *= delta;
            }
        }
    }
}

bool AudioAnalyzer::update(const AudioSampleRing& ring,
                           std::uint32_t sampleRate, SoundInfo& sound) {
    const auto count = ring.readLatest(samples_);
    if (count == 0) {
        sound = {};
        return false;
    }

    SoundInfo current{};
    static_assert(kFftSize >= kWaveformSamples);
    static_assert(kFftSize / 2 == kSpectrumBins);
    const float sr = static_cast<float>(std::max(sampleRate, 1u));

    for (int channel = 0; channel < 2; ++channel) {
        for (int i = 0; i < kWaveformSamples; ++i) {
            const auto& sample = samples_[kFftSize - kWaveformSamples + i];
            current.waveform[channel][i] =
                channel == 0 ? sample.left : sample.right;
        }

        // Hann window reduces spectral leakage. For a full-scale sine,
        // the amplitude normalization below is approximately unity.
        constexpr float amplitudeNormalization = 4.0f / (kFftSize - 1);
        for (int i = 0; i < kFftSize; ++i) {
            const float w = 0.5f - 0.5f *
                std::cos(2.0f * kPi * i / (kFftSize - 1));
            const float pcm = channel == 0 ? samples_[i].left : samples_[i].right;
            fftBuffer_[i] = {pcm * w, 0.0f};
        }
        fft(fftBuffer_);

        float bandSums[3]{};
        unsigned bandCounts[3]{};
        for (int bin = 0; bin < kSpectrumBins; ++bin) {
            const float amplitude = std::abs(fftBuffer_[bin]) * amplitudeNormalization;
            // Display-friendly non-linear compression; not a dB or PSD scale.
            const float magnitude = std::clamp(std::sqrt(std::max(amplitude, 0.0f)),
                                               0.0f, 1.0f);
            current.spectrum[channel][bin] = magnitude;
            const float frequency = bin * sr / kFftSize;
            if (frequency < 20.0f || frequency > 12000.0f) continue;
            const int band = frequency < 250.0f ? 0 : (frequency < 2000.0f ? 1 : 2);
            bandSums[band] += magnitude;
            ++bandCounts[band];
        }

        for (int band = 0; band < 3; ++band) {
            const float energy = bandCounts[band] != 0
                ? bandSums[band] / bandCounts[band] : 0.0f;
            current.imm[channel][band] = energy;
            smoothed_.avg[channel][band] = smooth(smoothed_.avg[channel][band], energy, 0.25f);
            smoothed_.med_avg[channel][band] = smooth(smoothed_.med_avg[channel][band], energy, 0.10f);
            smoothed_.long_avg[channel][band] = smooth(smoothed_.long_avg[channel][band], energy, 0.035f);
            smoothed_.infinite_avg[channel][band] = smooth(smoothed_.infinite_avg[channel][band], energy, 0.005f);
        }
    }

    for (int ch = 0; ch < 2; ++ch) {
        for (int band = 0; band < 3; ++band) {
            current.avg[ch][band] = smoothed_.avg[ch][band];
            current.med_avg[ch][band] = smoothed_.med_avg[ch][band];
            current.long_avg[ch][band] = smoothed_.long_avg[ch][band];
            current.infinite_avg[ch][band] = smoothed_.infinite_avg[ch][band];
        }
    }
    sound = current;
    return true;
}

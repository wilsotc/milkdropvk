#include "milkdrop/audio_analysis.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#ifdef MILKDROPVK_HAVE_FFTW
#include <fftw3.h>
#endif

namespace {
constexpr float kPi = std::numbers::pi_v<float>;

float smooth(float previous, float current, float coefficient) {
    return previous + coefficient * (current - previous);
}
} // namespace

#ifdef MILKDROPVK_HAVE_FFTW
// FFTW creates its plan once at initialization. Reusing the aligned buffers
// avoids allocation and planning on every channel or frame. If allocation or
// planning fails, the precomputed radix-2 fallback remains available.
struct AudioAnalyzer::FftwPlan {
    float* input = nullptr;
    fftwf_complex* output = nullptr;
    fftwf_plan plan = nullptr;

    FftwPlan() {
        input = static_cast<float*>(fftwf_malloc(sizeof(float) * kFftSize));
        output = static_cast<fftwf_complex*>(
            fftwf_malloc(sizeof(fftwf_complex) * (kFftSize / 2 + 1)));
        if (input != nullptr && output != nullptr) {
            plan = fftwf_plan_dft_r2c_1d(kFftSize, input, output, FFTW_ESTIMATE);
        }
    }

    ~FftwPlan() {
        if (plan != nullptr) fftwf_destroy_plan(plan);
        if (output != nullptr) fftwf_free(output);
        if (input != nullptr) fftwf_free(input);
    }

    FftwPlan(const FftwPlan&) = delete;
    FftwPlan& operator=(const FftwPlan&) = delete;
};
#endif

AudioAnalyzer::AudioAnalyzer() {
    static_assert((kFftSize & (kFftSize - 1)) == 0);
    for (unsigned i = 0; i < kFftSize; ++i) {
        window_[i] = 0.5f - 0.5f * std::cos(
            2.0f * kPi * static_cast<float>(i) / (kFftSize - 1));
        unsigned remaining = i;
        unsigned reversed = 0;
        for (unsigned bit = 1; bit < kFftSize; bit <<= 1) {
            reversed = (reversed << 1) | (remaining & 1u);
            remaining >>= 1;
        }
        bitReverse_[i] = reversed;
    }
    for (unsigned i = 0; i < kFftSize / 2; ++i) {
        const float angle = -2.0f * kPi * static_cast<float>(i) / kFftSize;
        twiddles_[i] = {std::cos(angle), std::sin(angle)};
    }
    for (unsigned i = 0; i < kWaveformSamples; ++i) {
        // Original FFT::InitEnvelopeTable(power=1): periodic, not symmetric.
        classicWindow_[i] = 0.5f - 0.5f * std::cos(
            2.0f * kPi * static_cast<float>(i) / kWaveformSamples);
    }
    for (unsigned i = 0; i < kSpectrumBins; ++i) {
        classicEqualizer_[i] = -0.02f * std::log(
            static_cast<float>(kSpectrumBins - i) / kSpectrumBins);
    }
#ifdef MILKDROPVK_HAVE_FFTW
    fftw_ = std::make_unique<FftwPlan>();
#endif
}

AudioAnalyzer::~AudioAnalyzer() = default;

void AudioAnalyzer::reset() noexcept {
    smoothed_ = {};
    beatLevels_.reset();
    lastInputFrame_ = 0;
}

void AudioAnalyzer::fallbackFft() {
    for (unsigned i = 0; i < kFftSize; ++i) {
        const unsigned j = bitReverse_[i];
        if (i < j) std::swap(fftBuffer_[i], fftBuffer_[j]);
    }

    // No trigonometry in the per-frame FFT; all twiddles are precomputed.
    for (unsigned length = 2; length <= kFftSize; length <<= 1) {
        const unsigned half = length / 2;
        const unsigned step = kFftSize / length;
        for (unsigned base = 0; base < kFftSize; base += length) {
            for (unsigned j = 0; j < half; ++j) {
                const auto a = fftBuffer_[base + j];
                const auto b = fftBuffer_[base + j + half] * twiddles_[j * step];
                fftBuffer_[base + j] = a + b;
                fftBuffer_[base + j + half] = a - b;
            }
        }
    }
    for (unsigned i = 0; i <= kFftSize / 2; ++i) {
        frequencyBins_[i] = fftBuffer_[i];
    }
}

void AudioAnalyzer::transform() {
#ifdef MILKDROPVK_HAVE_FFTW
    if (fftw_ != nullptr && fftw_->plan != nullptr) {
        for (unsigned i = 0; i < kFftSize; ++i) {
            fftw_->input[i] = fftBuffer_[i].real();
        }
        fftwf_execute(fftw_->plan);
        for (unsigned i = 0; i <= kFftSize / 2; ++i) {
            frequencyBins_[i] = {fftw_->output[i][0], fftw_->output[i][1]};
        }
        return;
    }
#endif
    fallbackFft();
}

bool AudioAnalyzer::update(const AudioSampleRing& ring,
                           std::uint32_t sampleRate, SoundInfo& sound) {
    const auto count = ring.readLatest(samples_);
    if (count == 0) {
        sound = {};
        reset();
        return false;
    }

    SoundInfo current{};
    // Derive elapsed time from actually published PCM frames rather than
    // rendering FPS. Re-reading unchanged samples should not move the IIR.
    const auto frameCount = ring.totalFrames();
    const std::uint64_t newlyPublished = frameCount >= lastInputFrame_
        ? frameCount - lastInputFrame_ : 0;
    const float beatDt = lastInputFrame_ == 0
        ? 1.0f / 60.0f
        : static_cast<float>(newlyPublished) /
          static_cast<float>(std::max(sampleRate, 1u));
    lastInputFrame_ = frameCount;
    current.hasRelativeBeat = true;
    static_assert(kFftSize >= kWaveformSamples);
    static_assert(kFftSize / 2 == kSpectrumBins);
    const float sr = static_cast<float>(std::max(sampleRate, 1u));
    constexpr float amplitudeNormalization = 4.0f / (kFftSize - 1);
    current.hasClassicSpectrum = true;

    for (int channel = 0; channel < 2; ++channel) {
        for (int i = 0; i < kWaveformSamples; ++i) {
            const auto& sample = samples_[kFftSize - kWaveformSamples + i];
            current.waveform[channel][i] =
                channel == 0 ? sample.left : sample.right;
        }

        for (int i = 0; i < kFftSize; ++i) {
            const float pcm = channel == 0 ? samples_[i].left : samples_[i].right;
            fftBuffer_[i] = {pcm * window_[i], 0.0f};
        }
        transform();

        float bandSums[3]{};
        unsigned bandCounts[3]{};
        for (int bin = 0; bin < kSpectrumBins; ++bin) {
            const float amplitude = std::abs(frequencyBins_[bin]) * amplitudeNormalization;
            // Preserve the previous display-oriented magnitude scale.
            const float magnitude = std::clamp(
                std::sqrt(std::max(amplitude, 0.0f)), 0.0f, 1.0f);
            current.spectrum[channel][bin] = magnitude;
            const float frequency = bin * sr / kFftSize;
            if (frequency < 20.0f || frequency > 12000.0f) continue;
            const int band = frequency < 250.0f ? 0 : (frequency < 2000.0f ? 1 : 2);
            bandSums[band] += magnitude;
            ++bandCounts[band];
        }

        // A second 1024-point FFT produces the legacy spectrum independently
        // of the normalized, sqrt-compressed display spectrum. MilkDrop's
        // original Winamp input used signed 8-bit amplitude (~+-128), and its
        // FFT accepted a contiguous 576-sample window from each channel.
        // It first averaged each sample with the preceding one (sample 0
        // with itself), then multiplied by the 576-point periodic Hann window.
        // The unnormalized magnitudes are multiplied by FFT's log equalizer.
        // Input comes from the NEWEST 576 samples of our ring snapshot.
        constexpr int offset = kFftSize - kWaveformSamples;
        for (int i = 0; i < kFftSize; ++i) {
            float value = 0.0f;
            if (i < kWaveformSamples) {
                const auto& now = samples_[offset + i];
                const auto& before = samples_[offset + std::max(i - 1, 0)];
                const float a = channel == 0 ? now.left : now.right;
                const float b = channel == 0 ? before.left : before.right;
                const float damped = (std::isfinite(a) && std::isfinite(b))
                    ? (0.5f * (a + b) * 128.0f) : 0.0f;
                value = damped * classicWindow_[i];
            }
            fftBuffer_[i] = {value, 0.0f};
        }
        transform();
        for (int bin = 0; bin < kSpectrumBins; ++bin) {
            current.classicSpectrum[channel][bin] =
                std::abs(frequencyBins_[bin]) * classicEqualizer_[bin];
        }

        for (int band = 0; band < 3; ++band) {
            const float energy = bandCounts[band] != 0
                ? bandSums[band] / bandCounts[band] : 0.0f;
            current.imm[channel][band] = energy;
            const auto relative = beatLevels_.update(channel, band, energy, beatDt);
            current.beatImmediate[channel][band] = relative.immediate;
            current.beatAttenuated[channel][band] = relative.attenuated;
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

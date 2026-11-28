#include "milkdrop/audio_analysis.h"
#include "milkdrop/custom_wave_geometry.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iostream>
#include <numbers>

namespace {
constexpr double pi = std::numbers::pi_v<double>;
constexpr int N = AudioAnalyzer::kFftSize;
constexpr int W = kWaveformSamples;

bool require(bool ok, const char* message) {
    if (!ok) std::cerr << "classic FFT failed: " << message << '\n';
    return ok;
}

// Independent slow DFT reference for one bin of the original 576-value
// window. Crucially this does not share analyzer FFT code or its window table.
double referenceBin(const AudioSampleRing& ring, int bin, int channel) {
    std::array<StereoSample, N> newest{};
    ring.readLatest(newest);
    std::complex<double> result{};
    for (int i = 0; i < W; ++i) {
        const auto& now = newest[N - W + i];
        const auto& prev = newest[N - W + std::max(0, i-1)];
        const double a = channel ? now.right : now.left;
        const double b = channel ? prev.right : prev.left;
        const double envelope = .5 - .5 * std::cos(2*pi*i/W);
        const double sample = .5*(a+b)*128*envelope;
        const double angle = -2*pi*bin*i/N;
        // Keep the sign of each PCM sample until the bin has been summed.
        result += sample * std::complex<double>{std::cos(angle), std::sin(angle)};
    }
    const double equalizer = -.02*std::log(double(kSpectrumBins-bin)/kSpectrumBins);
    return std::abs(result)*equalizer;
}

bool near(double actual, double expected, double tolerance = 0.003) {
    return std::abs(actual-expected) <= tolerance*std::max(1.0, std::abs(expected));
}
} // namespace

int main() {
    AudioSampleRing ring;
    AudioAnalyzer analyzer;
    SoundInfo sound{};
    if (!require(!analyzer.update(ring, 48000, sound), "empty ring")) return 1;
    if (!require(!sound.hasClassicSpectrum, "no spectrum before audio")) return 1;

    for (int i = 0; i < N; ++i) {
        ring.push(0.60f*std::sin(2*pi*12*i/N),
                  0.25f*std::cos(2*pi*32*i/N));
    }
    if (!require(analyzer.update(ring, 48000, sound), "audio update")) return 1;
    if (!require(sound.hasClassicSpectrum, "classic spectrum produced")) return 1;
    for (int ch = 0; ch < 2; ++ch) {
        for (int bin : {0, 1, 12, 32, 128, 511}) {
            const double expected = referenceBin(ring, bin, ch);
            if (!require(near(sound.classicSpectrum[ch][bin], expected),
                         "FFT/DFT magnitude equalization mismatch")) return 1;
            if (!require(std::isfinite(sound.classicSpectrum[ch][bin]),
                         "finite classic magnitude")) return 1;
        }
    }
    if (!require(sound.classicSpectrum[0][0] == 0.0f,
                 "DC bin is zero after classic equalizer")) return 1;
    if (!require(sound.classicSpectrum[0][12] > 1.0f &&
                 sound.classicSpectrum[1][32] > 1.0f,
                 "classic values are uncompressed, not display magnitudes")) return 1;
    if (!require(sound.spectrum[0][12] <= 1.0f && sound.spectrum[1][32] <= 1.0f,
                 "display spectrum stays normalized")) return 1;
    if (!require(near(custom_wave::audioAt(sound, true, 0, 12),
                      sound.classicSpectrum[0][12]),
                 "custom waves read classic spectrum")) return 1;
    if (!require(near(custom_wave::audioAt(sound, true, 1, 32),
                      sound.classicSpectrum[1][32]),
                 "custom waves use independent right channel")) return 1;

    for (int i = 0; i < N; ++i) ring.push(0.0f, 0.0f);
    if (!require(analyzer.update(ring, 48000, sound), "silent update")) return 1;
    for (int bin : {0, 12, 32, 128, 511}) {
        if (!require(sound.classicSpectrum[0][bin] == 0.0f &&
                     sound.classicSpectrum[1][bin] == 0.0f,
                     "silence gives zero spectral magnitude")) return 1;
    }
    std::cout << "classic spectrum analysis passed\n";
}

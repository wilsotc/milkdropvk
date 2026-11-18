#include "milkdrop/runtime.h"
#include "milkdrop/waveform_geometry.h"
#include "milkdrop/native_wave_style.h"
#include "milkdrop/classic_overlay_geometry.h"
#include <iostream>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>
#include <utility>

bool MilkdropRuntime::initialize(IRenderer& renderer) {
    renderer_ = &renderer;
    return true;
}

void MilkdropRuntime::shutdown() {
    renderer_ = nullptr;
}

bool MilkdropRuntime::loadPreset(const std::string& path, std::string& error) {
    if (!preset_.loadFile(path, error)) return false;
    currentPresetPath_ = path;
    activePixelShaders_ = preset_.pixelShaders();
    if (!activePixelShaders_.warpTextures.empty() || !activePixelShaders_.compositeTextures.empty())
        activePixelShaders_.textureEpoch = ++textureEpoch_;
    shaderClock_.reload();
    return true;
}

void MilkdropRuntime::update(const FrameInfo& frame, const SoundInfo& sound) {
    currentFrame_ = frame;
    currentSound_ = sound;
    preset_.update(frame, sound);
    if (preset_.loaded()) shaderInputs_ = shaderClock_.update(frame.timeSeconds, frame.frameIndex);
}

void MilkdropRuntime::setMeshResolution(unsigned cols, unsigned rows) {
    meshCols_ = std::clamp(cols, 2u, 128u);
    meshRows_ = std::clamp(rows, 2u, 96u);
}

void MilkdropRuntime::toggleWarpMesh() {
    meshEnabled_ = !meshEnabled_;
    std::cerr << "[mesh] per-pixel " << (meshEnabled_ ? "enabled" : "disabled (global warp)") << '\n';
}

void MilkdropRuntime::cycleWarpMeshLimit() {
    constexpr float limits[] = {4.0f, 0.15f, 0.30f, 0.60f};
    meshLimitStep_ = (meshLimitStep_ + 1) % 4;
    meshOffsetLimit_ = limits[meshLimitStep_];
    std::cerr << "[mesh] max UV offset=" << meshOffsetLimit_ << '\n';
}

void MilkdropRuntime::toggleWarpMeshDiagnostics() {
    meshDiagnostics_ = !meshDiagnostics_;
    std::cerr << "[mesh] CPU diagnostics " << (meshDiagnostics_ ? "enabled" : "disabled") << '\n';
}

void MilkdropRuntime::render(IRenderer& renderer) {
    std::vector<WarpMeshVertex> motionMesh;
    if (preset_.loaded()) {
        renderer.setPresetFeedback(preset_.feedback());
        renderer.setPresetPixelShaders(activePixelShaders_);
        renderer.setPresetShaderInputs(shaderInputs_);
        renderer.setPresetShaderQRegisters(preset_.shaderQRegisters());
        {
            // Even a preset without EEL uses the global warp vertex grid.
            // Disabling per-pixel EEL disables only the local displacement.
            const bool useLocal = meshEnabled_ && preset_.hasPerPixel();
            // GPU vertex shader is the normal fast path: no per-node CPU
            // variable maps or triangle vertex uploads each frame.
            bool gpuSubmitted = false;
            const bool needsMotionMesh = classic_overlay::motionVisible(preset_.feedback(), currentFrame_);
            // Force a CPU reference run for A/B comparisons and debugging.
            const bool forceCpu = std::getenv("MILKDROPVK_FORCE_CPU_MESH") != nullptr;
            if (!forceCpu && (!useLocal || preset_.hasGpuWarp())) {
                const auto gpu = preset_.gpuWarpProgram(currentSound_, meshCols_,
                                                        meshRows_, meshOffsetLimit_, !useLocal);
                if (renderer.drawGpuWarpMesh(gpu)) {
                    gpuSubmitted = true;
                    // Motion vectors need the local field even on the GPU path.
                    // Evaluate once and reuse for optional diagnostics.
                    const bool diagnosticFrame = meshDiagnostics_ && currentFrame_.frameIndex % 120 == 0;
                    if ((needsMotionMesh && useLocal) || diagnosticFrame) {
                        WarpMeshDiagnostics stats;
                        const auto begin = std::chrono::steady_clock::now();
                        auto mesh = preset_.buildWarpMesh(currentFrame_, currentSound_,
                            meshCols_, meshRows_, diagnosticFrame ? &stats : nullptr, meshOffsetLimit_, !useLocal);
                        if (needsMotionMesh) motionMesh = std::move(mesh);
                        const auto ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - begin).count();
                        if (diagnosticFrame) std::cerr << "[mesh] GPU active; CPU reference=" << ms
                                  << "ms nodes=" << stats.evaluatedNodes
                                  << " outside=" << stats.outsideUvNodes
                                  << " reversed=" << stats.reversedTriangles << '\n';
                    }
                    // The actual warp still uses the GPU vertex shader.
                }
            }
            if (!gpuSubmitted) {
                WarpMeshDiagnostics stats;
                const auto begin = std::chrono::steady_clock::now();
                auto mesh = preset_.buildWarpMesh(currentFrame_, currentSound_,
                    meshCols_, meshRows_, meshDiagnostics_ ? &stats : nullptr,
                    meshOffsetLimit_, !useLocal);
                const auto end = std::chrono::steady_clock::now();
                if (meshDiagnostics_ && currentFrame_.frameIndex % 120 == 0) {
                    const double ms = std::chrono::duration<double, std::milli>(
                        end - begin).count();
                    std::cerr << "[mesh] CPU fallback=" << ms
                              << "ms nodes=" << stats.evaluatedNodes
                              << " outside=" << stats.outsideUvNodes
                              << " reversed=" << stats.reversedTriangles
                              << " degenerate=" << stats.degenerateTriangles
                              << " maxOffset=" << stats.maximumOffset << '\n';
                }
                renderer.drawWarpMesh(mesh);
                if (needsMotionMesh) motionMesh = std::move(mesh);
            }
        }
    }
    if (preset_.loaded()) {
        auto motion = classic_overlay::motionVectors(preset_.feedback(), currentFrame_, currentSound_,
                                                      motionMesh, meshCols_, meshRows_);
        if (!motion.empty()) renderer.drawShapes(motion, ShapeLayer::Motion);
        auto customShapes = preset_.customShapeGeometry(currentFrame_);
        if (!customShapes.empty()) renderer.drawShapes(customShapes, ShapeLayer::Custom);
        auto customWaves = preset_.customWaveGeometry(currentSound_);
        if (!customWaves.empty()) renderer.drawCustomWaves(customWaves);
    }
    switch (debugMode_) {
        case DebugWaveMode::RawWaveform:
            renderRawWaveform(renderer);
            break;
        case DebugWaveMode::SmoothedWaveform:
            renderSmoothedWaveform(renderer);
            break;
        case DebugWaveMode::SpectrumBars:
            renderSpectrumBars(renderer);
            break;
    }
    if (preset_.loaded()) {
        auto center = classic_overlay::centerDarkening(preset_.feedback(), currentFrame_);
        if (!center.empty()) renderer.drawShapes(center, ShapeLayer::CenterDarkening);
        auto borders = classic_overlay::borders(preset_.feedback());
        if (!borders.empty()) renderer.drawShapes(borders, ShapeLayer::Borders);
    }
}

void MilkdropRuntime::setDebugWaveMode(DebugWaveMode mode) {
    debugMode_ = mode;
}

const char* MilkdropRuntime::debugWaveModeName() const {
    switch (debugMode_) {
        case DebugWaveMode::RawWaveform: return "Raw waveform";
        case DebugWaveMode::SmoothedWaveform: return "Smoothed waveform";
        case DebugWaveMode::SpectrumBars: return "Spectrum bars";
        default: return "Unknown";
    }
}

void MilkdropRuntime::renderRawWaveform(IRenderer& renderer) {
    const auto drawNative = [&](std::vector<WaveVertex> vertices) {
        if (preset_.loaded())
            milkdrop_wave_style::apply(vertices, preset_.feedback(), currentSound_);
        renderer.drawWaves(vertices);
    };
    if (preset_.loaded() && preset_.feedback().waveMode == 0) {
        drawNative(makeCircularMilkdropWave(currentSound_, preset_.feedback(),
            currentFrame_.timeSeconds, currentFrame_.width, currentFrame_.height));
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 1) {
        drawNative(makeXYOscillationSpiralMilkdropWave(
            currentSound_, preset_.feedback(), currentFrame_.timeSeconds,
            currentFrame_.width, currentFrame_.height));
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 2) {
        drawNative(makeCenteredSpiroMilkdropWave(
            currentSound_, preset_.feedback(),
            currentFrame_.width, currentFrame_.height));
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 3) {
        auto wave = makeTrebleModulatedCenteredSpiroMilkdropWave(
            currentSound_, preset_.feedback(),
            currentFrame_.width, currentFrame_.height);
        if (preset_.loaded())
            milkdrop_wave_style::apply(wave, preset_.feedback(), currentSound_);
        // Optional diagnostics: confirms whether a black window is caused
        // by an actual silent/zero-alpha waveform or by GPU rendering.
        static const bool trace = std::getenv("MILKDROPVK_TRACE_WAVE") != nullptr;
        if (trace && currentFrame_.frameIndex % 120 == 0) {
            const float absoluteTreble = 0.5f *
                (currentSound_.imm[0][2] + currentSound_.imm[1][2]);
            const float averageTreble = 0.5f *
                (currentSound_.long_avg[0][2] + currentSound_.long_avg[1][2]);
            std::cerr << "[wave] nWaveMode=3 absolute_treb=" << absoluteTreble
                      << " baseline=" << averageTreble
                      << " relative_treb=" << milkdropRelativeTreble(currentSound_)
                      << " alpha=" << (wave.empty() ? 0.0f : wave.front().a)
                      << " vertices=" << wave.size() << '\n';
        }
        renderer.drawWaves(wave);
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 4) {
        drawNative(makeDerivativeMilkdropWave(
            currentSound_, preset_.feedback(), currentFrame_.width));
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 5) {
        drawNative(makeExplosiveHashMilkdropWave(
            currentSound_, preset_.feedback(), currentFrame_.timeSeconds,
            currentFrame_.width, currentFrame_.height));
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 6) {
        drawNative(makeLineMilkdropWave(currentSound_, preset_.feedback()));
        return;
    }
    if (preset_.loaded() && preset_.feedback().waveMode == 7) {
        auto stereo = makeDoubleLineMilkdropWave(currentSound_, preset_.feedback());
        milkdrop_wave_style::apply(stereo.vertices, preset_.feedback(), currentSound_);
        renderer.drawWaveStrips(stereo.vertices, stereo.secondStripStart);
        return;
    }
    std::vector<WaveVertex> wave;
    wave.reserve(512);

    constexpr int outputVertices = 512;
    constexpr float amplitudeScale = 0.35f;

    for (int i = 0; i < outputVertices; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(outputVertices - 1);
        const float srcIndexF = t * static_cast<float>(kWaveformSamples - 1);

        const int i0 = static_cast<int>(srcIndexF);
        const int i1 = std::min(i0 + 1, kWaveformSamples - 1);
        const float frac = srcIndexF - static_cast<float>(i0);

        const float left0 = currentSound_.waveform[0][i0];
        const float left1 = currentSound_.waveform[0][i1];
        const float right0 = currentSound_.waveform[1][i0];
        const float right1 = currentSound_.waveform[1][i1];

        const float left = left0 + (left1 - left0) * frac;
        const float right = right0 + (right1 - right0) * frac;
        float sample = 0.5f * (left + right);
        if (preset_.loaded() && preset_.feedback().waveSmoothing > 0.0f) {
            // Smooth the displayed wave only. Raw PipeWire samples and the
            // FFT input are never modified by a preset's visual settings.
            const float amount = preset_.feedback().waveSmoothing;
            const int radius = std::max(1, static_cast<int>(std::lround(amount * 6.0f)));
            float sum = 0.0f;
            for (int k = -radius; k <= radius; ++k) {
                const int idx = std::clamp(i0 + k, 0, kWaveformSamples - 1);
                sum += 0.5f * (currentSound_.waveform[0][idx] + currentSound_.waveform[1][idx]);
            }
            const float smoothed = sum / static_cast<float>(radius * 2 + 1);
            sample += (smoothed - sample) * amount;
        }

        WaveVertex v{};
        v.x = t * 2.0f - 1.0f;
        v.y = std::clamp(sample * amplitudeScale, -0.95f, 0.95f);
        if (preset_.loaded()) {
            const auto& p = preset_.feedback();
            v.x = std::clamp(v.x + (p.waveX - 0.5f) * 2.0f, -1.0f, 1.0f);
            v.y = std::clamp((0.5f - p.waveY) * 2.0f +
                             sample * amplitudeScale * p.waveScale, -0.95f, 0.95f);
        }

        const float mag = std::min(std::fabs(sample) * 4.0f, 1.0f);
        v.r = 0.65f + 0.35f * mag;
        v.g = 0.80f + 0.20f * mag;
        v.b = 1.00f;
        v.a = 1.00f;

        if (preset_.loaded()) {
            const auto& p = preset_.feedback();
            v.r = p.waveR;
            v.g = p.waveG;
            v.b = p.waveB;
            v.a = p.waveA;
        }
        wave.push_back(v);
    }

    drawNative(wave);
}

void MilkdropRuntime::renderSmoothedWaveform(IRenderer& renderer) {
    std::vector<WaveVertex> wave;
    wave.reserve(512);

    constexpr int outputVertices = 512;
    constexpr float amplitudeScale = 0.20f;

    for (int i = 0; i < outputVertices; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(outputVertices - 1);
        const float srcIndexF = t * static_cast<float>(kWaveformSamples - 1);

        float accum = 0.0f;
        int count = 0;

        for (int k = -8; k <= 8; ++k) {
            const int idx = std::clamp(static_cast<int>(srcIndexF) + k, 0, kWaveformSamples - 1);
            const float s = 0.5f * (currentSound_.waveform[0][idx] + currentSound_.waveform[1][idx]);
            accum += s;
            ++count;
        }

        const float sample = accum / static_cast<float>(count);

        WaveVertex v{};
        v.x = t * 2.0f - 1.0f;
        v.y = std::clamp(sample * amplitudeScale, -0.95f, 0.95f);

        v.r = 1.0f;
        v.g = 0.9f;
        v.b = 0.2f;
        v.a = 1.0f;

        if (preset_.loaded()) {
            const auto& p = preset_.feedback();
            v.r = p.waveR;
            v.g = p.waveG;
            v.b = p.waveB;
            v.a = p.waveA;
        }
        wave.push_back(v);
    }

    renderer.drawWaves(wave);
}

void MilkdropRuntime::renderSpectrumBars(IRenderer& renderer) {
    // Display 32 logarithmically grouped FFT bands from actual captured audio.
    // Each band is the maximum magnitude in its frequency interval so narrow
    // tones remain visible. AudioAnalyzer supplies 512 magnitude bins.
    constexpr int kBars = 32;
    constexpr float kBottom = -0.9f;
    constexpr float kMaxHeight = 1.7f;
    constexpr float kHalfWidth = 0.022f;
    std::vector<ShapeVertex> shapes;
    shapes.reserve(kBars * 6);

    const auto make = [](float x, float y, float r, float g, float b, float a) {
        return ShapeVertex{x, y, r, g, b, a};
    };
    for (int bar = 0; bar < kBars; ++bar) {
        const float u = static_cast<float>(bar) / static_cast<float>(kBars - 1);
        const float x = -0.94f + 1.88f * u;
        const float lo = static_cast<float>(bar) / kBars;
        const float hi = static_cast<float>(bar + 1) / kBars;
        const int startBin = std::clamp(static_cast<int>(std::pow(kSpectrumBins - 1.0f, lo)), 1, kSpectrumBins - 1);
        const int endBin = std::clamp(static_cast<int>(std::ceil(std::pow(kSpectrumBins - 1.0f, hi))),
                                     startBin + 1, kSpectrumBins);
        float magnitude = 0.0f;
        for (int bin = startBin; bin < endBin; ++bin) {
            magnitude = std::max(magnitude,
                0.5f * (currentSound_.spectrum[0][bin] + currentSound_.spectrum[1][bin]));
        }
        magnitude = std::clamp(magnitude * 2.5f, 0.0f, 1.0f);
        const float top = kBottom + magnitude * kMaxHeight;
        const float r = 0.25f + 0.75f * magnitude;
        const float g = 0.85f - 0.35f * u;
        const float b = 0.35f + 0.65f * (1.0f - u);
        const ShapeVertex bl = make(x - kHalfWidth, kBottom, r, g, b, 0.9f);
        const ShapeVertex br = make(x + kHalfWidth, kBottom, r, g, b, 0.9f);
        const ShapeVertex tl = make(x - kHalfWidth, top, r, g, b, 0.9f);
        const ShapeVertex tr = make(x + kHalfWidth, top, r, g, b, 0.9f);
        shapes.insert(shapes.end(), {bl, br, tl, tl, br, tr});
    }
    renderer.drawShapes(shapes, ShapeLayer::Native);
}

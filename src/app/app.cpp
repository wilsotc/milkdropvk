#include "app/app.h"
#include "app/capture_clock.h"

#include "milkdrop/runtime.h"
#include "platform/sdl_platform.h"

#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <thread>

namespace {
// Default to 60 FPS to keep an otherwise uncapped MAILBOX/Vulkan render loop
// from consuming a whole CPU core. 0 disables pacing for benchmarking.
bool performanceReportingEnabled() {
    const char* flag = std::getenv("MILKDROPVK_PERF");
    return flag && std::strcmp(flag, "1") == 0;
}

unsigned maximumFps() {
    const char* configured = std::getenv("MILKDROPVK_MAX_FPS");
    if (configured == nullptr || *configured == '\0') return 60;
    errno = 0;
    char* end = nullptr;
    const long value = std::strtol(configured, &end, 10);
    if (errno != 0 || end == configured || *end != '\0' || value < 0 || value > 360) {
        std::cerr << "[app] invalid MILKDROPVK_MAX_FPS; using 60\n";
        return 60;
    }
    return static_cast<unsigned>(value);
}
} // namespace

bool App::initialize() {
	std::cerr << "[app] initialize begin\n";
	running_ = true;

    if (!auditAudioPath_.empty()) {
        auditAudio_ = std::make_unique<milkdrop_capture::CaptureAudio>();
        if (!auditAudio_->load(auditAudioPath_.c_str())) return false;
    }
	WindowConfig cfg;
	cfg.width = 1600;
	cfg.height = 900;
	cfg.fullscreen = false;

	std::cerr << "[app] initializing platform\n";
	if (!platform_.initialize(cfg)) {
		std::cerr << "[app] platform initialize failed\n";
		return false;
	}

	std::cerr << "[app] platform initialized, window=" << platform_.window() << '\n';
    if (auditFrames_) std::cerr << "[capture] SDL video driver: " << SDL_GetCurrentVideoDriver() << '\n';

    performanceEnabled_ = performanceReportingEnabled();
    const char* replay = std::getenv("MILKDROPVK_DIAGNOSTIC_REPLAY");
    deterministicReplay_ = auditFrames_ || (replay && std::strcmp(replay, "1") == 0);
    renderer_.setRuntimeAuditEnabled(auditFrames_ != 0);
    if (deterministicReplay_)
        std::cerr << "[capture] deterministic replay enabled (fixed time, "
                  << (auditAudio_ ? "WAV audio" : "silent audio") << ")\n";
    renderer_.setGpuTimingEnabled(performanceEnabled_);
    std::cerr << "[app] initializing renderer\n";
    if (!renderer_.initialize(platform_.window(),
				platform_.drawableWidth(),
				platform_.drawableHeight())) {
		std::cerr << "[app] renderer initialize failed\n";
		return false;
	}

	std::cerr << "[app] renderer initialized\n";

	std::cerr << "[app] initializing host\n";
	if (!host_.initialize(renderer_)) {
		std::cerr << "[app] host initialize failed\n";
		return false;
	}

    host_.setMeshResolution(meshCols_, meshRows_);
    renderer_.setWarpGridDimensions(meshCols_, meshRows_);
    if (!presetDirectoryPath_.empty()) {
        std::error_code error;
        if (!presetDirectory_.open(presetDirectoryPath_, &error)) {
            std::cerr << "[preset] cannot open directory " << presetDirectoryPath_
                      << ": " << error.message() << '\n';
            shutdown();
            return false;
        }
        if (!cyclePreset(1)) {
            std::cerr << "[preset] no loadable .milk files in " << presetDirectoryPath_ << '\n';
            shutdown();
            return false;
        }
    } else if (!initialPreset_.empty()) {
        if (host_.loadPreset(initialPreset_)) {
            presetDirectory_.selectLoaded(initialPreset_);
        } else if (auditFrames_) {
            shutdown();
            return false;
        } // Nonfatal outside audit; preserve Vulkan demo on error.
    }

	// Audio is optional: a missing PipeWire server must never prevent the
    // already initialized SDL window and Vulkan renderer from running.
    if (!deterministicReplay_ && !audioCapture_.initialize()) {
        std::cerr << "[app] PipeWire monitor unavailable; rendering silent audio\n";
    }

    std::cerr << "[app] initialize success\n";
	return true;
}

void App::run() {
    using Clock = std::chrono::steady_clock;
    // Command line takes precedence over the legacy environment variable.
    const unsigned fpsLimit = fpsLimitOverride_ ? *fpsLimitOverride_ : maximumFps();
    const auto period = fpsLimit != 0
        ? std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / fpsLimit))
        : Clock::duration::zero();
    auto nextFrame = Clock::now();
    auto reportStart = nextFrame;
    std::uint64_t intervalFrames = 0;
    double intervalFrameWallMs = 0.0;
    double maximumFrameWallMs = 0.0;
    std::cerr << "[app] render FPS cap: " << fpsLimit
              << (fpsLimit == 0 ? " (uncapped)\n" : "\n");

	std::uint64_t frameIndex = 0;
	double previousTime = platform_.nowSeconds();

	while (running_) {
        const auto frameStartWall = performanceEnabled_ ? Clock::now() : Clock::time_point{};
		platform_.pumpEvents(running_);
        if (auditFrames_ && !running_) break;

        // Audit the chosen preset without keyboard/reload/drop changes.
        if (!auditFrames_) {
		switch (platform_.consumeDebugModeKey()) {
			case DebugModeKey::RawWaveform:
				host_.setDebugWaveMode(DebugWaveMode::RawWaveform);
				break;

			case DebugModeKey::SmoothedWaveform:
				host_.setDebugWaveMode(DebugWaveMode::SmoothedWaveform);
				break;

			case DebugModeKey::SpectrumBars:
				host_.setDebugWaveMode(DebugWaveMode::SpectrumBars);
				break;

			case DebugModeKey::None:
			default:
				break;
		}
        if (auto path = platform_.consumeDroppedPresetPath(); !path.empty()) {
            if (host_.loadPreset(path)) presetDirectory_.selectLoaded(path);
        }
        if (platform_.consumeReloadPreset()) host_.reloadPreset();
        const int presetStep = platform_.consumePresetStep();
        for (int i = 0; i < std::abs(presetStep); ++i) {
            if (!cyclePreset(presetStep > 0 ? 1 : -1)) break;
        }
        const unsigned actions = platform_.consumeWarpDebugActions();
        if (actions & WarpToggleMesh) host_.toggleWarpMesh();
        if (actions & WarpToggleGrid) renderer_.toggleWarpGridOverlay();
        if (actions & WarpCycleAddress) renderer_.cycleFeedbackAddressMode();
        if (actions & WarpCycleLimit) host_.cycleWarpMeshLimit();
        if (actions & WarpToggleStats) {
            host_.toggleWarpMeshDiagnostics();
            renderer_.toggleUvCpuDiagnostics();
        }
        if (actions & WarpCycleUvStage) renderer_.cycleUvDiagnosticMode();
        }

		const std::uint32_t width = platform_.drawableWidth();
		const std::uint32_t height = platform_.drawableHeight();

		if (width == 0 || height == 0) {
			SDL_Delay(10);
			continue;
		}

		if (renderer_.needsResize(width, height)) {
            if (auditFrames_) std::cerr << "[capture] resized to " << width << 'x' << height << '\n';
			if (!renderer_.resize(width, height)) {
				std::cerr << "[app] renderer resize failed\n";
			}
		}

		const double now = platform_.nowSeconds();
		const double delta = now - previousTime;
		previousTime = now;

		FrameInfo frame{};
        const auto captureTime = milkdrop_capture::frameTime(
            deterministicReplay_, frameIndex, fpsLimit, now, delta);
		frame.frameIndex = frameIndex++;
		frame.timeSeconds = captureTime.seconds;
		frame.deltaSeconds = captureTime.delta;
		frame.fps = captureTime.fps;
		frame.width = width;
		frame.height = height;

        // Continuous feedback controls; independent of 1/2/3 visualization modes.
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        const float dt = static_cast<float>(std::clamp(frame.deltaSeconds, 0.0, 0.05));
        const float zoomDelta = (int(keys[SDL_SCANCODE_E] != 0) - int(keys[SDL_SCANCODE_Q] != 0)) * 0.015f * dt;
        const float rotationDelta = (int(keys[SDL_SCANCODE_D] != 0) - int(keys[SDL_SCANCODE_A] != 0)) * 0.025f * dt;
        const float decayDelta = (int(keys[SDL_SCANCODE_X] != 0) - int(keys[SDL_SCANCODE_Z] != 0)) * 0.08f * dt;
        if (!auditFrames_) renderer_.adjustFeedback(zoomDelta, rotationDelta, decayDelta);

        if (auditAudio_) {
            host_.update(auditAudio_->update(frame.frameIndex, static_cast<unsigned>(captureTime.fps)), frame);
        } else if (deterministicReplay_) {
            host_.update(SoundInfo{}, frame);
        } else {
            audioCapture_.update();
            host_.update(audioCapture_.soundInfo(), frame);
        }

		renderer_.beginFrame(frame);
		host_.render();
        renderer_.endFrame();
        if (auditFrames_ && frameIndex >= auditFrames_) {
            std::cerr << "[runtime-audit] complete frames=" << frameIndex << '\n';
            break;
        }

        // Wall time spent on this frame includes any acquire/present waiting.
        // It is not CPU time, nor is it a substitute for GPU timestamps.
        if (performanceEnabled_) {
            const double wallMs = std::chrono::duration<double, std::milli>(
                Clock::now() - frameStartWall).count();
            intervalFrameWallMs += wallMs;
            maximumFrameWallMs = std::max(maximumFrameWallMs, wallMs);
            ++intervalFrames;
        }

        // Keep audio capture on PipeWire's own thread. The analysis scheduler
        // is separately capped at ~60 Hz, independent of this render pacing.
        if (fpsLimit != 0) {
            nextFrame += period;
            const auto nowFrame = Clock::now();
            if (nextFrame > nowFrame) {
                std::this_thread::sleep_until(nextFrame);
            } else {
                // Do not accumulate sleep debt after a slow frame or resize.
                nextFrame = nowFrame;
            }
        }

        if (performanceEnabled_) {
            const auto reportNow = Clock::now();
            const double seconds = std::chrono::duration<double>(reportNow - reportStart).count();
            if (seconds >= 1.0) {
                const double fps = static_cast<double>(intervalFrames) / seconds;
                const double meanWallMs = intervalFrames ? intervalFrameWallMs / intervalFrames : 0.0;
                const auto gpu = renderer_.takeGpuTimingAverages();
                std::ostringstream report;
                report << std::fixed << std::setprecision(2)
                       << "[perf] FPS=" << fps
                       << " frame-wall=" << meanWallMs << "ms"
                       << " max-wall=" << maximumFrameWallMs << "ms";
                std::ostringstream title;
                title << std::fixed << std::setprecision(1)
                      << "MilkDropVK | " << fps << " FPS";
                if (gpu.samples) {
                    report << " gpu-ms(warp=" << gpu.warpMs
                           << " geometry=" << gpu.geometryMs
                           << " barrier=" << gpu.barrierMs
                           << " composite=" << gpu.compositeMs
                           << " total=" << gpu.totalMs << ")"
                           << " samples=" << gpu.samples;
                    title << " | GPU " << gpu.totalMs << " ms";
                } else {
                    report << " gpu=unavailable-or-pending";
                }
                std::cerr << report.str() << '\n';
                SDL_SetWindowTitle(platform_.window(), title.str().c_str());
                reportStart = reportNow;
                intervalFrames = 0;
                intervalFrameWallMs = 0.0;
                maximumFrameWallMs = 0.0;
            }
        }
    }
}

bool App::cyclePreset(int direction) {
    if (!presetDirectory_.active()) {
        std::cerr << "[preset] no directory selected; start with --preset or --preset-dir, "
                     "or drop a .milk file\n";
        return false;
    }
    const auto candidates = presetDirectory_.candidates(direction);
    if (candidates.empty()) {
        std::cerr << "[preset] no other .milk files in " << presetDirectory_.directory() << '\n';
        return false;
    }
    for (const auto& path : candidates) {
        if (host_.loadPreset(path.string())) {
            presetDirectory_.selectLoaded(path);
            std::cerr << "[preset] " << (direction > 0 ? "next" : "previous")
                      << ": " << path.filename().string() << '\n';
            return true;
        }
    }
    std::cerr << "[preset] no loadable alternative in " << presetDirectory_.directory() << '\n';
    return false;
}

void App::shutdown() {
	std::cerr << "[app] shutdown begin\n";
    audioCapture_.shutdown();
    host_.shutdown();
    renderer_.shutdown();
	platform_.shutdown();
	std::cerr << "[app] shutdown end\n";
}

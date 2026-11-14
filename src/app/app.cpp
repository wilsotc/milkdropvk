#include "app/app.h"

#include "milkdrop/runtime.h"
#include "platform/sdl_platform.h"

#include <SDL.h>
#include <algorithm>
#include <iostream>

bool App::initialize() {
	std::cerr << "[app] initialize begin\n";
	running_ = true;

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
    if (!initialPreset_.empty()) {
        host_.loadPreset(initialPreset_); // Nonfatal; preserve Vulkan demo on error.
    }

	// Audio is optional: a missing PipeWire server must never prevent the
    // already initialized SDL window and Vulkan renderer from running.
    if (!audioCapture_.initialize()) {
        std::cerr << "[app] PipeWire monitor unavailable; rendering silent audio\n";
    }

    std::cerr << "[app] initialize success\n";
	return true;
}

void App::run() {
	std::uint64_t frameIndex = 0;
	double previousTime = platform_.nowSeconds();

	while (running_) {
		platform_.pumpEvents(running_);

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
            host_.loadPreset(path);
        }
        if (platform_.consumeReloadPreset()) host_.reloadPreset();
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

		const std::uint32_t width = platform_.drawableWidth();
		const std::uint32_t height = platform_.drawableHeight();

		if (width == 0 || height == 0) {
			SDL_Delay(10);
			continue;
		}

		if (renderer_.needsResize(width, height)) {
			if (!renderer_.resize(width, height)) {
				std::cerr << "[app] renderer resize failed\n";
			}
		}

		const double now = platform_.nowSeconds();
		const double delta = now - previousTime;
		previousTime = now;

		FrameInfo frame{};
		frame.frameIndex = frameIndex++;
		frame.timeSeconds = now;
		frame.deltaSeconds = delta;
		frame.fps = (delta > 0.0) ? static_cast<float>(1.0 / delta) : 0.0f;
		frame.width = width;
		frame.height = height;

        // Continuous feedback controls; independent of 1/2/3 visualization modes.
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        const float dt = static_cast<float>(std::clamp(delta, 0.0, 0.05));
        const float zoomDelta = (int(keys[SDL_SCANCODE_E] != 0) - int(keys[SDL_SCANCODE_Q] != 0)) * 0.015f * dt;
        const float rotationDelta = (int(keys[SDL_SCANCODE_D] != 0) - int(keys[SDL_SCANCODE_A] != 0)) * 0.025f * dt;
        const float decayDelta = (int(keys[SDL_SCANCODE_X] != 0) - int(keys[SDL_SCANCODE_Z] != 0)) * 0.08f * dt;
        renderer_.adjustFeedback(zoomDelta, rotationDelta, decayDelta);

        audioCapture_.update();
        host_.update(audioCapture_.soundInfo(), frame);

		renderer_.beginFrame(frame);
		host_.render();
		renderer_.endFrame();
	}
}

void App::shutdown() {
	std::cerr << "[app] shutdown begin\n";
    audioCapture_.shutdown();
    host_.shutdown();
    renderer_.shutdown();
	platform_.shutdown();
	std::cerr << "[app] shutdown end\n";
}

#include "platform/sdl_platform.h"

#include <SDL.h>
#include <SDL_vulkan.h>

#include <iostream>
#include <utility>

bool SdlPlatform::initialize(const WindowConfig& cfg) {
    std::cerr << "[sdl] SDL_Init begin\n";

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS) != 0) {
        std::cerr << "[sdl] SDL_Init failed: " << SDL_GetError() << '\n';
        return false;
    }

    Uint32 flags = SDL_WINDOW_VULKAN;
    if (cfg.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (cfg.borderless) {
        flags |= SDL_WINDOW_BORDERLESS;
    }

    std::cerr << "[sdl] creating window " << cfg.width << "x" << cfg.height << '\n';

    window_ = SDL_CreateWindow(
        "MilkDropVK",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        cfg.width,
        cfg.height,
        flags);

    if (window_ == nullptr) {
        std::cerr << "[sdl] SDL_CreateWindow failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return false;
    }

    perfFreq_ = SDL_GetPerformanceFrequency();
    startCounter_ = SDL_GetPerformanceCounter();

    fullscreen_ = cfg.fullscreen;
    if (fullscreen_) {
        setFullscreen(true);
    }

    std::cerr << "[sdl] window created ok\n";
    return true;
}

void SdlPlatform::shutdown() {
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    SDL_Quit();
}

void SdlPlatform::pumpEvents(bool& running) {
    pendingDebugModeKey_ = DebugModeKey::None;
    pendingReloadPreset_ = false;
    pendingPresetStep_ = 0;
    pendingWarpActions_ = 0;

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_QUIT:
                std::cerr << "[sdl] quit event\n";
                running = false;
                break;

            case SDL_KEYDOWN:
                if (event.key.repeat != 0) {
                    break;
                }

                std::cerr << "[sdl] keydown sym=" << SDL_GetKeyName(event.key.keysym.sym) << '\n';

                switch (event.key.keysym.sym) {
                    case SDLK_ESCAPE:
                        running = false;
                        break;

                    case SDLK_F11:
                        setFullscreen(!fullscreen_);
                        break;

                    case SDLK_1:
                    case SDLK_KP_1:
                        std::cerr << "[sdl] debug mode key -> RawWaveform\n";
                        pendingDebugModeKey_ = DebugModeKey::RawWaveform;
                        break;

                    case SDLK_2:
                    case SDLK_KP_2:
                        std::cerr << "[sdl] debug mode key -> SmoothedWaveform\n";
                        pendingDebugModeKey_ = DebugModeKey::SmoothedWaveform;
                        break;

                    case SDLK_LEFT:
                    case SDLK_PAGEUP:
                        if (pendingPresetStep_ > -32) --pendingPresetStep_;
                        break;
                    case SDLK_RIGHT:
                    case SDLK_PAGEDOWN:
                        if (pendingPresetStep_ < 32) ++pendingPresetStep_;
                        break;

                    case SDLK_r:
                        pendingReloadPreset_ = true;
                        break;
                    case SDLK_m: pendingWarpActions_ |= WarpToggleMesh; break;
                    case SDLK_v: pendingWarpActions_ |= WarpToggleGrid; break;
                    case SDLK_b: pendingWarpActions_ |= WarpCycleAddress; break;
                    case SDLK_l: pendingWarpActions_ |= WarpCycleLimit; break;
                    case SDLK_h: pendingWarpActions_ |= WarpToggleStats; break;
                    case SDLK_n: pendingWarpActions_ |= WarpCycleUvStage; break;

                    case SDLK_3:
                    case SDLK_KP_3:
                        std::cerr << "[sdl] debug mode key -> SpectrumBars\n";
                        pendingDebugModeKey_ = DebugModeKey::SpectrumBars;
                        break;

                    default:
                        break;
                }
                break;

            case SDL_DROPFILE:
                if (event.drop.file != nullptr) {
                    pendingPresetPath_ = event.drop.file;
                    SDL_free(event.drop.file);
                }
                break;

            default:
                break;
        }
    }
}

std::uint32_t SdlPlatform::drawableWidth() const {
    int w = 0;
    int h = 0;
    if (window_ != nullptr) {
        SDL_GetWindowSize(window_, &w, &h);
    }
    return static_cast<std::uint32_t>(w);
}

std::uint32_t SdlPlatform::drawableHeight() const {
    int w = 0;
    int h = 0;
    if (window_ != nullptr) {
        SDL_GetWindowSize(window_, &w, &h);
    }
    return static_cast<std::uint32_t>(h);
}

void SdlPlatform::setFullscreen(bool enabled) {
    fullscreen_ = enabled;
    if (window_ == nullptr) {
        return;
    }

    if (enabled) {
        SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowFullscreen(window_, 0);
    }
}

double SdlPlatform::nowSeconds() const {
    if (perfFreq_ == 0) {
        return 0.0;
    }

    const Uint64 now = SDL_GetPerformanceCounter();
    const Uint64 delta = now - startCounter_;
    return static_cast<double>(delta) / static_cast<double>(perfFreq_);
}

DebugModeKey SdlPlatform::consumeDebugModeKey() {
    const DebugModeKey key = pendingDebugModeKey_;
    pendingDebugModeKey_ = DebugModeKey::None;
    return key;
}

std::string SdlPlatform::consumeDroppedPresetPath() {
    return std::exchange(pendingPresetPath_, {});
}

bool SdlPlatform::consumeReloadPreset() {
    return std::exchange(pendingReloadPreset_, false);
}

unsigned SdlPlatform::consumeWarpDebugActions() {
    return std::exchange(pendingWarpActions_, 0u);
}

int SdlPlatform::consumePresetStep() {
    return std::exchange(pendingPresetStep_, 0);
}

#pragma once

#include <SDL.h>

#include <cstdint>
#include <string>

struct WindowConfig {
    int width = 1600;
    int height = 900;
    bool fullscreen = false;
    bool borderless = false;
    bool resizable = true;
};

enum class DebugModeKey {
    None,
    RawWaveform,
    SmoothedWaveform,
    SpectrumBars
};

// Each bit represents a one-shot debug key event; multiple keys can be
// pressed in a frame without overwriting one another.
enum WarpDebugAction : unsigned {
    WarpToggleMesh = 1u << 0,     // M
    WarpToggleGrid = 1u << 1,     // V
    WarpCycleAddress = 1u << 2,   // B
    WarpCycleLimit = 1u << 3,     // L
    WarpToggleStats = 1u << 4,    // H
    WarpCycleUvStage = 1u << 5,   // N
};

class SdlPlatform {
public:
    bool initialize(const WindowConfig& cfg);
    void shutdown();

    void pumpEvents(bool& running);

    SDL_Window* window() const { return window_; }

    std::uint32_t drawableWidth() const;
    std::uint32_t drawableHeight() const;

    void setFullscreen(bool enabled);
    void saveWindowState() {}

    double nowSeconds() const;

    DebugModeKey consumeDebugModeKey();
    unsigned consumeWarpDebugActions();
    std::string consumeDroppedPresetPath();
    bool consumeReloadPreset();
    int consumePresetStep(); // -N: previous, +N: next

private:
    SDL_Window* window_ = nullptr;
    Uint64 perfFreq_ = 0;
    Uint64 startCounter_ = 0;
    bool fullscreen_ = false;
    DebugModeKey pendingDebugModeKey_ = DebugModeKey::None;
    std::string pendingPresetPath_;
    bool pendingReloadPreset_ = false;
    int pendingPresetStep_ = 0;
    unsigned pendingWarpActions_ = 0;
};

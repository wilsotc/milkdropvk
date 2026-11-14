#pragma once

#include "milkdrop/preset_player.h"
#include "milkdrop/runtime.h"
#include "milkdrop/sound_pipeline.h"
#include "milkdrop/ui_overlay.h"
#include "renderer/renderer.h"

class PluginHost {
public:
    bool initialize(IRenderer& renderer);
    void shutdown();

    void update(const SoundInfo& sound, const FrameInfo& frame);
    void render();

    bool loadPreset(const std::string& path);
    bool reloadPreset();
    void setMeshResolution(unsigned cols, unsigned rows);
    void toggleWarpMesh();
    void cycleWarpMeshLimit();
    void toggleWarpMeshDiagnostics();
    void setDebugWaveMode(DebugWaveMode mode);
    const char* debugWaveModeName() const;

private:
    IRenderer* renderer_ = nullptr;
    SoundPipeline soundPipeline_;
    PresetPlayer presetPlayer_;
    MilkdropRuntime runtime_;
    UiOverlay overlay_;
    SoundInfo currentSound_{};
    FrameInfo currentFrame_{};
};

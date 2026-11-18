#pragma once

#include "renderer/renderer.h"
#include "milkdrop/preset_script.h"

#include <string>

enum class DebugWaveMode {
    RawWaveform,
    SmoothedWaveform,
    SpectrumBars
};

class MilkdropRuntime {
public:
    bool initialize(IRenderer& renderer);
    void shutdown();

    bool loadPreset(const std::string& path, std::string& error);
    const std::vector<std::string>& presetWarnings() const { return preset_.warnings(); }
    void update(const FrameInfo& frame, const SoundInfo& sound);
    void render(IRenderer& renderer);
    void setMeshResolution(unsigned cols, unsigned rows);
    void toggleWarpMesh();
    void cycleWarpMeshLimit();
    void toggleWarpMeshDiagnostics();

    void setDebugWaveMode(DebugWaveMode mode);
    DebugWaveMode debugWaveMode() const { return debugMode_; }
    const char* debugWaveModeName() const;

private:
    void renderRawWaveform(IRenderer& renderer);
    void renderSmoothedWaveform(IRenderer& renderer);
    void renderSpectrumBars(IRenderer& renderer);

    IRenderer* renderer_ = nullptr;
    FrameInfo currentFrame_{};
    SoundInfo currentSound_{};
    std::string currentPresetPath_;
    DebugWaveMode debugMode_ = DebugWaveMode::RawWaveform;
    PresetScript preset_;
    PresetPixelShaders activePixelShaders_;
    std::uint64_t textureEpoch_ = 0;
    milkdrop_shader::PresetInputClock shaderClock_;
    milkdrop_shader::PresetInputs shaderInputs_;
    unsigned meshCols_ = 64;
    unsigned meshRows_ = 48;
    bool meshEnabled_ = true;
    bool meshDiagnostics_ = false;
    unsigned meshLimitStep_ = 0;
    float meshOffsetLimit_ = 4.0f;
};

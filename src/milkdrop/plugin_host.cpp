#include "milkdrop/plugin_host.h"

#include <iostream>

bool PluginHost::initialize(IRenderer& renderer) {
    renderer_ = &renderer;

    if (!soundPipeline_.initialize()) {
        return false;
    }
    if (!presetPlayer_.initialize()) {
        return false;
    }
    if (!runtime_.initialize(renderer)) {
        return false;
    }
    if (!overlay_.initialize()) {
        return false;
    }

    return true;
}

void PluginHost::shutdown() {
    overlay_.shutdown();
    runtime_.shutdown();
    presetPlayer_.shutdown();
    soundPipeline_.shutdown();
    renderer_ = nullptr;
}

void PluginHost::update(const SoundInfo& sound, const FrameInfo& frame) {
    currentSound_ = sound;
    currentFrame_ = frame;

    soundPipeline_.update(sound);
    const SoundInfo& analyzed = soundPipeline_.currentSound();
    if (renderer_ != nullptr) {
        const float bass = 0.5f * (analyzed.avg[0][0] + analyzed.avg[1][0]);
        const float mids = 0.5f * (analyzed.avg[0][1] + analyzed.avg[1][1]);
        const float treble = 0.5f * (analyzed.avg[0][2] + analyzed.avg[1][2]);
        renderer_->setAudioLevels(bass, mids, treble);
        renderer_->setShaderBeatLevels(analyzed);
    }
    runtime_.update(frame, analyzed);
    overlay_.update(frame);
}

void PluginHost::render() {
    if (renderer_ == nullptr) {
        return;
    }

    runtime_.render(*renderer_);
    overlay_.render(*renderer_);
}

void PluginHost::setMeshResolution(unsigned cols, unsigned rows) {
    runtime_.setMeshResolution(cols, rows);
}

void PluginHost::toggleWarpMesh() { runtime_.toggleWarpMesh(); }
void PluginHost::cycleWarpMeshLimit() { runtime_.cycleWarpMeshLimit(); }
void PluginHost::toggleWarpMeshDiagnostics() { runtime_.toggleWarpMeshDiagnostics(); }

void PluginHost::setDebugWaveMode(DebugWaveMode mode) {
    switch (mode) {
        case DebugWaveMode::RawWaveform:
            std::cerr << "[host] set mode -> RawWaveform\n";
            break;
        case DebugWaveMode::SmoothedWaveform:
            std::cerr << "[host] set mode -> SmoothedWaveform\n";
            break;
        case DebugWaveMode::SpectrumBars:
            std::cerr << "[host] set mode -> SpectrumBars\n";
            break;
    }

    runtime_.setDebugWaveMode(mode);
}

const char* PluginHost::debugWaveModeName() const {
    return runtime_.debugWaveModeName();
}

bool PluginHost::loadPreset(const std::string& path) {
    std::string error;
    if (!runtime_.loadPreset(path, error)) {
        std::cerr << "[preset] failed to load " << path << ": " << error << '\n';
        return false;
    }
    presetPlayer_.loadPreset(path);
    std::cerr << "[preset] loaded " << path << '\n';
    for (const auto& warning : runtime_.presetWarnings())
        std::cerr << "[preset] limitation: " << warning << '\n';
    return true;
}

bool PluginHost::reloadPreset() {
    const std::string file = presetPlayer_.currentPreset();
    return !file.empty() && loadPreset(file);
}

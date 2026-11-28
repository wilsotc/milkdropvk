#pragma once

#include "app/capture_audio.h"
#include "milkdrop/plugin_host.h"
#include "milkdrop/preset_directory.h"
#include "platform/sdl_platform.h"
#include "platform/pipewire_audio_capture.h"
#include "renderer/vulkan/vk_renderer.h"
#include <memory>
#include <optional>
#include <string>
#include <utility>

class App {
public:
    void setInitialPreset(std::string path) { initialPreset_ = std::move(path); }
    void setPresetDirectory(std::string path) { presetDirectoryPath_ = std::move(path); }
    void setMeshResolution(unsigned cols, unsigned rows) {
        meshCols_ = cols; meshRows_ = rows;
    }
    void setFpsLimit(unsigned fps) { fpsLimitOverride_ = fps; }
    void setAuditFrames(unsigned frames) { auditFrames_ = frames; }
    void setAuditAudio(std::string path) { auditAudioPath_ = std::move(path); }
    bool initialize();
    void run();
    void shutdown();

private:
    bool cyclePreset(int direction);

    SdlPlatform platform_;
    milkdropvk::PresetDirectory presetDirectory_;
    VkRenderer renderer_;
    PluginHost host_;
    PipeWireAudioCapture audioCapture_;
    bool running_ = true;
    bool performanceEnabled_ = false;
    bool deterministicReplay_ = false;
    unsigned auditFrames_ = 0;
    std::string initialPreset_;
    std::string presetDirectoryPath_;
    std::string auditAudioPath_;
    std::unique_ptr<milkdrop_capture::CaptureAudio> auditAudio_;
    unsigned meshCols_ = 64;
    unsigned meshRows_ = 48;
    std::optional<unsigned> fpsLimitOverride_;
};

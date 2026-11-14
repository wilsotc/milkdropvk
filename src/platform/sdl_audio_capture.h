#pragma once

#include "renderer/render_types.h"

class SdlAudioCapture {
public:
    bool initialize();
    void shutdown();
    void update();

    const SoundInfo& soundInfo() const { return soundInfo_; }

private:
    SoundInfo soundInfo_{};
};

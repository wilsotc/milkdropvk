#pragma once

#include "renderer/render_types.h"

class SoundPipeline {
public:
    bool initialize();
    void shutdown();
    void update(const SoundInfo& rawInput);

    const SoundInfo& currentSound() const { return currentSound_; }

private:
    SoundInfo currentSound_{};
};

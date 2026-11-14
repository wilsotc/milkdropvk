#pragma once

#include "renderer/renderer.h"

class UiOverlay {
public:
    bool initialize();
    void shutdown();
    void update(const FrameInfo& frame);
    void render(IRenderer& renderer);

private:
    FrameInfo frame_{};
};

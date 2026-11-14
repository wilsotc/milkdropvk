#pragma once

#include "renderer/render_types.h"

class LegacyTexMgr {
public:
    bool initialize();
    void shutdown();
    TextureHandle createLogicalTexture();
};

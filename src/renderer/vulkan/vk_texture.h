#pragma once

#include "renderer/render_types.h"

#include <cstdint>
#include <unordered_map>

class VkTextureManager {
public:
    bool initialize();
    void shutdown();

    TextureHandle createPlaceholderTexture();
    void release(TextureHandle handle);

private:
    std::unordered_map<std::uint32_t, bool> live_;
    std::uint32_t nextId_ = 1;
};

#include "renderer/vulkan/vk_texture.h"

bool VkTextureManager::initialize() {
    return true;
}

void VkTextureManager::shutdown() {
    live_.clear();
    nextId_ = 1;
}

TextureHandle VkTextureManager::createPlaceholderTexture() {
    TextureHandle handle{nextId_++};
    live_[handle.id] = true;
    return handle;
}

void VkTextureManager::release(TextureHandle handle) {
    live_.erase(handle.id);
}

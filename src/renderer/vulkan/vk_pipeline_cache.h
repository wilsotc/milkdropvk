#pragma once

#include "renderer/vulkan/vk_context.h"

#include <vulkan/vulkan.h>

class VkPipelineCacheWrapper {
public:
    bool initialize(VkContext& context);
    void shutdown(VkContext& context);

    VkPipelineCache handle() const { return cache_; }

private:
    VkPipelineCache cache_ = VK_NULL_HANDLE;
};

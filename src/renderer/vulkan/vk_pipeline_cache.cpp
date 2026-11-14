#include "renderer/vulkan/vk_pipeline_cache.h"

bool VkPipelineCacheWrapper::initialize(VkContext& context) {
    VkPipelineCacheCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;

    return vkCreatePipelineCache(context.device(), &info, nullptr, &cache_) == VK_SUCCESS;
}

void VkPipelineCacheWrapper::shutdown(VkContext& context) {
    if (cache_ != VK_NULL_HANDLE && context.device() != VK_NULL_HANDLE) {
        vkDestroyPipelineCache(context.device(), cache_, nullptr);
        cache_ = VK_NULL_HANDLE;
    }
}

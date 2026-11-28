#pragma once

#include <SDL.h>
#include <vulkan/vulkan.h>

#include <cstdint>

class VkContext {
public:
    bool initialize(SDL_Window* window);
    void shutdown();
    void setHdrRequested(bool enabled) { hdrRequested_ = enabled; }

    VkInstance instance() const { return instance_; }
    bool hdrColorSpacesEnabled() const { return hdrColorSpacesEnabled_; }
    VkPhysicalDevice physicalDevice() const { return physicalDevice_; }
    VkDevice device() const { return device_; }
    VkSurfaceKHR surface() const { return surface_; }
    VkQueue graphicsQueue() const { return graphicsQueue_; }
    VkQueue presentQueue() const { return presentQueue_; }
    std::uint32_t graphicsQueueFamily() const { return graphicsQueueFamily_; }
    std::uint32_t presentQueueFamily() const { return presentQueueFamily_; }

private:
    bool createInstance(SDL_Window* window);
    bool createSurface(SDL_Window* window);
    bool pickPhysicalDevice();
    bool createLogicalDevice();

    VkInstance instance_ = VK_NULL_HANDLE;
    std::uint32_t instanceApiVersion_ = VK_API_VERSION_1_1;
    bool hdrColorSpacesEnabled_ = false;
    bool hdrRequested_ = false;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkQueue presentQueue_ = VK_NULL_HANDLE;
    std::uint32_t graphicsQueueFamily_ = UINT32_MAX;
    std::uint32_t presentQueueFamily_ = UINT32_MAX;
};

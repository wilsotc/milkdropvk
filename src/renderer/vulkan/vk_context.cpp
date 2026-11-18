#include "renderer/vulkan/vk_context.h"
#include <SDL.h>
#include <SDL_vulkan.h>

#include <set>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr const char* kSwapchainExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
}

bool VkContext::initialize(SDL_Window* window) {
    return createInstance(window) &&
           createSurface(window) &&
           pickPhysicalDevice() &&
           createLogicalDevice();
}

void VkContext::shutdown() {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }

    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }

    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }

    physicalDevice_ = VK_NULL_HANDLE;
    hdrColorSpacesEnabled_ = false;
    graphicsQueue_ = VK_NULL_HANDLE;
    presentQueue_ = VK_NULL_HANDLE;
    graphicsQueueFamily_ = UINT32_MAX;
    presentQueueFamily_ = UINT32_MAX;
}

bool VkContext::createInstance(SDL_Window* window) {
    unsigned int count = 0;
    if (SDL_Vulkan_GetInstanceExtensions(window, &count, nullptr) != SDL_TRUE) {
        return false;
    }

    std::vector<const char*> extensions(count);
    if (SDL_Vulkan_GetInstanceExtensions(window, &count, extensions.data()) != SDL_TRUE) {
        return false;
    }

    // VK_EXT_swapchain_colorspace is an INSTANCE extension. Enable it only
    // when the Vulkan loader advertises it, keeping SDR Vulkan compatibility.
    hdrColorSpacesEnabled_ = false;
    std::uint32_t availableCount = 0;
    if (hdrRequested_ &&
        vkEnumerateInstanceExtensionProperties(nullptr, &availableCount, nullptr) == VK_SUCCESS) {
        std::vector<VkExtensionProperties> available(availableCount);
        if (vkEnumerateInstanceExtensionProperties(nullptr, &availableCount, available.data()) == VK_SUCCESS) {
            for (const auto& e : available) {
                if (std::strcmp(e.extensionName, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) == 0) {
                    hdrColorSpacesEnabled_ = true;
                    break;
                }
            }
        }
    }
    bool addedHdrExtension = false;
    if (hdrColorSpacesEnabled_) {
        const bool alreadyPresent = std::any_of(extensions.begin(), extensions.end(),
            [](const char* e) { return std::strcmp(e, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) == 0; });
        if (!alreadyPresent) {
            extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
            addedHdrExtension = true;
        }
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "MilkDropVK";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "MilkDropVK";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_1;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();

    const auto result = vkCreateInstance(&createInfo, nullptr, &instance_);
    if (result != VK_SUCCESS && addedHdrExtension) {
        // Optional HDR extension must not prevent starting in SDR.
        std::cerr << "[hdr] swapchain-colorspace instance extension unavailable at creation; using SDR\n";
        hdrColorSpacesEnabled_ = false;
        extensions.erase(std::remove_if(extensions.begin(), extensions.end(),
            [](const char* e) { return std::strcmp(e, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) == 0; }),
            extensions.end());
        createInfo.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        createInfo.ppEnabledExtensionNames = extensions.data();
        return vkCreateInstance(&createInfo, nullptr, &instance_) == VK_SUCCESS;
    }
    return result == VK_SUCCESS;
}

bool VkContext::createSurface(SDL_Window* window) {
    return SDL_Vulkan_CreateSurface(window, instance_, &surface_) == SDL_TRUE;
}

bool VkContext::pickPhysicalDevice() {
    std::uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance_, &count, nullptr) != VK_SUCCESS || count == 0) {
        return false;
    }

    std::vector<VkPhysicalDevice> devices(count);
    if (vkEnumeratePhysicalDevices(instance_, &count, devices.data()) != VK_SUCCESS) {
        return false;
    }

    for (VkPhysicalDevice candidate : devices) {
        std::uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, nullptr);
        if (queueCount == 0) {
            continue;
        }

        std::vector<VkQueueFamilyProperties> queues(queueCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, queues.data());

        std::uint32_t graphicsIdx = UINT32_MAX;
        std::uint32_t presentIdx = UINT32_MAX;

        for (std::uint32_t i = 0; i < queueCount; ++i) {
            if ((queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                graphicsIdx = i;
            }

            VkBool32 presentSupported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface_, &presentSupported);
            if (presentSupported == VK_TRUE) {
                presentIdx = i;
            }
        }

        std::uint32_t extCount = 0;
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extCount, nullptr);
        std::vector<VkExtensionProperties> extensions(extCount);
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extCount, extensions.data());

        bool hasSwapchain = false;
        for (const auto& ext : extensions) {
            if (std::string(ext.extensionName) == kSwapchainExtension) {
                hasSwapchain = true;
                break;
            }
        }

        if (graphicsIdx != UINT32_MAX && presentIdx != UINT32_MAX && hasSwapchain) {
            physicalDevice_ = candidate;
            graphicsQueueFamily_ = graphicsIdx;
            presentQueueFamily_ = presentIdx;
            return true;
        }
    }

    return false;
}

bool VkContext::createLogicalDevice() {
    std::set<std::uint32_t> uniqueFamilies{graphicsQueueFamily_, presentQueueFamily_};
    float priority = 1.0f;
    std::vector<VkDeviceQueueCreateInfo> queueInfos;
    queueInfos.reserve(uniqueFamilies.size());

    for (std::uint32_t family : uniqueFamilies) {
        VkDeviceQueueCreateInfo queueInfo{};
        queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queueInfo.queueFamilyIndex = family;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        queueInfos.push_back(queueInfo);
    }

    const char* deviceExtensions[] = {kSwapchainExtension};
    VkPhysicalDeviceFeatures features{};

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = static_cast<std::uint32_t>(queueInfos.size());
    createInfo.pQueueCreateInfos = queueInfos.data();
    createInfo.enabledExtensionCount = 1;
    createInfo.ppEnabledExtensionNames = deviceExtensions;
    createInfo.pEnabledFeatures = &features;

    if (vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device_) != VK_SUCCESS) {
        return false;
    }

    vkGetDeviceQueue(device_, graphicsQueueFamily_, 0, &graphicsQueue_);
    vkGetDeviceQueue(device_, presentQueueFamily_, 0, &presentQueue_);
    return true;
}

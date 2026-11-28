#include "renderer/vulkan/vk_context.h"
#include <SDL.h>
#include <SDL_vulkan.h>

#include <algorithm>
#include <cstring>
#include <iostream>
#include <set>
#include <utility>
#include <vector>

namespace {
constexpr const char* kSwapchainExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;

int devicePriority(VkPhysicalDeviceType type) {
    switch (type) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: return 0;
        default: return 1;
    }
}

bool hasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name) {
    return std::any_of(extensions.begin(), extensions.end(), [name](const auto& extension) {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

void logApiVersion(std::uint32_t version) {
    std::cerr << VK_API_VERSION_MAJOR(version) << '.' << VK_API_VERSION_MINOR(version)
              << '.' << VK_API_VERSION_PATCH(version);
}
}

bool VkContext::initialize(SDL_Window* window) {
    if (createInstance(window) && createSurface(window) && pickPhysicalDevice() && createLogicalDevice()) {
        return true;
    }
    shutdown();
    return false;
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

    // Vulkan 1.2 exposes driver details in core. Keep the existing 1.1 baseline.
    instanceApiVersion_ = VK_API_VERSION_1_1;
    const auto enumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    std::uint32_t loaderVersion = 0;
    if (enumerateInstanceVersion && enumerateInstanceVersion(&loaderVersion) == VK_SUCCESS &&
        loaderVersion >= VK_API_VERSION_1_2) {
        instanceApiVersion_ = VK_API_VERSION_1_2;
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "MilkDropVK";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "MilkDropVK";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = instanceApiVersion_;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();

    VkInstance instance = VK_NULL_HANDLE;
    auto result = vkCreateInstance(&createInfo, nullptr, &instance);
    if (result != VK_SUCCESS && addedHdrExtension) {
        // Optional HDR extension must not prevent starting in SDR.
        std::cerr << "[hdr] swapchain-colorspace instance extension unavailable at creation; using SDR\n";
        hdrColorSpacesEnabled_ = false;
        extensions.erase(std::remove_if(extensions.begin(), extensions.end(),
            [](const char* e) { return std::strcmp(e, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) == 0; }),
            extensions.end());
        createInfo.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        createInfo.ppEnabledExtensionNames = extensions.data();
        result = vkCreateInstance(&createInfo, nullptr, &instance);
    }
    if (result != VK_SUCCESS) {
        std::cerr << "[vk] Instance creation failed (VkResult " << result << ")\n";
        return false;
    }
    instance_ = instance;
    return true;
}

bool VkContext::createSurface(SDL_Window* window) {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (SDL_Vulkan_CreateSurface(window, instance_, &surface) != SDL_TRUE) {
        std::cerr << "[vk] Surface creation failed: " << SDL_GetError() << '\n';
        return false;
    }
    surface_ = surface;
    return true;
}

bool VkContext::pickPhysicalDevice() {
    std::vector<VkPhysicalDevice> devices;
    std::uint32_t count = 0;
    VkResult result;
    do {
        result = vkEnumeratePhysicalDevices(instance_, &count, nullptr);
        if (result != VK_SUCCESS || count == 0) {
            break;
        }
        devices.resize(count);
        result = vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    } while (result == VK_INCOMPLETE);
    if (result != VK_SUCCESS || count == 0) {
        std::cerr << "[vk] No Vulkan physical devices available (VkResult " << result << ")\n";
        return false;
    }
    devices.resize(count);

    int bestPriority = -1;
    VkPhysicalDeviceProperties selectedProperties{};
    std::vector<VkExtensionProperties> selectedExtensions;
    for (VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(candidate, &properties);
        const int priority = devicePriority(properties.deviceType);
        if (priority <= bestPriority) {
            continue;
        }

        std::uint32_t extCount = 0;
        std::vector<VkExtensionProperties> extensions;
        do {
            result = vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extCount, nullptr);
            if (result != VK_SUCCESS || extCount == 0) {
                break;
            }
            extensions.resize(extCount);
            result = vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extCount, extensions.data());
        } while (result == VK_INCOMPLETE);
        if (result != VK_SUCCESS) {
            std::cerr << "[vk] Skipping " << properties.deviceName
                      << ": device extension enumeration failed (VkResult " << result << ")\n";
            continue;
        }
        extensions.resize(extCount);
        if (!hasExtension(extensions, kSwapchainExtension)) {
            std::cerr << "[vk] Skipping " << properties.deviceName << ": no " << kSwapchainExtension << '\n';
            continue;
        }

        std::uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(queueCount);
        if (queueCount > 0) {
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, queues.data());
        }

        std::uint32_t graphicsIdx = UINT32_MAX;
        std::uint32_t presentIdx = UINT32_MAX;
        // The blur compute dispatches share the graphics command buffer.
        constexpr VkQueueFlags requiredFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;

        for (std::uint32_t i = 0; i < queueCount; ++i) {
            if (queues[i].queueCount == 0) {
                continue;
            }

            const bool graphicsAndCompute = (queues[i].queueFlags & requiredFlags) == requiredFlags;
            VkBool32 presentSupported = VK_FALSE;
            const bool canPresent =
                vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface_, &presentSupported) == VK_SUCCESS &&
                presentSupported == VK_TRUE;
            if (graphicsAndCompute && canPresent) {
                graphicsIdx = presentIdx = i;
                break;
            }
            if (graphicsAndCompute && graphicsIdx == UINT32_MAX) {
                graphicsIdx = i;
            }
            if (canPresent && presentIdx == UINT32_MAX) {
                presentIdx = i;
            }
        }
        if (graphicsIdx == UINT32_MAX || presentIdx == UINT32_MAX) {
            std::cerr << "[vk] Skipping " << properties.deviceName << ": "
                      << (graphicsIdx == UINT32_MAX ? "no graphics+compute queue" : "no present queue for this surface")
                      << '\n';
            continue;
        }

        std::uint32_t formatCount = 0;
        std::uint32_t modeCount = 0;
        if (vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface_, &formatCount, nullptr) != VK_SUCCESS ||
            formatCount == 0 ||
            vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface_, &modeCount, nullptr) != VK_SUCCESS ||
            modeCount == 0) {
            std::cerr << "[vk] Skipping " << properties.deviceName << ": no usable surface formats or present modes\n";
            continue;
        }

        bestPriority = priority;
        physicalDevice_ = candidate;
        graphicsQueueFamily_ = graphicsIdx;
        presentQueueFamily_ = presentIdx;
        selectedProperties = properties;
        selectedExtensions = std::move(extensions);
    }

    if (physicalDevice_ == VK_NULL_HANDLE) {
        std::cerr << "[vk] No device supports graphics, compute and presentation for this window\n";
        return false;
    }
    if (selectedProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
        std::cerr << "[vk] Warning: using software Vulkan (no suitable hardware GPU)\n";
    }
    std::cerr << "[vk] Selected GPU: " << selectedProperties.deviceName << '\n';

    const auto deviceApiVersion = std::min(instanceApiVersion_, selectedProperties.apiVersion);
    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    if (deviceApiVersion >= VK_API_VERSION_1_2 ||
        (deviceApiVersion >= VK_API_VERSION_1_1 &&
         hasExtension(selectedExtensions, VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME))) {
        VkPhysicalDeviceProperties2 properties{};
        properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        properties.pNext = &driver;
        vkGetPhysicalDeviceProperties2(physicalDevice_, &properties);
    }
    std::cerr << "[vk] Driver: ";
    if (driver.driverName[0] != '\0') {
        std::cerr << driver.driverName << " (" << driver.driverInfo << "), ";
    }
    std::cerr << "raw version " << selectedProperties.driverVersion << '\n';
    std::cerr << "[vk] Vulkan API: GPU ";
    logApiVersion(selectedProperties.apiVersion);
    std::cerr << ", application ";
    logApiVersion(instanceApiVersion_);
    std::cerr << '\n';
    std::cerr << "[vk] Queue families: graphics+compute " << graphicsQueueFamily_
              << ", present " << presentQueueFamily_ << '\n';

    std::sort(selectedExtensions.begin(), selectedExtensions.end(), [](const auto& a, const auto& b) {
        return std::strcmp(a.extensionName, b.extensionName) < 0;
    });
    std::cerr << "[vk] Supported device extensions (" << selectedExtensions.size() << "): ";
    for (std::size_t i = 0; i < selectedExtensions.size(); ++i) {
        std::cerr << (i == 0 ? "" : ", ") << selectedExtensions[i].extensionName;
    }
    std::cerr << '\n';
    return true;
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

    VkDevice device = VK_NULL_HANDLE;
    const auto result = vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device);
    if (result != VK_SUCCESS) {
        std::cerr << "[vk] Logical device creation failed (VkResult " << result << ")\n";
        return false;
    }

    device_ = device;
    vkGetDeviceQueue(device_, graphicsQueueFamily_, 0, &graphicsQueue_);
    vkGetDeviceQueue(device_, presentQueueFamily_, 0, &presentQueue_);
    return true;
}

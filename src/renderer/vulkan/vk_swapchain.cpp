#include "renderer/vulkan/vk_swapchain.h"

#include <algorithm>
#include <iostream>
#include <vector>

namespace {

struct SurfaceChoice {
    VkSurfaceFormatKHR surface{};
    hdr_present::Mode mode = hdr_present::Mode::SdrUnorm;
};

SurfaceChoice chooseSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats,
                                  bool hdrRequested) {
    // Never attempt HDR unless the loader enabled VK_EXT_swapchain_colorspace
    // AND the window/compositor explicitly advertises the format/color space.
    if (hdrRequested) {
        // Prefer unclipped FP16 scRGB when supported (linear RGB, 80 nits/unit).
        for (const auto& fmt : formats) {
            if (fmt.format == VK_FORMAT_R16G16B16A16_SFLOAT &&
                fmt.colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT)
                return {fmt, hdr_present::Mode::ScRgbLinear};
        }
        // HDR10 uses PQ transfer and Rec.2020 primaries, not raw sRGB.
        for (const auto& fmt : formats) {
            if ((fmt.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
                 fmt.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32) &&
                fmt.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT)
                return {fmt, hdr_present::Mode::Hdr10Pq};
        }
    }

    if (formats.empty()) return {};

    if (formats.size() == 1 && formats[0].format == VK_FORMAT_UNDEFINED &&
        formats[0].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
        VkSurfaceFormatKHR preferred{};
        preferred.format = VK_FORMAT_B8G8R8A8_UNORM;
        preferred.colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        return {preferred, hdr_present::Mode::SdrUnorm};
    }

    for (const auto& fmt : formats) {
        if (fmt.format == VK_FORMAT_B8G8R8A8_UNORM &&
            fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            return {fmt, hdr_present::Mode::SdrUnorm};
        }
    }
    for (const auto& fmt : formats) {
        if (fmt.format == VK_FORMAT_R8G8B8A8_UNORM &&
            fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            return {fmt, hdr_present::Mode::SdrUnorm};
    }
    for (const auto& fmt : formats) {
        if ((fmt.format == VK_FORMAT_B8G8R8A8_SRGB ||
             fmt.format == VK_FORMAT_R8G8B8A8_SRGB) &&
            fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            return {fmt, hdr_present::Mode::SdrSrgb};
    }
    for (const auto& fmt : formats) {
        if (fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
            (fmt.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
             fmt.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32))
            return {fmt, hdr_present::Mode::SdrUnorm};
    }
    // Never send SDR-coded pixels to an arbitrary HDR-only color space.
    return {};

}

VkPresentModeKHR choosePresentMode(const std::vector<VkPresentModeKHR>& modes) {
    for (const auto& mode : modes) {
        if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
            return mode;
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

VkExtent2D chooseExtent(const VkSurfaceCapabilitiesKHR& caps,
                        std::uint32_t requestedWidth,
                        std::uint32_t requestedHeight) {
    if (caps.currentExtent.width != UINT32_MAX) {
        return caps.currentExtent;
    }

    VkExtent2D extent{};
    extent.width = std::clamp(requestedWidth, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(requestedHeight, caps.minImageExtent.height, caps.maxImageExtent.height);
    return extent;
}

} // namespace

bool VkSwapchain::initialize(VkContext& context, std::uint32_t width, std::uint32_t height) {
    return create(context, width, height);
}

bool VkSwapchain::recreate(VkContext& context, std::uint32_t width, std::uint32_t height) {
    destroy(context);
    return create(context, width, height);
}

void VkSwapchain::shutdown(VkContext& context) {
    destroy(context);
}

bool VkSwapchain::create(VkContext& context, std::uint32_t width, std::uint32_t height) {
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(context.physicalDevice(), context.surface(), &caps) != VK_SUCCESS) {
        return false;
    }

    std::uint32_t formatCount = 0;
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(context.physicalDevice(), context.surface(), &formatCount, nullptr) != VK_SUCCESS) {
        return false;
    }

    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    if (formatCount > 0) {
        if (vkGetPhysicalDeviceSurfaceFormatsKHR(context.physicalDevice(), context.surface(), &formatCount, formats.data()) != VK_SUCCESS) {
            return false;
        }
    }

    std::uint32_t presentCount = 0;
    if (vkGetPhysicalDeviceSurfacePresentModesKHR(context.physicalDevice(), context.surface(), &presentCount, nullptr) != VK_SUCCESS) {
        return false;
    }

    std::vector<VkPresentModeKHR> modes(presentCount);
    if (presentCount > 0) {
        if (vkGetPhysicalDeviceSurfacePresentModesKHR(context.physicalDevice(), context.surface(), &presentCount, modes.data()) != VK_SUCCESS) {
            return false;
        }
    }

    SurfaceChoice selected = chooseSurfaceFormat(
        formats, hdrRequested_ && context.hdrColorSpacesEnabled());
    if (selected.mode == hdr_present::Mode::ScRgbLinear ||
        selected.mode == hdr_present::Mode::Hdr10Pq) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(context.physicalDevice(),
                                            selected.surface.format, &properties);
        if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) == 0) {
            std::cerr << "[hdr] advertised HDR surface format is not a color attachment; using SDR\n";
            selected = chooseSurfaceFormat(formats, false);
        }
    }
    if (selected.surface.format == VK_FORMAT_UNDEFINED) {
        std::cerr << "[hdr] no supported presentation format/color space\n";
        return false;
    }
    const VkPresentModeKHR presentMode = choosePresentMode(modes);
    extent_ = chooseExtent(caps, width, height);

    if (extent_.width == 0 || extent_.height == 0) {
        return false;
    }

    std::uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0) {
        imageCount = std::min(imageCount, caps.maxImageCount);
    }

    const std::uint32_t queueFamilies[] = {
        context.graphicsQueueFamily(),
        context.presentQueueFamily()
    };

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = context.surface();
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = selected.surface.format;
    createInfo.imageColorSpace = selected.surface.colorSpace;
    createInfo.imageExtent = extent_;
    createInfo.imageArrayLayers = 1;
    // Optional presentation readback requires TRANSFER_SRC. Never request an
    // unsupported swapchain usage; normal rendering works without it.
    transferSourceSupported_ = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    createInfo.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        (transferSourceSupported_ ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : VkImageUsageFlags{0});

    if (context.graphicsQueueFamily() != context.presentQueueFamily()) {
        createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        createInfo.queueFamilyIndexCount = 2;
        createInfo.pQueueFamilyIndices = queueFamilies;
    } else {
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }

    createInfo.preTransform = caps.currentTransform;
    createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    createInfo.presentMode = presentMode;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    VkResult result = vkCreateSwapchainKHR(context.device(), &createInfo, nullptr, &swapchain_);
    if (result != VK_SUCCESS &&
        (selected.mode == hdr_present::Mode::ScRgbLinear ||
         selected.mode == hdr_present::Mode::Hdr10Pq)) {
        // Some drivers advertise a surface mode they cannot create. A failed
        // optional HDR request must not break the original SDR visualizer.
        std::cerr << "[hdr] HDR swapchain creation failed (" << result
                  << "); retrying SDR\n";
        selected = chooseSurfaceFormat(formats, false);
        if (selected.surface.format == VK_FORMAT_UNDEFINED) return false;
        createInfo.imageFormat = selected.surface.format;
        createInfo.imageColorSpace = selected.surface.colorSpace;
        result = vkCreateSwapchainKHR(context.device(), &createInfo, nullptr, &swapchain_);
    }
    if (result != VK_SUCCESS) return false;

    imageFormat_ = selected.surface.format;
    presentationColorMode_ = selected.mode;
    if (hdrRequested_) {
        const char* label = presentationColorMode_ == hdr_present::Mode::ScRgbLinear
            ? "scRGB linear FP16" : (presentationColorMode_ == hdr_present::Mode::Hdr10Pq
            ? "HDR10 BT.2020 PQ" : "SDR fallback (no compatible HDR surface)");
        std::cerr << "[hdr] presentation: " << label << "\n";
    }

    std::uint32_t actualCount = 0;
    if (vkGetSwapchainImagesKHR(context.device(), swapchain_, &actualCount, nullptr) != VK_SUCCESS || actualCount == 0) {
        destroy(context);
        return false;
    }

    images_.resize(actualCount);
    if (vkGetSwapchainImagesKHR(context.device(), swapchain_, &actualCount, images_.data()) != VK_SUCCESS) {
        destroy(context);
        return false;
    }

    imageViews_.resize(images_.size(), VK_NULL_HANDLE);
    for (std::size_t i = 0; i < images_.size(); ++i) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = images_[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = imageFormat_;
        viewInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        if (vkCreateImageView(context.device(), &viewInfo, nullptr, &imageViews_[i]) != VK_SUCCESS) {
            destroy(context);
            return false;
        }
    }

    return true;
}

void VkSwapchain::destroy(VkContext& context) {
    if (context.device() == VK_NULL_HANDLE) {
        imageViews_.clear();
        images_.clear();
        swapchain_ = VK_NULL_HANDLE;
        transferSourceSupported_ = false;
        presentationColorMode_ = hdr_present::Mode::SdrUnorm;
        extent_ = {};
        return;
    }

    for (auto view : imageViews_) {
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(context.device(), view, nullptr);
        }
    }
    imageViews_.clear();
    images_.clear();

    if (swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(context.device(), swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }

    extent_ = {};
    transferSourceSupported_ = false;
    presentationColorMode_ = hdr_present::Mode::SdrUnorm;
}

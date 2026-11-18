#pragma once

#include "renderer/vulkan/vk_context.h"
#include "renderer/vulkan/hdr_present_math.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

class VkSwapchain {
public:
    bool initialize(VkContext& context, std::uint32_t width, std::uint32_t height);
    bool recreate(VkContext& context, std::uint32_t width, std::uint32_t height);
    void shutdown(VkContext& context);

    VkSwapchainKHR swapchain() const { return swapchain_; }
    VkFormat imageFormat() const { return imageFormat_; }
    hdr_present::Mode presentationColorMode() const { return presentationColorMode_; }
    void setHdrRequested(bool hdr) { hdrRequested_ = hdr; }
    bool supportsTransferSource() const { return transferSourceSupported_; }
    VkExtent2D extent() const { return extent_; }

    const std::vector<VkImage>& images() const { return images_; }
    const std::vector<VkImageView>& imageViews() const { return imageViews_; }

    std::uint32_t imageCount() const { return static_cast<std::uint32_t>(images_.size()); }
    bool empty() const { return images_.empty(); }

private:
    bool create(VkContext& context, std::uint32_t width, std::uint32_t height);
    void destroy(VkContext& context);

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat imageFormat_ = VK_FORMAT_B8G8R8A8_UNORM;
    bool transferSourceSupported_ = false;
    bool hdrRequested_ = false;
    hdr_present::Mode presentationColorMode_ = hdr_present::Mode::SdrUnorm;
    VkExtent2D extent_{};
    std::vector<VkImage> images_;
    std::vector<VkImageView> imageViews_;
};

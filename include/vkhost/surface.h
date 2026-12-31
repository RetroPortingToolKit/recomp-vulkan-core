// SPDX-License-Identifier: MIT
#pragma once
#include <vulkan/vulkan_core.h>
#include <stdlib.h>

// Header-only for renderers that already load Vulkan. No device, surface or
// image ownership transfers here. The caller chooses the presentation mode.
typedef enum VkhostBlitFormat {
    VKHOST_SDR8,         // first BGRA8/RGBA8 UNORM in the nonlinear sRGB space
    VKHOST_PREFER_BGRA8  // prefer BGRA8 UNORM/sRGB, otherwise first usable format
} VkhostBlitFormat;

static inline uint32_t vkhost_clamp_extent(uint32_t value, uint32_t low, uint32_t high) {
    return value < low ? low : (value > high ? high : value);
}

// Supply surface, desired imageExtent, minImageCount, imageUsage and presentMode
// in a zero-initialized create info. VK_NOT_READY means a zero-sized drawable.
// Only use the resulting info on VK_SUCCESS.
static inline VkResult vkhost_plan_blit_swapchain(
    VkPhysicalDevice gpu, const VkSurfaceCapabilitiesKHR *caps,
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR formats,
    PFN_vkGetPhysicalDeviceFormatProperties properties,
    VkhostBlitFormat policy, VkSwapchainCreateInfoKHR *info) {
    VkExtent2D size = caps->currentExtent;
    if (size.width == UINT32_MAX) {
        size = info->imageExtent;
        if (!size.width || !size.height) return VK_NOT_READY;
        size.width = vkhost_clamp_extent(size.width, caps->minImageExtent.width, caps->maxImageExtent.width);
        size.height = vkhost_clamp_extent(size.height, caps->minImageExtent.height, caps->maxImageExtent.height);
    }
    info->imageExtent = size;
    if (!size.width || !size.height) return VK_NOT_READY;
    info->imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if ((caps->supportedUsageFlags & info->imageUsage) != info->imageUsage ||
        !(caps->supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;

    VkFormatFeatureFlags required = VK_FORMAT_FEATURE_BLIT_DST_BIT;
    if (info->imageUsage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
        required |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;

    // A resize or display change can alter the count between queries.
    VkSurfaceFormatKHR *list = NULL;
    uint32_t count = 0;
    VkResult result;
    do {
        free(list);
        result = formats(gpu, info->surface, &count, NULL);
        if (result != VK_SUCCESS) return result;
        if (!count) return VK_ERROR_FORMAT_NOT_SUPPORTED;
        list = (VkSurfaceFormatKHR *)calloc(count, sizeof(*list));
        if (!list) return VK_ERROR_OUT_OF_HOST_MEMORY;
        result = formats(gpu, info->surface, &count, list);
    } while (result == VK_INCOMPLETE);
    if (result != VK_SUCCESS) {
        free(list);
        return result;
    }

    uint32_t best = count;
    for (uint32_t i = 0; i < count; ++i) {
        const VkSurfaceFormatKHR f = list[i];
        const int srgb = f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        const int bgra = f.format == VK_FORMAT_B8G8R8A8_UNORM;
        if (policy == VKHOST_SDR8 && (!srgb || (!bgra && f.format != VK_FORMAT_R8G8B8A8_UNORM)))
            continue;
        VkFormatProperties features;
        properties(gpu, f.format, &features);
        if ((features.optimalTilingFeatures & required) != required) continue;
        if (best == count) best = i;
        if (policy == VKHOST_SDR8 || (bgra && srgb)) {
            best = i;
            break;
        }
    }
    if (best == count) {
        free(list);
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    info->imageFormat = list[best].format;
    info->imageColorSpace = list[best].colorSpace;
    free(list);

    info->sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    if (info->minImageCount < caps->minImageCount) info->minImageCount = caps->minImageCount;
    if (caps->maxImageCount && info->minImageCount > caps->maxImageCount)
        info->minImageCount = caps->maxImageCount;
    info->imageArrayLayers = 1;
    info->imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info->preTransform = caps->currentTransform;
    info->compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info->clipped = VK_TRUE;
    return VK_SUCCESS;
}

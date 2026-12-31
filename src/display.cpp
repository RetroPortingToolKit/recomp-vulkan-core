// SPDX-License-Identifier: MIT
#include "vkhost/device.hpp"
#include "vkhost/surface.h"
namespace vkhost {
bool make_fifo(const Calls& vk, VkPhysicalDevice physical, VkDevice device, VkSurfaceKHR surface,
               VkExtent2D size, uint32_t minimum, VkSwapchainKHR& chain, VkExtent2D& extent, std::vector<VkImage>& images) {
    if (chain) throw Error("release the old swapchain before resizing");
    VkSurfaceCapabilitiesKHR caps{};
    check(vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    VkSwapchainCreateInfoKHR info{};
    info.surface = surface;
    info.imageExtent = size;
    info.minImageCount = minimum;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    const auto result = vkhost_plan_blit_swapchain(physical, &caps, vk.vkGetPhysicalDeviceSurfaceFormatsKHR,
                                                  vk.vkGetPhysicalDeviceFormatProperties, VKHOST_SDR8, &info);
    extent = info.imageExtent;
    if (result == VK_NOT_READY) return false;
    if (result == VK_ERROR_FORMAT_NOT_SUPPORTED)
        throw Unsupported("the window has no opaque 8-bit surface that can be copied to");
    check(result, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    check(vk.vkCreateSwapchainKHR(device, &info, nullptr, &chain), "vkCreateSwapchainKHR");
    uint32_t n = 0;
    check(vk.vkGetSwapchainImagesKHR(device, chain, &n, nullptr), "vkGetSwapchainImagesKHR");
    images.resize(n);
    check(vk.vkGetSwapchainImagesKHR(device, chain, &n, images.data()), "vkGetSwapchainImagesKHR");
    images.resize(n);
    return true;
}
Display::Display(const Dispatch& context, VkSurfaceKHR s) : api(context), surface(s) {
    if (!s || !api.vkDestroySurfaceKHR) throw Unavailable("Vulkan window surface unavailable");
}
Display::~Display() {
    release();
    if (acquired) api.vkDestroyFence(api.device, acquired, nullptr);
    api.vkDestroySurfaceKHR(api.instance, surface, nullptr);
}
bool Display::supports(VkPhysicalDevice gpu, uint32_t family) const {
    VkBool32 yes = VK_FALSE;
    return api.vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, surface, &yes) == VK_SUCCESS && yes;
}
void Display::release() {
    if (!chain) return;
    api.vkDeviceWaitIdle(api.device);
    api.vkDestroySwapchainKHR(api.device, chain, nullptr);
    chain = VK_NULL_HANDLE;
    images.clear();
}
bool Display::resize(uint32_t width, uint32_t height, uint32_t minimum) {
    release();
    if (!api.device || !physical || !api.vkCreateSwapchainKHR) throw Error("no presentation device");
    if (!make_fifo(api, physical, api.device, surface, {width, height}, minimum, chain, extent, images)) return false;
    if (!acquired) {
        VkFenceCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        check(api.vkCreateFence(api.device, &info, nullptr, &acquired), "vkCreateFence");
    }
    return true;
}
VkResult Display::acquire(uint32_t& index, uint64_t timeout) {
    if (!chain) throw Error("cannot acquire without a swapchain");
    const auto result = api.vkAcquireNextImageKHR(api.device, chain, timeout, VK_NULL_HANDLE, acquired, &index);
    if (result == VK_TIMEOUT || result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_NOT_READY) return result;
    if (result != VK_SUBOPTIMAL_KHR) check(result, "vkAcquireNextImageKHR");
    check(api.vkWaitForFences(api.device, 1, &acquired, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    check(api.vkResetFences(api.device, 1, &acquired), "vkResetFences");
    return result;
}
bool Display::flip(VkQueue queue, uint32_t index) {
    VkPresentInfoKHR info{}; info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.swapchainCount = 1; info.pSwapchains = &chain; info.pImageIndices = &index;
    const auto result = api.vkQueuePresentKHR(queue, &info);
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR) return false;
    check(result, "vkQueuePresentKHR");
    return true;
}
}

// SPDX-License-Identifier: MIT
// Explicit Vulkan dispatch. Vulkan 1.2 renderers can select their adapter at
// first use. Device and Recorder use 1.3 dynamic rendering and synchronization2.
#pragma once
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
namespace vkhost {
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct Unavailable : Error { using Error::Error; };
struct Unsupported : Error { using Error::Error; };
struct Lost : Error { using Error::Error; };          // the device is gone
const char* result_name(VkResult result);
void check(VkResult result, const char* call);

#define VKHOST_INSTANCE_CALLS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2) \
    X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceImageFormatProperties) X(vkGetPhysicalDeviceFormatProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr)
#define VKHOST_DEVICE_CALLS(X) \
    X(vkDestroyDevice) X(vkDeviceWaitIdle) X(vkGetDeviceQueue) X(vkQueueWaitIdle) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkCreateSampler) X(vkDestroySampler) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkWaitSemaphores) X(vkGetSemaphoreCounterValue) \
    X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) X(vkCreatePipelineCache) X(vkDestroyPipelineCache) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkResetQueryPool) X(vkGetQueryPoolResults) X(vkCmdBeginQuery) X(vkCmdEndQuery) \
    X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyImage) X(vkCmdBlitImage) X(vkCmdClearColorImage) \
    X(vkCmdClearAttachments) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) \
    X(vkCmdBindVertexBuffers) X(vkCmdBindIndexBuffer) X(vkCmdDraw) X(vkCmdDrawIndexed) X(vkCmdSetViewport) X(vkCmdSetScissor) \
    X(vkCmdSetLineWidth) X(vkCmdSetDepthBias) X(vkCmdSetBlendConstants) X(vkCmdSetDepthBounds) \
    X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) X(vkCmdSetStencilReference)
#define VKHOST_DYNAMIC_CALLS(X) \
    X(vkQueueSubmit2) X(vkCmdPipelineBarrier2) X(vkCmdBeginRendering) X(vkCmdEndRendering) \
    X(vkCmdSetDepthBiasEnable) X(vkCmdSetStencilTestEnable) X(vkCmdSetStencilOp) \
    X(vkCmdSetDepthTestEnable) X(vkCmdSetDepthWriteEnable) X(vkCmdSetDepthCompareOp) X(vkCmdSetDepthBoundsTestEnable) \
    X(vkCmdSetCullMode) X(vkCmdSetFrontFace)
#define VKHOST_WINDOW_INSTANCE_CALLS(X) \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR)
#define VKHOST_WINDOW_DEVICE_CALLS(X) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)
#define VKHOST_RENDER_PASS_CALLS(X) \
    X(vkUnmapMemory) X(vkGetBufferDeviceAddress) X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) \
    X(vkGetPipelineCacheData) X(vkCreateComputePipelines) X(vkCmdDispatch) X(vkCmdPipelineBarrier) X(vkCmdFillBuffer) X(vkCmdCopyBuffer) \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkQueueSubmit) X(vkCmdResolveImage) X(vkCmdResetQueryPool)
struct Calls {
#define X(name) PFN_##name name = nullptr;
    VKHOST_INSTANCE_CALLS(X) VKHOST_DYNAMIC_CALLS(X) VKHOST_DEVICE_CALLS(X) VKHOST_RENDER_PASS_CALLS(X) VKHOST_WINDOW_INSTANCE_CALLS(X) VKHOST_WINDOW_DEVICE_CALLS(X)
    X(vkCmdSetDepthBias2EXT) X(vkCreateDebugUtilsMessengerEXT) X(vkDestroyDebugUtilsMessengerEXT)
#undef X
};

// Loader lifetime must cover all calls through the tables it populates.
class Loader {
public:
    explicit Loader(uint32_t version);
    ~Loader();
    Loader(const Loader&) = delete;
    Loader& operator=(const Loader&) = delete;
    VkInstance instance(const std::vector<const char*>& extensions, const std::vector<const char*>& layers,
                        const char* application = nullptr) const;
    void bind(Calls&, VkInstance, bool surface, bool validation) const;
    PFN_vkEnumerateInstanceLayerProperties layers = nullptr;
private:
    struct System;
    std::unique_ptr<System> system_;
    PFN_vkGetInstanceProcAddr get = nullptr;
    PFN_vkCreateInstance create = nullptr;
    uint32_t version_;
};

// A renderer using render passes and its own command stream can inspect each
// adapter against the first draw before opening a single graphics queue.
class Dispatch : public Calls {
public:
    Dispatch();
    ~Dispatch();
    void open(const char* application, const std::vector<const char*>& extensions, bool window);
    void start(VkPhysicalDevice, uint32_t family, const VkPhysicalDeviceFeatures2& features);
    VkInstance instance{};
    std::vector<VkPhysicalDevice> devices;
    VkDevice device{};
private:
    Loader loader_;
    bool window_ = false;
};

// Both presenters use the same SDR format selection and FIFO swapchain.
// A zero-sized surface returns false. The caller owns the returned chain.
bool make_fifo(const Calls&, VkPhysicalDevice, VkDevice, VkSurfaceKHR, VkExtent2D desired,
               uint32_t minimum, VkSwapchainKHR&, VkExtent2D&, std::vector<VkImage>&);

// For callers presenting from the recording thread. The surface is owned
// here. Destroy this object before Dispatch. Release any workers before resize.
class Display {
public:
    Display(const Dispatch&, VkSurfaceKHR);
    ~Display();
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;
    bool supports(VkPhysicalDevice, uint32_t family) const;
    void release();
    bool resize(uint32_t width, uint32_t height, uint32_t minimum);
    VkResult acquire(uint32_t& index, uint64_t timeout);
    bool flip(VkQueue, uint32_t index);
    const Dispatch& api;
    VkPhysicalDevice physical{};
    VkSwapchainKHR chain{};
    VkExtent2D extent{};
    std::vector<VkImage> images;
private:
    VkSurfaceKHR surface{};
    VkFence acquired{};
};

// What a renderer can ask for, by the specification's own names: features, the
// properties that say whether shaders may rely on a float mode, and extensions.
struct Options {
    std::vector<const char*> required, wanted;        // see Features in device.cpp
    int index = -1;                                   // of the physical device; -1: the best that has all required
    bool validation = false;                          // messages of warnings and errors go to stderr and are counted
    std::vector<const char*> instance_extensions;     // for `surface`
    std::function<VkSurfaceKHR(VkInstance)> surface;  // also asks for a queue that can present to it
};
struct Memory { VkDeviceMemory handle = VK_NULL_HANDLE; VkDeviceSize at = 0, size = 0; uint8_t* data = nullptr; uint32_t block = 0; };
struct Buffer { VkBuffer handle = VK_NULL_HANDLE; Memory memory; VkDeviceSize size = 0; uint8_t* data = nullptr; };
struct Image {
    VkImage handle = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; Memory memory;
    VkFormat format = VK_FORMAT_UNDEFINED; VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkExtent3D extent{}; uint32_t levels = 1, layers = 1;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;      // after everything recorded so far
};
struct ImageShape {
    VkFormat format; VkExtent3D extent; VkImageUsageFlags usage; VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    uint32_t levels = 1, layers = 1; VkImageType type = VK_IMAGE_TYPE_2D; bool cube = false;
};
enum class Use : uint8_t { device, upload, readback };

class Device {
public:
    explicit Device(const Options& options);
    ~Device();
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    bool has(const char* name) const;                 // of `required` and `wanted`
    bool supports(VkFormat format, VkFormatFeatureFlags features) const;
    std::string name() const { return properties.deviceName; }
    Buffer buffer(VkDeviceSize size, VkBufferUsageFlags usage, Use use);
    Image image(const ImageShape& shape);             // with a view of all of it when it can have one
    void destroy(Buffer& buffer);
    void destroy(Image& image);
    // Queue calls of several threads take turns.
    void submit(VkQueue queue, const VkSubmitInfo2& info, VkFence fence);
    VkResult present(VkQueue queue, const VkPresentInfoKHR& info);
    void idle(VkQueue queue);
    static unsigned count();                          // physical devices of this machine
    static unsigned validation_messages();

    Calls vk;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice handle = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkQueue queue = VK_NULL_HANDLE, present_queue = VK_NULL_HANDLE;      // the same one where there is only one
    VkPhysicalDeviceProperties properties{};
private:
    struct Block { VkDeviceMemory handle; VkDeviceSize size; uint8_t* data; uint32_t type; bool linear; std::vector<std::pair<VkDeviceSize, VkDeviceSize>> free; };
    Memory allocate(const VkMemoryRequirements& needs, Use use, bool linear);
    void release(Memory& memory);
    uint32_t memory_type(uint32_t allowed, Use use) const;
    void close();
    std::unique_ptr<class Loader> library_;
    std::vector<std::string> names_;
    VkPhysicalDeviceMemoryProperties memory_{};
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    std::mutex allocating_, submitting_;
    std::vector<Block> blocks_;
};

// Commands in the order they are recorded, by one thread. Work is numbered: a
// serial is done when the queue has passed the submission that carries it.
class Recorder {
public:
    explicit Recorder(Device& device);
    ~Recorder();
    VkCommandBuffer commands();                       // begins a submission where none is open
    uint64_t submit();                                // what is recorded; the serial that will tell it is done
    void wait(uint64_t serial);
    uint64_t done();
    uint64_t open_serial() const { return next_; }    // the one commands recorded now will have
    void later(std::function<void()> free);           // once everything recorded so far is done
    void transition(Image& image, VkImageLayout layout, bool discard = false);
    void to_host();                                   // copies made before are readable once their serial is done
    // Memory for data the commands recorded next read; it lives until they are done.
    struct Upload { VkBuffer buffer; VkDeviceSize at; uint8_t* data; };
    Upload upload(VkDeviceSize size, VkDeviceSize align);
    VkDescriptorSet descriptors(VkDescriptorSetLayout layout);
    VkSemaphore timeline = VK_NULL_HANDLE;
private:
    struct Chunk { Buffer buffer; VkDeviceSize used = 0; };
    struct Submission { uint64_t serial = 0; VkCommandPool pool{}; VkCommandBuffer commands{}; std::vector<Chunk> chunks; std::vector<VkDescriptorPool> pools; std::vector<std::function<void()>> frees; };
    void collect();
    Device& device_;
    uint64_t next_ = 1, seen_ = 0;
    std::unique_ptr<Submission> open_;
    std::deque<std::unique_ptr<Submission>> running_;
    std::vector<std::unique_ptr<Submission>> idle_;
    std::vector<Chunk> chunks_; std::vector<VkDescriptorPool> pools_;
};
// Writes an 8-bit image; `bgra` pixels are B, G, R, A in memory. Alpha is left out.
void write_png(const std::string& path, const uint8_t* bgra, uint32_t width, uint32_t height, size_t pitch);
}

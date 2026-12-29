#include "vkhost/device.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace vkhost {
namespace {
std::atomic<unsigned> messages;
VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    // Bounded: the first ones tell what is wrong.
    if (messages.fetch_add(1) < 40) std::fprintf(stderr, "validation %s: %s\n", severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error" : "warning", data->pMessage);
    return VK_FALSE;
}
template<class T> T made(VkStructureType type) { T t{}; t.sType = type; return t; }

// Every feature a renderer may name. The structures of an extension the device
// lacks stay out of the chain, so their features read as absent.
struct Features {
    VkPhysicalDeviceFeatures2 all = made<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    VkPhysicalDeviceVulkan12Features v12 = made<VkPhysicalDeviceVulkan12Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES);
    VkPhysicalDeviceVulkan13Features v13 = made<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
    VkPhysicalDeviceCustomBorderColorFeaturesEXT border = made<VkPhysicalDeviceCustomBorderColorFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT);
    VkPhysicalDeviceBorderColorSwizzleFeaturesEXT border_swizzle = made<VkPhysicalDeviceBorderColorSwizzleFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BORDER_COLOR_SWIZZLE_FEATURES_EXT);
    VkPhysicalDeviceLineRasterizationFeaturesEXT lines = made<VkPhysicalDeviceLineRasterizationFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT);
    VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT cubes = made<VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NON_SEAMLESS_CUBE_MAP_FEATURES_EXT);
    VkPhysicalDeviceDepthBiasControlFeaturesEXT bias = made<VkPhysicalDeviceDepthBiasControlFeaturesEXT>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_BIAS_CONTROL_FEATURES_EXT);
    std::vector<const char*> extensions;
    explicit Features(const std::vector<std::string>& available) {
        void** tail = &all.pNext;
        const auto chain = [&](auto& s) { *tail = &s; tail = &s.pNext; };
        chain(v12); chain(v13);
        const auto optional = [&](const char* name, auto& s) {
            if (std::find(available.begin(), available.end(), name) == available.end()) return;
            chain(s); extensions.push_back(name);
        };
        optional(VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME, border); optional(VK_EXT_BORDER_COLOR_SWIZZLE_EXTENSION_NAME, border_swizzle);
        optional(VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME, lines); optional(VK_EXT_NON_SEAMLESS_CUBE_MAP_EXTENSION_NAME, cubes);
        optional(VK_EXT_DEPTH_BIAS_CONTROL_EXTENSION_NAME, bias);
    }
    VkBool32* find(const std::string& name) {
#define X(where, field) if (name == #field) return &where.field;
        X(all.features, logicOp) X(all.features, independentBlend) X(all.features, depthBounds) X(all.features, depthClamp) X(all.features, depthBiasClamp)
        X(all.features, fillModeNonSolid) X(all.features, wideLines) X(all.features, largePoints) X(all.features, samplerAnisotropy)
        X(all.features, textureCompressionBC) X(all.features, occlusionQueryPrecise) X(all.features, dualSrcBlend) X(all.features, multiViewport)
        X(v12, timelineSemaphore) X(v12, hostQueryReset) X(v12, samplerMirrorClampToEdge) X(v12, scalarBlockLayout) X(v12, descriptorIndexing)
        X(v13, dynamicRendering) X(v13, synchronization2) X(v13, maintenance4)
        X(border, customBorderColors) X(border, customBorderColorWithoutFormat) X(border_swizzle, borderColorSwizzle) X(border_swizzle, borderColorSwizzleFromImage)
        X(lines, rectangularLines) X(lines, bresenhamLines) X(lines, smoothLines) X(cubes, nonSeamlessCubeMap)
        X(bias, depthBiasControl) X(bias, leastRepresentableValueForceUnormRepresentation) X(bias, floatRepresentation) X(bias, depthBiasExact)
#undef X
        return nullptr;
    }
};
// Properties that are asked for like features but need no enabling.
bool property(const VkPhysicalDeviceVulkan12Properties& p, const std::string& name, bool& value) {
#define X(field) if (name == #field) { value = p.field; return true; }
    X(shaderSignedZeroInfNanPreserveFloat32) X(shaderDenormFlushToZeroFloat32) X(shaderDenormPreserveFloat32) X(shaderRoundingModeRTEFloat32) X(shaderRoundingModeRTZFloat32)
#undef X
    return false;
}
}
const char* result_name(VkResult r) {
    switch (r) {
#define X(name) case name: return #name;
    X(VK_SUCCESS) X(VK_NOT_READY) X(VK_TIMEOUT) X(VK_INCOMPLETE) X(VK_SUBOPTIMAL_KHR) X(VK_ERROR_OUT_OF_HOST_MEMORY) X(VK_ERROR_OUT_OF_DEVICE_MEMORY)
    X(VK_ERROR_INITIALIZATION_FAILED) X(VK_ERROR_DEVICE_LOST) X(VK_ERROR_MEMORY_MAP_FAILED) X(VK_ERROR_LAYER_NOT_PRESENT) X(VK_ERROR_EXTENSION_NOT_PRESENT)
    X(VK_ERROR_FEATURE_NOT_PRESENT) X(VK_ERROR_INCOMPATIBLE_DRIVER) X(VK_ERROR_TOO_MANY_OBJECTS) X(VK_ERROR_FORMAT_NOT_SUPPORTED) X(VK_ERROR_SURFACE_LOST_KHR)
    X(VK_ERROR_OUT_OF_DATE_KHR) X(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR) X(VK_ERROR_OUT_OF_POOL_MEMORY) X(VK_ERROR_UNKNOWN)
#undef X
    default: return "a Vulkan error";
    }
}
void check(VkResult r, const char* call) {
    if (r == VK_SUCCESS) return;
    const std::string text = std::string(call) + " returned " + result_name(r) + " (" + std::to_string(int(r)) + ")";
    if (r == VK_ERROR_DEVICE_LOST) throw Lost("the graphics device was lost: " + text);
    throw Error(text);
}
struct Loader::System {
#ifdef _WIN32
    HMODULE handle = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ~System() { if (handle) FreeLibrary(handle); }
    void* symbol(const char* name) const { return reinterpret_cast<void*>(GetProcAddress(handle, name)); }
#else
    void* handle = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    ~System() { if (handle) dlclose(handle); }
    void* symbol(const char* name) const { return dlsym(handle, name); }
#endif
};
Loader::~Loader() = default;
Loader::Loader(uint32_t version) : system_(std::make_unique<System>()), version_(version) {
    if (!system_->handle) throw Unavailable("no Vulkan loader on this machine");
    get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(system_->symbol("vkGetInstanceProcAddr"));
    if (!get) throw Unavailable("the Vulkan loader has no vkGetInstanceProcAddr");
    create = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
    layers = reinterpret_cast<PFN_vkEnumerateInstanceLayerProperties>(get(nullptr, "vkEnumerateInstanceLayerProperties"));
    auto query = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(get(nullptr, "vkEnumerateInstanceVersion"));
    uint32_t have = 0;
    if (!create || !layers || !query || query(&have) != VK_SUCCESS || have < version)
        throw Unavailable("requires Vulkan " + std::to_string(VK_API_VERSION_MAJOR(version)) + "." + std::to_string(VK_API_VERSION_MINOR(version)));
}
VkInstance Loader::instance(const std::vector<const char*>& extensions, const std::vector<const char*>& on,
                            const char* application) const {
    auto app = made<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.apiVersion = version_;
    app.pApplicationName = application;
    auto info = made<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = uint32_t(extensions.size()); info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = uint32_t(on.size()); info.ppEnabledLayerNames = on.data();
    VkInstance i{};
    check(create(&info, nullptr, &i), "vkCreateInstance");
    return i;
}
void Loader::bind(Calls& vk, VkInstance i, bool surface, bool validation) const {
#define X(name) vk.name = reinterpret_cast<PFN_##name>(get(i, #name)); if (!vk.name) throw Unavailable("the Vulkan loader has no " #name);
    VKHOST_INSTANCE_CALLS(X)
    if (surface) { VKHOST_WINDOW_INSTANCE_CALLS(X) }
    if (validation) { X(vkCreateDebugUtilsMessengerEXT) X(vkDestroyDebugUtilsMessengerEXT) }
#undef X
}
namespace {
void bind_device(Calls& vk, VkDevice handle, bool window, bool dynamic, bool bias) {
#define X(name) vk.name = reinterpret_cast<PFN_##name>(vk.vkGetDeviceProcAddr(handle, #name)); if (!vk.name) throw Unavailable("the device has no " #name);
    VKHOST_DEVICE_CALLS(X)
    if (dynamic) { VKHOST_DYNAMIC_CALLS(X) }
    else { VKHOST_RENDER_PASS_CALLS(X) }
    if (window) { VKHOST_WINDOW_DEVICE_CALLS(X) }
    if (bias) { X(vkCmdSetDepthBias2EXT) }
#undef X
}
}
Dispatch::Dispatch() : loader_(VK_API_VERSION_1_2) {}
Dispatch::~Dispatch() {
    if (device && vkDestroyDevice) vkDestroyDevice(device, nullptr);
    if (instance && vkDestroyInstance) vkDestroyInstance(instance, nullptr);
}
void Dispatch::open(const char* application, const std::vector<const char*>& extensions, bool window) {
    if (instance) throw Error("Vulkan instance already open");
    window_ = window;
    instance = loader_.instance(extensions, {}, application);
    loader_.bind(*this, instance, window, false);
    uint32_t n = 0;
    check(vkEnumeratePhysicalDevices(instance, &n, nullptr), "vkEnumeratePhysicalDevices");
    devices.resize(n);
    check(vkEnumeratePhysicalDevices(instance, &n, devices.data()), "vkEnumeratePhysicalDevices");
    devices.resize(n);
}
void Dispatch::start(VkPhysicalDevice physical, uint32_t family, const VkPhysicalDeviceFeatures2& features) {
    if (device || std::find(devices.begin(), devices.end(), physical) == devices.end())
        throw Error("invalid device selection");
    const float priority = 0;
    auto queue = made<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    queue.queueFamilyIndex = family; queue.queueCount = 1; queue.pQueuePriorities = &priority;
    auto info = made<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    info.pNext = &features; info.queueCreateInfoCount = 1; info.pQueueCreateInfos = &queue;
    const char* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if (window_) { info.enabledExtensionCount = 1; info.ppEnabledExtensionNames = &extension; }
    check(vkCreateDevice(physical, &info, nullptr, &device), "vkCreateDevice");
    bind_device(*this, device, window_, false, false);
}
unsigned Device::validation_messages() { return messages; }
unsigned Device::count() {
    Loader library(VK_API_VERSION_1_3);
    const auto instance = library.instance({}, {});
    Calls vk;
    uint32_t n = 0;
    try {
        library.bind(vk, instance, false, false);
        check(vk.vkEnumeratePhysicalDevices(instance, &n, nullptr), "vkEnumeratePhysicalDevices");
    } catch (...) {
        if (vk.vkDestroyInstance) vk.vkDestroyInstance(instance, nullptr);
        throw;
    }
    vk.vkDestroyInstance(instance, nullptr);
    return n;
}
Device::Device(const Options& options) : library_(std::make_unique<Loader>(VK_API_VERSION_1_3)) {
    try {
        std::vector<const char*> layers, extensions = options.instance_extensions;
        if (options.validation) {
            const char* const layer = "VK_LAYER_KHRONOS_validation";
            uint32_t n = 0; library_->layers(&n, nullptr);
            std::vector<VkLayerProperties> have(n); library_->layers(&n, have.data());
            if (std::none_of(have.begin(), have.end(), [&](auto& l) { return !std::strcmp(l.layerName, layer); })) throw Error("validation was asked for and its layer is not installed");
            layers.push_back(layer); extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
        instance = library_->instance(extensions, layers);
        library_->bind(vk, instance, bool(options.surface), options.validation);
        if (options.validation) {
            auto m = made<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
            m.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
            m.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
            m.pfnUserCallback = on_message;
            check(vk.vkCreateDebugUtilsMessengerEXT(instance, &m, nullptr, &messenger_), "vkCreateDebugUtilsMessengerEXT");
        }
        if (options.surface) surface = options.surface(instance);
        uint32_t n = 0;
        check(vk.vkEnumeratePhysicalDevices(instance, &n, nullptr), "vkEnumeratePhysicalDevices");
        std::vector<VkPhysicalDevice> devices(n);
        check(vk.vkEnumeratePhysicalDevices(instance, &n, devices.data()), "vkEnumeratePhysicalDevices");
        if (devices.empty()) throw Error("no Vulkan device on this machine");
        if (options.index >= int(n)) throw Error("Vulkan device " + std::to_string(options.index) + " was asked for and there are " + std::to_string(n));
        std::string refused;
        int best = -1;
        for (uint32_t i = 0; i < n; ++i) {
            if (options.index >= 0 && options.index != int(i)) continue;
            const VkPhysicalDevice gpu = devices[i];
            auto p12 = made<VkPhysicalDeviceVulkan12Properties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES);
            auto p = made<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
            p.pNext = &p12;
            vk.vkGetPhysicalDeviceProperties2(gpu, &p);
            std::string lacks;
            if (p.properties.apiVersion < VK_API_VERSION_1_3) lacks = " Vulkan 1.3";
            uint32_t count = 0;
            vk.vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr);
            std::vector<VkExtensionProperties> list(count);
            vk.vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, list.data());
            std::vector<std::string> available;
            for (auto& e : list) available.push_back(e.extensionName);
            Features have(available);
            if (lacks.empty()) vk.vkGetPhysicalDeviceFeatures2(gpu, &have.all);
            const auto there = [&](const std::string& name) {
                bool value = false;
                if (property(p12, name, value)) return value;
                if (const VkBool32* f = have.find(name)) return bool(*f);
                if (name.starts_with("VK_")) return std::find(available.begin(), available.end(), name) != available.end();
                throw Error("no feature is called " + name);
            };
            std::vector<const char*> required = options.required;
            required.insert(required.end(), {"timelineSemaphore", "synchronization2", "dynamicRendering", "hostQueryReset"});      // this layer's own
            if (surface) required.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
            if (lacks.empty()) for (const char* name : required) if (!there(name)) lacks += std::string(" ") + name;
            uint32_t families = 0, chosen = ~0u;
            vk.vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, nullptr);
            std::vector<VkQueueFamilyProperties> queues(families);
            vk.vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, queues.data());
            for (uint32_t f = 0; f < families && chosen == ~0u; ++f) {
                VkBool32 shows = VK_TRUE;
                if (surface) check(vk.vkGetPhysicalDeviceSurfaceSupportKHR(gpu, f, surface, &shows), "vkGetPhysicalDeviceSurfaceSupportKHR");
                if (queues[f].queueFlags & VK_QUEUE_GRAPHICS_BIT && shows) chosen = f;
            }
            if (chosen == ~0u) lacks += surface ? " a graphics queue that can present to the window" : " a graphics queue";
            if (!lacks.empty()) { refused += "\n  " + std::to_string(i) + " " + p.properties.deviceName + " lacks" + lacks; continue; }
            const int rank = p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                           : p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 1 : 0;
            if (rank <= best) continue;
            best = rank; physical = gpu; family = chosen; properties = p.properties;
            names_.clear();
            for (const char* name : required) names_.push_back(name);
            for (const char* name : options.wanted) if (there(name)) names_.push_back(name);
        }
        if (!physical) throw Error("no Vulkan device has all this renderer needs:" + refused);
        vk.vkGetPhysicalDeviceMemoryProperties(physical, &memory_);
        // ---- the device, with the named features and nothing else
        uint32_t count = 0;
        vk.vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> list(count);
        vk.vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, list.data());
        std::vector<std::string> available;
        for (auto& e : list) available.push_back(e.extensionName);
        Features on(available);
        std::vector<const char*> device_extensions = on.extensions;
        for (const auto& name : names_) {
            if (VkBool32* f = on.find(name)) *f = VK_TRUE;
            else if (name.starts_with("VK_") && std::none_of(device_extensions.begin(), device_extensions.end(), [&](auto* e) { return name == e; })) device_extensions.push_back(name.c_str());
        }
        uint32_t families = 0;
        vk.vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, nullptr);
        std::vector<VkQueueFamilyProperties> queues(families);
        vk.vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, queues.data());
        const float priorities[2] = {1, 1};
        auto q = made<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        q.queueFamilyIndex = family; q.queueCount = surface && queues[family].queueCount > 1 ? 2 : 1; q.pQueuePriorities = priorities;
        auto info = made<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
        info.pNext = &on.all; info.queueCreateInfoCount = 1; info.pQueueCreateInfos = &q;
        info.enabledExtensionCount = uint32_t(device_extensions.size()); info.ppEnabledExtensionNames = device_extensions.data();
        check(vk.vkCreateDevice(physical, &info, nullptr, &handle), "vkCreateDevice");
        bind_device(vk, handle, surface != VK_NULL_HANDLE, true, has("depthBiasControl"));
        vk.vkGetDeviceQueue(handle, family, 0, &queue);
        vk.vkGetDeviceQueue(handle, family, q.queueCount - 1, &present_queue);
    } catch (...) { close(); throw; }
}
void Device::close() {
    if (handle) {
        if (vk.vkDeviceWaitIdle) vk.vkDeviceWaitIdle(handle);
        for (auto& b : blocks_) if (b.handle) vk.vkFreeMemory(handle, b.handle, nullptr);
        if (vk.vkDestroyDevice) vk.vkDestroyDevice(handle, nullptr);
    }
    if (surface && vk.vkDestroySurfaceKHR) vk.vkDestroySurfaceKHR(instance, surface, nullptr);
    if (messenger_) vk.vkDestroyDebugUtilsMessengerEXT(instance, messenger_, nullptr);
    if (instance && vk.vkDestroyInstance) vk.vkDestroyInstance(instance, nullptr);
    handle = VK_NULL_HANDLE; instance = VK_NULL_HANDLE;
}
Device::~Device() { close(); }
bool Device::has(const char* name) const { return std::find(names_.begin(), names_.end(), name) != names_.end(); }
bool Device::supports(VkFormat format, VkFormatFeatureFlags features) const {
    VkFormatProperties p{};
    vk.vkGetPhysicalDeviceFormatProperties(physical, format, &p);
    return (p.optimalTilingFeatures & features) == features;
}
// ---- memory --------------------------------------------------------------
uint32_t Device::memory_type(uint32_t allowed, Use use) const {
    constexpr VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    // The first list entry the device can offer. Reading back needs cached memory.
    static const std::vector<VkMemoryPropertyFlags> lists[] = {
        {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0}, {host}, {host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, host}};
    for (const VkMemoryPropertyFlags flags : lists[unsigned(use)])
        for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i)
            if (allowed >> i & 1 && (memory_.memoryTypes[i].propertyFlags & flags) == flags) return i;
    throw Error("the device has no memory of the kind needed");
}
Memory Device::allocate(const VkMemoryRequirements& needs, Use use, bool linear) {
    // Parts of large blocks; images and buffers never share one, so the
    // granularity between them does not matter.
    constexpr VkDeviceSize block_size = 64ull << 20;
    std::lock_guard l(allocating_);
    const uint32_t type = memory_type(needs.memoryTypeBits, use);
    const VkDeviceSize align = std::max<VkDeviceSize>(needs.alignment, 256), size = (needs.size + 255) & ~VkDeviceSize(255);
    const auto take = [&](uint32_t index) -> Memory {
        Block& b = blocks_[index];
        for (size_t i = 0; i < b.free.size(); ++i) {
            const auto [from, length] = b.free[i];
            const VkDeviceSize at = (from + align - 1) / align * align;
            if (at + size > from + length) continue;
            b.free.erase(b.free.begin() + ptrdiff_t(i));
            if (at + size < from + length) b.free.insert(b.free.begin() + ptrdiff_t(i), {at + size, from + length - at - size});
            if (at > from) b.free.insert(b.free.begin() + ptrdiff_t(i), {from, at - from});
            return {b.handle, at, size, b.data ? b.data + at : nullptr, index};
        }
        return {};
    };
    for (uint32_t i = 0; i < blocks_.size(); ++i)
        if (blocks_[i].handle && blocks_[i].type == type && blocks_[i].linear == linear) if (Memory m = take(i); m.handle) return m;
    auto info = made<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    info.allocationSize = std::max(size, block_size); info.memoryTypeIndex = type;
    VkDeviceMemory memory{};
    if (vk.vkAllocateMemory(handle, &info, nullptr, &memory) != VK_SUCCESS) {
        info.allocationSize = size;                    // a small heap may still have this much
        check(vk.vkAllocateMemory(handle, &info, nullptr, &memory), "vkAllocateMemory");
    }
    void* data = nullptr;
    if (use != Use::device) check(vk.vkMapMemory(handle, memory, 0, VK_WHOLE_SIZE, 0, &data), "vkMapMemory");
    Block b{memory, info.allocationSize, static_cast<uint8_t*>(data), type, linear, {{0, info.allocationSize}}};
    uint32_t index = 0;
    while (index < blocks_.size() && blocks_[index].handle) ++index;
    if (index == blocks_.size()) blocks_.push_back(std::move(b)); else blocks_[index] = std::move(b);
    return take(index);
}
void Device::release(Memory& m) {
    if (!m.handle) return;
    std::lock_guard l(allocating_);
    Block& b = blocks_[m.block];
    const auto next = std::lower_bound(b.free.begin(), b.free.end(), std::pair<VkDeviceSize, VkDeviceSize>{m.at, 0});
    auto here = b.free.insert(next, {m.at, m.size});
    if (const auto after = here + 1; after != b.free.end() && here->first + here->second == after->first) { here->second += after->second; b.free.erase(after); }
    if (here != b.free.begin()) if (const auto before = here - 1; before->first + before->second == here->first) { before->second += here->second; b.free.erase(here); }
    if (b.free.size() == 1 && b.free[0].second == b.size) { vk.vkFreeMemory(handle, b.handle, nullptr); b.handle = VK_NULL_HANDLE; b.free.clear(); }
    m = {};
}
Buffer Device::buffer(VkDeviceSize size, VkBufferUsageFlags usage, Use use) {
    auto info = made<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    info.size = size; info.usage = usage;
    Buffer b; b.size = size;
    check(vk.vkCreateBuffer(handle, &info, nullptr, &b.handle), "vkCreateBuffer");
    VkMemoryRequirements needs{};
    vk.vkGetBufferMemoryRequirements(handle, b.handle, &needs);
    b.memory = allocate(needs, use, true);
    check(vk.vkBindBufferMemory(handle, b.handle, b.memory.handle, b.memory.at), "vkBindBufferMemory");
    b.data = b.memory.data;
    return b;
}
Image Device::image(const ImageShape& s) {
    auto info = made<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    info.flags = s.cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    info.imageType = s.type; info.format = s.format; info.extent = s.extent; info.mipLevels = s.levels; info.arrayLayers = s.layers;
    info.samples = VK_SAMPLE_COUNT_1_BIT; info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = s.usage;
    Image i; i.format = s.format; i.aspect = s.aspect; i.extent = s.extent; i.levels = s.levels; i.layers = s.layers;
    check(vk.vkCreateImage(handle, &info, nullptr, &i.handle), "vkCreateImage");
    VkMemoryRequirements needs{};
    vk.vkGetImageMemoryRequirements(handle, i.handle, &needs);
    i.memory = allocate(needs, Use::device, false);
    check(vk.vkBindImageMemory(handle, i.handle, i.memory.handle, i.memory.at), "vkBindImageMemory");
    if (s.usage & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
        auto v = made<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        v.image = i.handle; v.format = s.format;
        v.viewType = s.cube ? VK_IMAGE_VIEW_TYPE_CUBE : s.type == VK_IMAGE_TYPE_1D ? VK_IMAGE_VIEW_TYPE_1D : s.type == VK_IMAGE_TYPE_3D ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        v.subresourceRange = {s.aspect, 0, s.levels, 0, s.layers};
        check(vk.vkCreateImageView(handle, &v, nullptr, &i.view), "vkCreateImageView");
    }
    return i;
}
void Device::destroy(Buffer& b) { if (b.handle) vk.vkDestroyBuffer(handle, b.handle, nullptr); release(b.memory); b = {}; }
void Device::destroy(Image& i) {
    if (i.view) vk.vkDestroyImageView(handle, i.view, nullptr);
    if (i.handle) vk.vkDestroyImage(handle, i.handle, nullptr);
    release(i.memory);
    i = {};
}
void Device::submit(VkQueue q, const VkSubmitInfo2& info, VkFence fence) { std::lock_guard l(submitting_); check(vk.vkQueueSubmit2(q, 1, &info, fence), "vkQueueSubmit2"); }
VkResult Device::present(VkQueue q, const VkPresentInfoKHR& info) {
    // Presenting may wait for the display. A queue of its own needs no turn.
    if (q != queue) return vk.vkQueuePresentKHR(q, &info);
    std::lock_guard l(submitting_);
    return vk.vkQueuePresentKHR(q, &info);
}
void Device::idle(VkQueue q) {
    std::unique_lock l(submitting_, std::defer_lock);
    if (q == queue) l.lock();
    vk.vkQueueWaitIdle(q);
}
// ---- the recorded stream -------------------------------------------------
Recorder::Recorder(Device& d) : device_(d) {
    auto type = made<VkSemaphoreTypeCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO);
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    auto info = made<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    info.pNext = &type;
    check(d.vk.vkCreateSemaphore(d.handle, &info, nullptr, &timeline), "vkCreateSemaphore");
}
Recorder::~Recorder() {
    auto& vk = device_.vk;
    vk.vkDeviceWaitIdle(device_.handle);
    if (open_) running_.push_back(std::move(open_));
    for (auto& s : running_) { for (auto& f : s->frees) f(); idle_.push_back(std::move(s)); }
    for (auto& s : idle_) {
        for (auto& c : s->chunks) device_.destroy(c.buffer);
        for (auto p : s->pools) vk.vkDestroyDescriptorPool(device_.handle, p, nullptr);
        vk.vkDestroyCommandPool(device_.handle, s->pool, nullptr);
    }
    for (auto& c : chunks_) device_.destroy(c.buffer);
    for (auto p : pools_) vk.vkDestroyDescriptorPool(device_.handle, p, nullptr);
    vk.vkDestroySemaphore(device_.handle, timeline, nullptr);
}
VkCommandBuffer Recorder::commands() {
    if (open_) return open_->commands;
    auto& vk = device_.vk;
    collect();
    if (!idle_.empty()) { open_ = std::move(idle_.back()); idle_.pop_back(); }
    else {
        open_ = std::make_unique<Submission>();
        auto pool = made<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT; pool.queueFamilyIndex = device_.family;
        check(vk.vkCreateCommandPool(device_.handle, &pool, nullptr, &open_->pool), "vkCreateCommandPool");
        auto info = made<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        info.commandPool = open_->pool; info.commandBufferCount = 1;
        check(vk.vkAllocateCommandBuffers(device_.handle, &info, &open_->commands), "vkAllocateCommandBuffers");
    }
    open_->serial = next_;
    auto begin = made<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vk.vkBeginCommandBuffer(open_->commands, &begin), "vkBeginCommandBuffer");
    return open_->commands;
}
uint64_t Recorder::submit() {
    if (!open_) return next_ - 1;
    check(device_.vk.vkEndCommandBuffer(open_->commands), "vkEndCommandBuffer");
    auto commands = made<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
    commands.commandBuffer = open_->commands;
    auto signal = made<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
    signal.semaphore = timeline; signal.value = next_; signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    auto info = made<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
    info.commandBufferInfoCount = 1; info.pCommandBufferInfos = &commands; info.signalSemaphoreInfoCount = 1; info.pSignalSemaphoreInfos = &signal;
    device_.submit(device_.queue, info, VK_NULL_HANDLE);
    running_.push_back(std::move(open_));
    return next_++;
}
uint64_t Recorder::done() {
    check(device_.vk.vkGetSemaphoreCounterValue(device_.handle, timeline, &seen_), "vkGetSemaphoreCounterValue");
    return seen_;
}
void Recorder::wait(uint64_t serial) {
    if (serial > seen_) {
        auto info = made<VkSemaphoreWaitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO);
        info.semaphoreCount = 1; info.pSemaphores = &timeline; info.pValues = &serial;
        check(device_.vk.vkWaitSemaphores(device_.handle, &info, UINT64_MAX), "vkWaitSemaphores");
    }
    collect();
}
void Recorder::collect() {
    done();
    while (!running_.empty() && running_.front()->serial <= seen_) {
        auto s = std::move(running_.front());
        running_.pop_front();
        for (auto& f : s->frees) f();
        s->frees.clear();
        for (auto& c : s->chunks) { if (chunks_.size() < 8 && c.buffer.size <= 16u << 20) { c.used = 0; chunks_.push_back(c); } else device_.destroy(c.buffer); }
        s->chunks.clear();
        for (auto p : s->pools) { check(device_.vk.vkResetDescriptorPool(device_.handle, p, 0), "vkResetDescriptorPool"); pools_.push_back(p); }
        s->pools.clear();
        check(device_.vk.vkResetCommandPool(device_.handle, s->pool, 0), "vkResetCommandPool");
        idle_.push_back(std::move(s));
    }
}
void Recorder::later(std::function<void()> free) { commands(); open_->frees.push_back(std::move(free)); }
void Recorder::to_host() {
    auto b = made<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT; b.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    auto d = made<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    d.memoryBarrierCount = 1; d.pMemoryBarriers = &b;
    device_.vk.vkCmdPipelineBarrier2(commands(), &d);
}
void Recorder::transition(Image& i, VkImageLayout layout, bool discard) {
    auto b = made<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT; b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : i.layout; b.newLayout = layout;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = i.handle; b.subresourceRange = {i.aspect, 0, i.levels, 0, i.layers};
    auto d = made<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    d.imageMemoryBarrierCount = 1; d.pImageMemoryBarriers = &b;
    device_.vk.vkCmdPipelineBarrier2(commands(), &d);
    i.layout = layout;
}
Recorder::Upload Recorder::upload(VkDeviceSize size, VkDeviceSize align) {
    constexpr VkDeviceSize chunk = 16u << 20;
    commands();
    const auto fit = [&](Chunk& c) -> VkDeviceSize { const VkDeviceSize at = (c.used + align - 1) / align * align; return at + size <= c.buffer.size ? at : ~VkDeviceSize(0); };
    if (open_->chunks.empty() || fit(open_->chunks.back()) == ~VkDeviceSize(0)) {
        if (size <= chunk && !chunks_.empty()) { open_->chunks.push_back(chunks_.back()); chunks_.pop_back(); }
        else open_->chunks.push_back({device_.buffer(std::max(size, chunk), VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT
            | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, Use::upload), 0});
    }
    Chunk& c = open_->chunks.back();
    const VkDeviceSize at = fit(c);
    c.used = at + size;
    return {c.buffer.handle, at, c.buffer.data + at};
}
VkDescriptorSet Recorder::descriptors(VkDescriptorSetLayout layout) {
    commands();
    auto info = made<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    info.descriptorSetCount = 1; info.pSetLayouts = &layout;
    for (int fresh = 0;; ++fresh) {
        if (!open_->pools.empty()) {
            info.descriptorPool = open_->pools.back();
            VkDescriptorSet set{};
            const VkResult r = device_.vk.vkAllocateDescriptorSets(device_.handle, &info, &set);
            if (r == VK_SUCCESS) return set;
            if (fresh || (r != VK_ERROR_OUT_OF_POOL_MEMORY && r != VK_ERROR_FRAGMENTED_POOL)) check(r, "vkAllocateDescriptorSets");
        }
        if (pools_.empty()) {
            const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1024}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8192}};
            auto p = made<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
            p.maxSets = 1024; p.poolSizeCount = 2; p.pPoolSizes = sizes;
            VkDescriptorPool pool{};
            check(device_.vk.vkCreateDescriptorPool(device_.handle, &p, nullptr, &pool), "vkCreateDescriptorPool");
            pools_.push_back(pool);
        }
        open_->pools.push_back(pools_.back()); pools_.pop_back();
    }
}
}

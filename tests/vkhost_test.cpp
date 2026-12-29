// The layer on its own: devices, memory, recorded work, images, PNG, and
// presenting to a window that is never shown. Runs on every device here.
#include "vkhost/presenter.hpp"
#ifdef VKHOST_WINDOW
#include "vkhost/window.hpp"
#endif
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
using namespace vkhost;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)
namespace {
bool validate = false;
Options options(int index) { Options o; o.index = index; o.validation = validate; return o; }
template<class F> std::string fails(F&& f) { try { f(); } catch (const Error& e) { return e.what(); } return ""; }
void device(int index) {
    // Delayed device selection for renderers with a Vulkan 1.2 command stream.
    if (!validate) {
        Dispatch api;
        api.open("vkhost", {}, false);
        CHECK(api.instance && !api.device && size_t(index) < api.devices.size());
        const auto gpu = api.devices[index];
        uint32_t count = 0;
        api.vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        api.vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
        uint32_t family = 0;
        while (family < count && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
        CHECK(family < count);
        VkPhysicalDeviceFeatures2 features{};
        features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        api.start(gpu, family, features);
        CHECK(api.device && api.vkCmdBeginRenderPass && api.vkCmdDispatch && api.vkGetPipelineCacheData);
        CHECK(!api.vkCmdBeginRendering && !api.vkQueueSubmit2 && !api.vkQueuePresentKHR);
    }
    Options o = options(index);
    o.wanted = {"depthBounds", "VK_NO_such_extension"};
    Device d(o);
    CHECK(d.queue && !d.name().empty() && !d.has("VK_NO_such_extension") && d.has("timelineSemaphore") && !d.has("wideLines"));
    CHECK(d.supports(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT));
}
// What is missing is said by name, for each device.
void names(int index) {
    Options o = options(index);
    o.required = {"VK_NO_such_extension", "samplerAnisotropy", "VK_NO_other"};
    const std::string why = fails([&] { Device d(o); });
    CHECK(why.find("lacks VK_NO_such_extension VK_NO_other") != std::string::npos);
    o.required = {"noSuchFeature"};
    CHECK(fails([&] { Device d(o); }) == "no feature is called noSuchFeature");
    o = options(1000);
    CHECK(fails([&] { Device d(o); }).find("Vulkan device 1000 was asked for") == 0);
    CHECK(fails([] { check(VK_ERROR_OUT_OF_DEVICE_MEMORY, "vkThis"); }) == "vkThis returned VK_ERROR_OUT_OF_DEVICE_MEMORY (-2)");
    CHECK(fails([] { check(VK_ERROR_DEVICE_LOST, "vkThat"); }).find("the graphics device was lost: vkThat") == 0);
}
void memory(int index) {
    Device d(options(index));
    std::vector<Buffer> kept;
    uint32_t random = 1;
    const auto next = [&] { random = random * 1664525 + 1013904223; return random >> 8; };
    for (int i = 0; i < 600; ++i) {
        if (kept.size() > 40) { const size_t n = next() % kept.size(); CHECK(kept[n].data[0] == uint8_t(kept[n].size)); d.destroy(kept[n]); kept[n] = kept.back(); kept.pop_back(); }
        Buffer b = d.buffer(1 + next() % (6u << 20), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, next() & 1 ? Use::upload : Use::readback);
        std::memset(b.data, uint8_t(b.size), size_t(b.size));
        kept.push_back(b);
    }
    for (auto& a : kept) for (VkDeviceSize i = 0; i < a.size; i += 4096) CHECK(a.data[i] == uint8_t(a.size));
    for (auto& a : kept) d.destroy(a);
    Buffer large = d.buffer(100u << 20, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Use::upload);           // larger than a block
    large.data[(100u << 20) - 1] = 1;
    d.destroy(large);
}
std::vector<uint8_t> read(Device& d, Recorder& r, Image& image) {
    Buffer b = d.buffer(VkDeviceSize(image.extent.width) * image.extent.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Use::readback);
    r.transition(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy c{}; c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; c.imageExtent = image.extent;
    d.vk.vkCmdCopyImageToBuffer(r.commands(), image.handle, image.layout, b.handle, 1, &c);
    r.to_host();
    r.wait(r.submit());
    std::vector<uint8_t> out(b.data, b.data + b.size);
    d.destroy(b);
    return out;
}
void recorder(int index) {
    Device d(options(index));
    int freed = 0;
    {
        Recorder r(d);
        CHECK(r.submit() == 0);                       // nothing recorded, nothing to wait for
        r.wait(0);
        for (int i = 0; i < 50; ++i) {
            r.later([&] { ++freed; });
            const auto big = r.upload(5u << 20, 256), small = r.upload(100, 64);
            CHECK(big.at % 256 == 0 && small.at % 64 == 0 && big.data && small.data);
            const uint64_t s = r.submit();
            CHECK(s == uint64_t(i) + 1);
            if (i % 7 == 0) { r.wait(s); CHECK(r.done() >= s && freed == i + 1); }
        }
        r.later([&] { ++freed; });                    // never submitted: still freed
    }
    CHECK(freed == 51);
}
void image(int index) {
    Device d(options(index));
    Recorder r(d);
    Image i = d.image({VK_FORMAT_B8G8R8A8_UNORM, {16, 8, 1}, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT});
    const auto up = r.upload(16 * 8 * 4, 4);
    for (int b = 0; b < 16 * 8 * 4; ++b) up.data[b] = uint8_t(b * 7);
    r.transition(i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true);
    VkBufferImageCopy c{}; c.bufferOffset = up.at; c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; c.imageExtent = {16, 8, 1};
    d.vk.vkCmdCopyBufferToImage(r.commands(), up.buffer, i.handle, i.layout, 1, &c);
    const auto pixels = read(d, r, i);
    for (int b = 0; b < 16 * 8 * 4; ++b) CHECK(pixels[size_t(b)] == uint8_t(b * 7));
    d.destroy(i);
}
void png(int) {
    const uint8_t pixels[] = {1, 2, 3, 0, 4, 5, 6, 0, 9, 9, 9, 9, 7, 8, 9, 0, 10, 11, 12, 0, 9, 9, 9, 9};
    write_png("vkhost_test.png", pixels, 2, 2, 12);
    std::ifstream f("vkhost_test.png", std::ios::binary);
    const std::string data((std::istreambuf_iterator<char>(f)), {});
    CHECK(data.substr(0, 8) == "\x89PNG\r\n\x1a\n");
    CHECK(data.find(std::string("\0\3\2\1\6\5\4\0\11\10\7\14\13\12", 14)) != std::string::npos);       // stored rows, red first
    CHECK(!fails([&] { write_png("no such folder/x.png", pixels, 2, 2, 12); }).empty());
}
void present([[maybe_unused]] int index) {
#ifdef VKHOST_WINDOW
    Window window("vkhost test", 320, 200, true);
    Options o = options(index);
    o.instance_extensions = window.extensions();
    o.surface = [&](VkInstance i) { return window.surface(i); };
    std::unique_ptr<Device> d;
    const std::string why = fails([&] { d = std::make_unique<Device>(o); });
    if (!why.empty()) {
        // A second adapter need not be able to reach this window. That is only acceptable by name.
        CHECK(why.find("a graphics queue that can present to the window") != std::string::npos);
        std::printf("device %d cannot present here\n", index);
        return;
    }
    Recorder r(*d);
    {
        Presenter p(*d, [&] { return window.drawable(); });
        const std::string path = "present-" + std::to_string(index) + (validate ? "-validation.png" : ".png");
        std::remove(path.c_str());
        p.capture(path, 21);
        CHECK(p.captured() == 0);
        bool changed = false;
        for (uint32_t n = 0; n < 40; ++n) {
            Image& to = p.next(n < 20 ? 64 : 80, 48);
            r.transition(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true);
            const VkClearColorValue color{{float(n) / 40, 0, 1, 1}};
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            d->vk.vkCmdClearColorImage(r.commands(), to.handle, to.layout, &color, 1, &all);
            r.transition(to, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            p.show(r.timeline, r.submit());
            if (n % 8 == 0) p.redraw();
            CHECK(window.poll(n % 3 ? 0 : 5, changed));
        }
        while (p.shown() + p.replaced() < 40 && p.failure().empty()) CHECK(window.poll(5, changed));
        if (!p.failure().empty()) std::fprintf(stderr, "%s\n", p.failure().c_str());
        CHECK(p.failure().empty() && p.shown() + p.replaced() == 40 && p.shown() > 0);
        std::printf("device %d: %llu shown, %llu replaced\n", index, (unsigned long long)p.shown(), (unsigned long long)p.replaced());
        CHECK(p.captured() >= 21 && p.captured() <= 40);
        std::ifstream image(path, std::ios::binary);
        const std::string data((std::istreambuf_iterator<char>(image)), {});
        CHECK(data.size() > 24 && data.substr(0, 8) == "\x89PNG\r\n\x1a\n" && data[19] == 80 && data[23] == 48);
        r.wait(r.submit());
    }
#else
    std::fprintf(stderr, "NOT RUN: built without SDL2\n");
    std::exit(1);
#endif
}
}
int main(int argc, char** argv) {
    const std::map<std::string, void (*)(int)> cases = {{"device", device}, {"names", names}, {"memory", memory}, {"recorder", recorder}, {"image", image}, {"png", png}, {"present", present}};
    CHECK(argc == 2 || (argc == 3 && !std::strcmp(argv[2], "--validate")));
    validate = argc == 3;
    const auto c = cases.find(argv[1]);
    CHECK(c != cases.end());
    unsigned n = 0;
    try { n = Device::count(); } catch (const Error& e) { std::fprintf(stderr, "%s\n", e.what()); }
    if (!n) { std::fprintf(stderr, "NOT RUN: no Vulkan device\n"); return 1; }
    try { for (unsigned i = 0; i < n; ++i) c->second(int(i)); }
    catch (const Error& e) { std::fprintf(stderr, "%s: %s\n", argv[1], e.what()); return 1; }
    if (validate && Device::validation_messages()) { std::fprintf(stderr, "%u validation messages\n", Device::validation_messages()); return 1; }
}

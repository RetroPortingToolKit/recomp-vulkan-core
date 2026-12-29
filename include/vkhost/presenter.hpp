// Shows pictures in a window from a thread of its own, so that whoever renders
// never waits for the display. The newest finished picture wins; one that was
// replaced before the display could take it is counted, not queued.
#pragma once
#include "vkhost/device.hpp"
#include <atomic>
#include <array>
#include <condition_variable>
#include <thread>
namespace vkhost {
struct Extent { int width = 0, height = 0; };
class Presenter {
public:
    // `drawable` tells the window's size in pixels and may be called from any thread.
    Presenter(Device& device, std::function<Extent()> drawable);
    ~Presenter();
    // An image to copy the next picture into: B8G8R8A8, single, transfers only.
    // Its previous picture is no longer needed by anyone.
    Image& next(uint32_t width, uint32_t height);
    // The picture is complete when `timeline` reaches `serial`. Its layout must
    // be TRANSFER_SRC then.
    void show(VkSemaphore timeline, uint64_t serial);
    // Write one unscaled displayed picture on the presenter thread. Count
    // submitted pictures from 1, including those replaced before display.
    void capture(std::string path, uint64_t first);
    // Submission number actually saved, after successful presentation and
    // completion of the PNG write. A replaced picture may move it past first.
    uint64_t captured() const { return captured_; }
    void redraw();                                    // the window changed
    uint64_t shown() const { return shown_; }
    uint64_t replaced() const { return replaced_; }
    std::string failure();                            // empty while all is well
private:
    enum class Slot : uint8_t { free, filling, waiting, showing };
    struct Picture { Image image; Slot slot = Slot::free; VkSemaphore timeline{}; uint64_t serial = 0, number = 0; };
    void run();
    void draw(Picture& picture);
    uint64_t submitted_ = 0, capture_first_ = 0;
    std::string capture_path_;
    Buffer readback_;
    bool make_chain(Extent size);
    void drop_chain();
    Device& device_;
    std::function<Extent()> drawable_;
    std::mutex lock_;
    std::condition_variable changed_;
    std::array<Picture, 4> pictures_;                 // filled, waiting, shown, and one kept for redrawing
    int filling_ = -1, waiting_ = -1, last_ = -1;
    bool ending_ = false, redraw_ = false;
    std::string failure_;
    std::atomic<uint64_t> shown_{0}, replaced_{0}, captured_{0};
    // The thread's own.
    VkSwapchainKHR chain_{}; VkExtent2D extent_{}; std::vector<VkImage> images_; std::vector<VkSemaphore> drawn_;
    VkSemaphore acquired_{}; VkFence fence_{}; VkCommandPool pool_{}; VkCommandBuffer commands_{};
    std::thread thread_;
};
}

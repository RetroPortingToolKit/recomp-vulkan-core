#include "vkhost/presenter.hpp"
#include <algorithm>
#include <chrono>
#include <retro_presentation/layout.hpp>
namespace vkhost {
namespace {
template<class T> T made(VkStructureType type) { T t{}; t.sType = type; return t; }
constexpr VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
}
Presenter::Presenter(Device& d, std::function<Extent()> drawable) : device_(d), drawable_(std::move(drawable)) {
    if (!d.surface) throw Error("a presenter needs a device that was made for a window");
    const auto semaphore = made<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    check(d.vk.vkCreateSemaphore(d.handle, &semaphore, nullptr, &acquired_), "vkCreateSemaphore");
    const auto fence = made<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    check(d.vk.vkCreateFence(d.handle, &fence, nullptr, &fence_), "vkCreateFence");
    auto pool = made<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pool.queueFamilyIndex = d.family;
    check(d.vk.vkCreateCommandPool(d.handle, &pool, nullptr, &pool_), "vkCreateCommandPool");
    auto info = made<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    info.commandPool = pool_; info.commandBufferCount = 1;
    check(d.vk.vkAllocateCommandBuffers(d.handle, &info, &commands_), "vkAllocateCommandBuffers");
    thread_ = std::thread([this] { run(); });
}
Presenter::~Presenter() {
    { std::lock_guard l(lock_); ending_ = true; }
    changed_.notify_all();
    thread_.join();
    auto& vk = device_.vk;
    vk.vkDeviceWaitIdle(device_.handle);
    drop_chain();
    for (auto& p : pictures_) device_.destroy(p.image);
    device_.destroy(readback_);
    vk.vkDestroyCommandPool(device_.handle, pool_, nullptr);
    vk.vkDestroyFence(device_.handle, fence_, nullptr);
    vk.vkDestroySemaphore(device_.handle, acquired_, nullptr);
}
std::string Presenter::failure() { std::lock_guard l(lock_); return failure_; }
Image& Presenter::next(uint32_t width, uint32_t height) {
    std::lock_guard l(lock_);
    if (filling_ < 0)
        for (int i = 0; i < int(pictures_.size()); ++i) if (pictures_[size_t(i)].slot == Slot::free && (filling_ < 0 || i != last_)) filling_ = i;
    if (filling_ < 0) throw Error("no picture is free");          // cannot be: one waits, one is shown, one is kept
    if (filling_ == last_) last_ = -1;
    Picture& p = pictures_[size_t(filling_)];
    p.slot = Slot::filling;
    if (p.image.extent.width != width || p.image.extent.height != height) {
        // One that was replaced may still be written to by the queue.
        if (p.image.handle) {
            auto wait = made<VkSemaphoreWaitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO);
            wait.semaphoreCount = 1; wait.pSemaphores = &p.timeline; wait.pValues = &p.serial;
            check(device_.vk.vkWaitSemaphores(device_.handle, &wait, UINT64_MAX), "vkWaitSemaphores");
            device_.destroy(p.image);
        }
        p.image = device_.image({VK_FORMAT_B8G8R8A8_UNORM, {width, height, 1}, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT});
    }
    return p.image;
}
void Presenter::show(VkSemaphore timeline, uint64_t serial) {
    {
        std::lock_guard l(lock_);
        Picture& p = pictures_[size_t(filling_)];
        p.timeline = timeline; p.serial = serial; p.number = ++submitted_; p.slot = Slot::waiting;
        if (waiting_ >= 0) { pictures_[size_t(waiting_)].slot = Slot::free; ++replaced_; }
        waiting_ = filling_; filling_ = -1;
    }
    changed_.notify_all();
}
void Presenter::capture(std::string path, uint64_t first) {
    std::lock_guard l(lock_);
    if (!first || path.empty() || !capture_path_.empty()) throw Error("invalid or overlapping picture capture");
    capture_path_ = std::move(path);
    capture_first_ = first;
}
void Presenter::redraw() { { std::lock_guard l(lock_); redraw_ = true; } changed_.notify_all(); }
void Presenter::run() {
    try {
        std::unique_lock l(lock_);
        for (;;) {
            changed_.wait(l, [&] { return ending_ || waiting_ >= 0 || (redraw_ && last_ >= 0); });
            if (ending_) return;
            const bool fresh = waiting_ >= 0;
            const int i = fresh ? waiting_ : last_;
            if (fresh) waiting_ = -1;
            redraw_ = false;
            Picture& p = pictures_[size_t(i)];
            p.slot = Slot::showing; last_ = i;
            l.unlock();
            draw(p);                                   // returns when the queue has read the picture
            l.lock();
            p.slot = Slot::free;
            if (fresh) ++shown_;
        }
    } catch (const std::exception& e) { std::lock_guard l(lock_); failure_ = e.what(); }
}
void Presenter::drop_chain() {
    auto& vk = device_.vk;
    if (!chain_) return;
    device_.idle(device_.present_queue);
    for (auto s : drawn_) vk.vkDestroySemaphore(device_.handle, s, nullptr);
    drawn_.clear(); images_.clear();
    vk.vkDestroySwapchainKHR(device_.handle, chain_, nullptr);
    chain_ = VK_NULL_HANDLE;
}
bool Presenter::make_chain(Extent size) {
    auto& vk = device_.vk;
    drop_chain();
    if (!make_fifo(vk, device_.physical, device_.handle, device_.surface,
                   {uint32_t(size.width), uint32_t(size.height)}, 3, chain_, extent_, images_)) return false;
    const auto semaphore = made<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    drawn_.resize(images_.size());
    for (auto& s : drawn_) check(vk.vkCreateSemaphore(device_.handle, &semaphore, nullptr, &s), "vkCreateSemaphore");
    return true;
}
void Presenter::draw(Picture& p) {
    auto& vk = device_.vk;
    uint32_t index = 0;
    for (int tries = 0;; ++tries) {
        const Extent size = drawable_();
        if (size.width <= 0 || size.height <= 0) return;
        if (!chain_ || uint32_t(size.width) != extent_.width || uint32_t(size.height) != extent_.height) if (!make_chain(size)) return;
        const VkResult r = vk.vkAcquireNextImageKHR(device_.handle, chain_, UINT64_MAX, acquired_, VK_NULL_HANDLE, &index);
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) break;
        if (r != VK_ERROR_OUT_OF_DATE_KHR) check(r, "vkAcquireNextImageKHR");
        drop_chain();
        if (tries == 3) return;                        // the window is still changing; the next picture tries again
    }
    check(vk.vkResetCommandPool(device_.handle, pool_, 0), "vkResetCommandPool");
    auto begin = made<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vk.vkBeginCommandBuffer(commands_, &begin), "vkBeginCommandBuffer");
    const auto turn = [&](VkImageLayout from, VkImageLayout to) {
        auto b = made<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        if (to == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR) b.dstAccessMask = 0;
        b.oldLayout = from; b.newLayout = to; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = images_[index]; b.subresourceRange = whole;
        auto d = made<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
        d.imageMemoryBarrierCount = 1; d.pImageMemoryBarriers = &b;
        vk.vkCmdPipelineBarrier2(commands_, &d);
    };
    constexpr VkImageLayout target = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const auto fit = retro::presentation::compute_adaptive_presentation_layout(int(extent_.width), int(extent_.height), int(p.image.extent.width), int(p.image.extent.height));
    turn(VK_IMAGE_LAYOUT_UNDEFINED, target);
    if (uint32_t(fit.width) != extent_.width || uint32_t(fit.height) != extent_.height) {
        const VkClearColorValue black{{0, 0, 0, 1}};
        vk.vkCmdClearColorImage(commands_, images_[index], target, &black, 1, &whole);
        turn(target, target);
    }
    VkImageBlit region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.srcOffsets[1] = {int(p.image.extent.width), int(p.image.extent.height), 1};
    region.dstOffsets[0] = {fit.x, fit.y, 0}; region.dstOffsets[1] = {fit.x + fit.width, fit.y + fit.height, 1};
    vk.vkCmdBlitImage(commands_, p.image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, images_[index], target, 1, &region, fit.integer_scale ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    turn(target, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    // Use the presenter's existing fence. No extra submit or wait on the
    // application thread, and no readback at all for an ordinary picture.
    std::string capture;
    {
        std::lock_guard l(lock_);
        if (!capture_path_.empty() && p.number >= capture_first_) capture.swap(capture_path_);
    }
    const auto [w, h, depth] = p.image.extent;
    if (!capture.empty()) {
        readback_ = device_.buffer(VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Use::readback);
        VkBufferImageCopy copy{};
        copy.imageSubresource = region.srcSubresource;
        copy.imageExtent = {w, h, depth};
        vk.vkCmdCopyImageToBuffer(commands_, p.image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.handle, 1, &copy);
        auto b = made<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT; b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT; b.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        auto dep = made<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
        dep.memoryBarrierCount = 1; dep.pMemoryBarriers = &b;
        vk.vkCmdPipelineBarrier2(commands_, &dep);
    }
    check(vk.vkEndCommandBuffer(commands_), "vkEndCommandBuffer");
    VkSemaphoreSubmitInfo waits[2] = {made<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO), made<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO)};
    waits[0].semaphore = acquired_; waits[1].semaphore = p.timeline; waits[1].value = p.serial;
    for (auto& w : waits) w.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    auto signal = made<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
    signal.semaphore = drawn_[index]; signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    auto commands = made<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
    commands.commandBuffer = commands_;
    auto info = made<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
    info.waitSemaphoreInfoCount = 2; info.pWaitSemaphoreInfos = waits; info.commandBufferInfoCount = 1; info.pCommandBufferInfos = &commands;
    info.signalSemaphoreInfoCount = 1; info.pSignalSemaphoreInfos = &signal;
    check(vk.vkResetFences(device_.handle, 1, &fence_), "vkResetFences");
    device_.submit(device_.present_queue, info, fence_);
    auto present = made<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
    present.waitSemaphoreCount = 1; present.pWaitSemaphores = &drawn_[index]; present.swapchainCount = 1; present.pSwapchains = &chain_; present.pImageIndices = &index;
    const VkResult r = device_.present(device_.present_queue, present);
    check(vk.vkWaitForFences(device_.handle, 1, &fence_, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    if (!capture.empty()) {
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            write_png(capture, readback_.data, w, h, size_t(w) * 4);
            captured_ = p.number;
        } else if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            std::lock_guard l(lock_);
            if (!capture_path_.empty()) throw Error("overlapping picture capture during resize");
            capture.swap(capture_path_);
        }
        device_.destroy(readback_);
    }
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) drop_chain();
    else check(r, "vkQueuePresentKHR");
}
}

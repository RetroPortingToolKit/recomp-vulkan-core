// The host window (SDL2). Made, polled and destroyed by one thread, the
// process's first where the platform insists on that.
#pragma once
#include "vkhost/presenter.hpp"
struct SDL_Window;
namespace vkhost {
class Window {
public:
    enum class Mode { windowed, borderless, exclusive };
    Window(const std::string& title, int width, int height, bool hidden, Mode mode = Mode::windowed);
    bool focused() const;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    std::vector<const char*> extensions() const;
    VkSurfaceKHR surface(VkInstance instance) const;
    Extent drawable() const { return {width_.load(), height_.load()}; }       // from any thread
    // Handles what has arrived, waiting for the first event up to `milliseconds`.
    // False once the window was closed. `changed` tells of a new size or exposure.
    bool poll(int milliseconds, bool& changed);
private:
    void measure();
    SDL_Window* window_ = nullptr;
    std::atomic<int> width_{0}, height_{0};
};
}

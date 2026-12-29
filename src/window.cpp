#include "vkhost/window.hpp"
#include <SDL.h>
#include <SDL_vulkan.h>
namespace vkhost {
Window::Window(const std::string& title, int width, int height, bool hidden, Mode mode) {
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_VIDEO)) throw Error(std::string("no window system: ") + SDL_GetError());
    window_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
                               SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (hidden ? SDL_WINDOW_HIDDEN : 0));
    if (!window_) { const std::string why = SDL_GetError(); SDL_QuitSubSystem(SDL_INIT_VIDEO); throw Error("no window: " + why); }
    if (!hidden && mode != Mode::windowed &&
        SDL_SetWindowFullscreen(window_, mode == Mode::borderless ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN)) {
        const std::string why = SDL_GetError();
        SDL_DestroyWindow(window_);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        throw Error("cannot enter fullscreen: " + why);
    }
    measure();
}
bool Window::focused() const { return SDL_GetKeyboardFocus() == window_; }
Window::~Window() { SDL_DestroyWindow(window_); SDL_QuitSubSystem(SDL_INIT_VIDEO); }
void Window::measure() {
    int w = 0, h = 0;
    SDL_Vulkan_GetDrawableSize(window_, &w, &h);
    if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) w = h = 0;
    width_ = w; height_ = h;
}
std::vector<const char*> Window::extensions() const {
    unsigned n = 0;
    if (!SDL_Vulkan_GetInstanceExtensions(window_, &n, nullptr)) throw Error(std::string("the window system has no Vulkan: ") + SDL_GetError());
    std::vector<const char*> names(n);
    if (!SDL_Vulkan_GetInstanceExtensions(window_, &n, names.data())) throw Error(std::string("the window system has no Vulkan: ") + SDL_GetError());
    return names;
}
VkSurfaceKHR Window::surface(VkInstance instance) const {
    VkSurfaceKHR s{};
    if (!SDL_Vulkan_CreateSurface(window_, instance, &s)) throw Error(std::string("no Vulkan surface: ") + SDL_GetError());
    return s;
}
bool Window::poll(int milliseconds, bool& changed) {
    changed = false;
    SDL_Event e;
    for (int more = SDL_WaitEventTimeout(&e, milliseconds); more; more = SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)) return false;
        if (e.type == SDL_WINDOWEVENT) { measure(); changed = true; }
    }
    return true;
}
}

#include "vkhost/device.hpp"
#include <retro_presentation/png.h>
namespace vkhost {
void write_png(const std::string& path, const uint8_t* bgra, uint32_t width, uint32_t height, size_t pitch) {
    std::vector<uint32_t> argb(size_t(width) * height);
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x) { const uint8_t* p = bgra + y * pitch + x * 4; argb[size_t(y) * width + x] = uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
    if (rp_png_write_argb(path.c_str(), argb.data(), int(width), int(height), int(width))) throw Error("cannot write " + path);
}
}

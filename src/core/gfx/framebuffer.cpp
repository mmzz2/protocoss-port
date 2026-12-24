#include "core/gfx/framebuffer.h"

#include <algorithm>

namespace protocoss::gfx {

namespace {

// 6비트 값을 8비트로 늘린다 (63 -> 255).
std::uint8_t Expand6To8(std::uint8_t v) {
    v &= 0x3F;
    return static_cast<std::uint8_t>((v << 2) | (v >> 4));
}

}  // namespace

void Palette::LoadVga6(const std::uint8_t* data) {
    for (std::size_t i = 0; i < colors_.size(); ++i) {
        colors_[i].r = Expand6To8(data[i * 3 + 0]);
        colors_[i].g = Expand6To8(data[i * 3 + 1]);
        colors_[i].b = Expand6To8(data[i * 3 + 2]);
    }
}

void Framebuffer::Resize(int width, int height) {
    if (width != width_ || height != height_) {
        width_ = width;
        height_ = height;
        pixels_.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
    }
}

void Framebuffer::Clear(std::uint8_t index) {
    std::fill(pixels_.begin(), pixels_.end(), index);
}

void Framebuffer::ConvertToXrgb8888(const Palette& palette, void* dst, int pitch) const {
    std::array<std::uint32_t, 256> lut;
    for (std::size_t i = 0; i < lut.size(); ++i) {
        const Color& c = palette[i];
        lut[i] = (std::uint32_t{c.r} << 16) | (std::uint32_t{c.g} << 8) | c.b;
    }
    auto* row = static_cast<std::uint8_t*>(dst);
    const std::uint8_t* src = pixels_.data();
    for (int y = 0; y < height_; ++y) {
        auto* out = reinterpret_cast<std::uint32_t*>(row);
        for (int x = 0; x < width_; ++x) {
            out[x] = lut[*src++];
        }
        row += pitch;
    }
}

}  // namespace protocoss::gfx

#include "core/video/vga.h"

#include <algorithm>

namespace protocoss::video {

namespace {

std::uint32_t Wrap(std::uint32_t a) { return a >= kPageWrap ? a - kPageWrap : a; }

}  // namespace

Vga::Vga() : vram_(static_cast<std::size_t>(kVramBytes) * 4, 0) {}

void Vga::LatchCopy(std::uint32_t dst, std::uint32_t src) {
    const std::size_t d = static_cast<std::size_t>(dst & (kVramBytes - 1)) << 2;
    const std::size_t s = static_cast<std::size_t>(src & (kVramBytes - 1)) << 2;
    for (int p = 0; p < 4; ++p) {
        vram_[d + p] = vram_[s + p];
    }
}

void Vga::ClearVram() { std::fill(vram_.begin(), vram_.end(), std::uint8_t{0}); }

void Vga::SetDac(int index, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    dac_[index * 3 + 0] = r & 0x3F;
    dac_[index * 3 + 1] = g & 0x3F;
    dac_[index * 3 + 2] = b & 0x3F;
}

void Vga::CaptureVisible(std::uint8_t* out) const {
    for (int y = 0; y < kVisibleHeight; ++y) {
        const std::uint32_t row = start_ + static_cast<std::uint32_t>(y) * kRowBytes;
        for (int x = 0; x < kVisibleWidth; ++x) {
            out[y * kVisibleWidth + x] = At(row + static_cast<std::uint32_t>(x >> 2), x & 3);
        }
    }
}

void DrawPlanarSprite(Vga& vga, int x, int y, const std::uint8_t* data, std::uint32_t page) {
    std::uint32_t plane_base = static_cast<std::uint32_t>(y) * kRowBytes + page + (static_cast<std::uint32_t>(x) >> 2);
    int plane = x & 3;
    for (int k = 0; k < 4; ++k) {
        int columns = *data++;
        if (columns == 0) {
            return;
        }
        std::uint32_t column_address = plane_base;
        do {
            std::uint32_t offset = 0;
            int spans = *data++;
            do {
                offset += static_cast<std::uint32_t>(*data++) * kRowBytes;  // 건너뛸 줄
                int count = *data++;
                while (count-- > 0) {
                    vga.At(column_address + offset, plane) = *data++;
                    offset += kRowBytes;
                }
            } while (--spans & 0xFF);
            ++column_address;
        } while (--columns & 0xFF);
        // 플레인 마스크를 돌린다. 플레인 3 다음은 다음 주소의 플레인 0 이다.
        if (++plane == 4) {
            plane = 0;
            ++plane_base;
        }
    }
}

void DrawTile8(Vga& vga, int x, int y, const std::uint8_t* tile, std::uint32_t page) {
    const std::uint32_t base = static_cast<std::uint32_t>(y) * kRowBytes + (static_cast<std::uint32_t>(x) >> 2) + page;
    for (int plane = 0; plane < 4; ++plane) {
        std::uint32_t a = base;
        for (int row = 0; row < 8; ++row) {
            vga.At(a, plane) = *tile++;
            vga.At(a + 1, plane) = *tile++;
            a += kRowBytes;
        }
    }
}

void CopyRectWrapSource(Vga& vga, int x, int y, int w, int h, std::uint32_t dst_page, std::uint32_t src_page) {
    const std::uint32_t row_bytes = (static_cast<std::uint32_t>(w) >> 2) + 1;
    const std::uint32_t base = static_cast<std::uint32_t>(y) * kRowBytes + (static_cast<std::uint32_t>(x) >> 2);
    std::uint32_t dst = base + dst_page;
    std::uint32_t src = Wrap(base + src_page);
    for (int r = 0; r < h; ++r) {
        for (std::uint32_t i = 0; i < row_bytes; ++i) {
            vga.LatchCopy(dst + i, Wrap(src + i));
        }
        dst += kRowBytes;
        src = Wrap(src + kRowBytes);
    }
}

void CopyRectWrapDest(Vga& vga, int x, int y, int w, int h, std::uint32_t dst_page, std::uint32_t src_page) {
    const std::uint32_t row_bytes = static_cast<std::uint32_t>(w) >> 2;
    const std::uint32_t base = static_cast<std::uint32_t>(y) * kRowBytes + (static_cast<std::uint32_t>(x) >> 2);
    std::uint32_t dst = Wrap(base + dst_page);
    std::uint32_t src = base + src_page;
    for (int r = 0; r < h; ++r) {
        for (std::uint32_t i = 0; i < row_bytes; ++i) {
            vga.LatchCopy(Wrap(dst + i), src + i);
        }
        dst = Wrap(dst + kRowBytes);
        src += kRowBytes;
    }
}

}  // namespace protocoss::video

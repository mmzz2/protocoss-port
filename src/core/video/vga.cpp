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

void Vga::SetHiRes(bool on) {
    hires_on_ = on;
    hires_.assign(on ? static_cast<std::size_t>(kHiResWidth) * kHiResHeight : 0, 0);
}

void Vga::CaptureVisible(std::uint8_t* out) const {
    for (int y = 0; y < kVisibleHeight; ++y) {
        const std::uint32_t row = start_ + static_cast<std::uint32_t>(y) * kRowBytes;
        for (int x = 0; x < kVisibleWidth; ++x) {
            const int px = x + panning_;
            out[y * kVisibleWidth + x] = At(row + static_cast<std::uint32_t>(px >> 2), px & 3);
        }
    }
}

namespace {

// 플레인별 열 RLE 를 따라가며 칠할 픽셀마다 put(VRAM 칸, 그림 픽셀)을 부른다 (0x0002D11A 의 순서)
template <typename Put>
void WalkPlanarSprite(int x, int y, const std::uint8_t* data, std::uint32_t page, Put put) {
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
                    put(column_address + offset, plane, *data++);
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

}  // namespace

void DrawPlanarSprite(Vga& vga, int x, int y, const std::uint8_t* data, std::uint32_t page) {
    WalkPlanarSprite(x, y, data, page,
                     [&](std::uint32_t a, int plane, std::uint8_t c) { vga.At(a, plane) = c; });
}

void DrawPlanarSpriteRemapped(Vga& vga, int x, int y, const std::uint8_t* data, const std::uint8_t* table,
                              std::uint32_t page) {
    WalkPlanarSprite(x, y, data, page,
                     [&](std::uint32_t a, int plane, std::uint8_t c) { vga.At(a, plane) = table[c]; });
}

void DrawPlanarSpriteSolid(Vga& vga, int x, int y, const std::uint8_t* data, std::uint8_t color, std::uint32_t page) {
    WalkPlanarSprite(x, y, data, page, [&](std::uint32_t a, int plane, std::uint8_t) { vga.At(a, plane) = color; });
}

void ShadePlanarSprite(Vga& vga, int x, int y, const std::uint8_t* data, const std::uint8_t* table,
                       std::uint32_t page) {
    WalkPlanarSprite(x, y, data, page, [&](std::uint32_t a, int plane, std::uint8_t) {
        std::uint8_t& dst = vga.At(a, plane);
        dst = table[dst];
    });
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

void DrawMaskedTile8(Vga& vga, int x, int y, const std::uint8_t* tile, std::uint32_t page) {
    const std::uint32_t base = static_cast<std::uint32_t>(y) * kRowBytes + (static_cast<std::uint32_t>(x) >> 2) + page;
    for (int plane = 0; plane < 4; ++plane) {
        std::uint32_t a = base;
        for (int row = 0; row < 8; ++row) {
            if (tile[0] != 0xFF) {
                vga.At(a, plane) = tile[0];
            }
            if (tile[1] != 0xFF) {
                vga.At(a + 1, plane) = tile[1];
            }
            tile += 2;
            a += kRowBytes;
        }
    }
}

void DrawGlyph(Vga& vga, int x, int y, const std::uint8_t* glyph, int width, std::uint8_t color, std::uint32_t page) {
    // 원본은 플레인마다 한 줄의 비트를 4픽셀 간격으로 훑는다. 결과는 보통의 1비트 그림과 같다.
    const int stride = width / 8;
    for (int row = 0; row < 16; ++row) {
        for (int col = 0; col < width; ++col) {
            if (glyph[row * stride + col / 8] & (0x80 >> (col % 8))) {
                const int px = x + col;
                vga.At(static_cast<std::uint32_t>(y + row) * kRowBytes + page + static_cast<std::uint32_t>(px >> 2), px & 3) = color;
            }
        }
    }
}

void RemapRect(Vga& vga, int x, int y, int w, int h, const std::uint8_t* table, std::uint32_t page) {
    const std::uint32_t base = static_cast<std::uint32_t>(y) * kRowBytes + (static_cast<std::uint32_t>(x) >> 2) + page;
    for (int plane = 0; plane < 4; ++plane) {
        for (int c = 0; c < (w >> 2); ++c) {
            for (int r = 0; r < h; ++r) {
                std::uint8_t& p = vga.At(base + static_cast<std::uint32_t>(c) + static_cast<std::uint32_t>(r) * kRowBytes, plane);
                p = table[p];
            }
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

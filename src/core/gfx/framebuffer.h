// 원본 게임 화면과 같은 320x200 8비트 인덱스 프레임버퍼와 256색 팔레트.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace protocoss::gfx {

inline constexpr int kScreenWidth = 320;
inline constexpr int kScreenHeight = 200;

struct Color {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

class Palette {
public:
    static constexpr std::size_t kVgaPaletteBytes = 256 * 3;

    // VGA DAC 형식(성분당 6비트, 0~63)의 768바이트 팔레트를 읽는다.
    void LoadVga6(const std::uint8_t* data);

    const Color& operator[](std::size_t index) const { return colors_[index]; }
    Color& operator[](std::size_t index) { return colors_[index]; }

private:
    std::array<Color, 256> colors_{};
};

class Framebuffer {
public:
    Framebuffer() : pixels_(static_cast<std::size_t>(kScreenWidth) * kScreenHeight, 0) {}

    void Clear(std::uint8_t index);
    // 크기를 바꾼다 (엔딩의 640x480). 같으면 그대로.
    void Resize(int width, int height);
    int Width() const { return width_; }
    int Height() const { return height_; }

    std::uint8_t* Pixels() { return pixels_.data(); }
    const std::uint8_t* Pixels() const { return pixels_.data(); }

    // 팔레트를 적용해 0x00RRGGBB 32비트 픽셀로 변환한다. pitch는 바이트 단위.
    void ConvertToXrgb8888(const Palette& palette, void* dst, int pitch) const;

private:
    int width_ = kScreenWidth;
    int height_ = kScreenHeight;
    std::vector<std::uint8_t> pixels_;
};

}  // namespace protocoss::gfx

// 그림 묶음 (docs/formats/sprite.md)
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace protocoss::formats {

class ImageBank {
public:
    // u32 개수, u32 오프셋 x n, u32 데이터 크기, 데이터 (IMG, MONSTER/EFFECT/BAT-MENU/SMALL.SPR)
    static std::optional<ImageBank> FromCounted(std::vector<std::uint8_t> file);
    // u32 오프셋 x count, 데이터 (PRESS.IMG, EXTRA.SPR, PEOPLE 의 인물 하나)
    static std::optional<ImageBank> FromSet(std::vector<std::uint8_t> file, std::size_t count = 12);
    // u32 크기, 그림 하나 (TIMETL.IMG)
    static std::optional<ImageBank> FromSingle(std::vector<std::uint8_t> file);

    std::size_t Count() const { return begin_.size(); }
    // 항목 i 의 시작. 원본처럼 끝을 모르고 그리므로 시작 포인터만 쓴다.
    const std::uint8_t* Item(std::size_t i) const { return data_.data() + begin_[i]; }
    std::size_t ItemSize(std::size_t i) const { return end_[i] - begin_[i]; }

private:
    std::vector<std::uint8_t> data_;
    std::vector<std::size_t> begin_, end_;
};

// 낱장 그림을 풀어 확인할 때 쓰는 비트맵 (투명은 transparent=true)
struct Bitmap {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    std::vector<std::uint8_t> opaque;  // 1 = 칠한 픽셀
};

// 플레인별 열 RLE 그림을 비트맵으로 푼다 (검증·도구용. 게임 화면은 video::DrawPlanarSprite 로 그린다).
// headered 면 u16 폭, u16 높이 머리가 앞에 있다. 데이터가 모자라면 nullopt.
std::optional<Bitmap> DecodePlanar(const std::uint8_t* data, std::size_t size, bool headered,
                                   std::size_t* consumed = nullptr);

}  // namespace protocoss::formats

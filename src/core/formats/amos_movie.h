// 엔딩 동영상 GRP/END.MOV ("AMOS MOVE FILE"). 원본 ENDING.EXE 의 재생기 (0x00010B9C, 프레임 0x000109C4).
//
//   +0x00 u32 ?   +0x04 u16 프레임 수   +0x06 u16 너비   +0x08 u16 높이   +0x0A u16 프레임 간격 (ms)
//   +0x1A "AMOS MOVE FILE\0" (15)  -> +0x29 부터 프레임
//
// 프레임과 조각은 Autodesk FLC 와 같다 (프레임: u32 크기, u16 0xF1FA, u16 조각 수, 8 여분 / 조각: u32 크기, u16 종류).
// 다른 점: LC (12) 는 반복 패킷 없이 언제나 바이트를 그대로 옮긴다 (원본 0x00010518). 자세한 것은 docs/formats/cutscene.md.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace protocoss::formats {

class AmosMovie {
public:
    static std::optional<AmosMovie> Parse(std::vector<std::uint8_t> file);

    int FrameCount() const { return frames_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    int FrameMs() const { return speed_; }

    // 다음 프레임을 pixels (너비 x 높이) 위에 그린다. 팔레트 조각이 있으면 palette (6비트 768) 를 고치고
    // palette_changed 를 켠다. 프레임이 더 없거나 깨졌으면 false.
    bool NextFrame(std::uint8_t* pixels, std::array<std::uint8_t, 768>& palette, bool& palette_changed);

private:
    void Chunk(int type, const std::uint8_t* p, const std::uint8_t* end, std::uint8_t* pixels,
               std::array<std::uint8_t, 768>& palette, bool& palette_changed) const;

    std::vector<std::uint8_t> file_;
    int frames_ = 0, width_ = 0, height_ = 0, speed_ = 0;
    std::size_t pos_ = 0;
    int produced_ = 0;
};

}  // namespace protocoss::formats

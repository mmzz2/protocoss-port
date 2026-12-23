// VIS 애니메이션 (docs/formats/vis.md)
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace protocoss::formats {

class Vis {
public:
    static constexpr int kWidth = 320;
    static constexpr int kHeight = 200;
    static constexpr std::size_t kScreenBytes = kWidth * kHeight;

    static std::optional<Vis> Parse(std::vector<std::uint8_t> file);

    int FrameCount() const { return frame_count_; }
    // 6비트 VGA 팔레트 768바이트
    const std::uint8_t* Palette() const { return file_.data() + 7; }

    // 다음 프레임을 screen(64000바이트) 위에 덧그린다. 프레임이 더 없으면 false.
    bool NextFrame(std::uint8_t* screen);
    void Rewind();

    // 손상된 프레임을 만난 적이 있는가 (그 프레임은 거기까지만 그린다)
    bool Truncated() const { return truncated_; }

private:
    bool LoadBlock(std::size_t index);

    std::vector<std::uint8_t> file_;
    int block_count_ = 0;
    int frame_count_ = 0;
    std::vector<std::uint32_t> block_offsets_;

    // 재생 상태
    std::size_t block_ = 0;
    int produced_ = 0;
    int frame_in_block_ = 0;
    int frames_in_block_ = 0;
    std::size_t sizes_at_ = 0;    // 블록의 프레임 크기 표 위치
    std::size_t stream_at_ = 0;   // 블록 데이터 시작
    std::size_t stream_end_ = 0;
    std::size_t cursor_ = 0;      // 다음 프레임 위치
    bool truncated_ = false;
};

// #4.VIS 파노라마: 8x200 띠를 이어 붙인 그림. pixels 는 행 우선 width x 200.
struct Panorama {
    int width = 0;
    std::vector<std::uint8_t> pixels;
    std::array<std::uint8_t, 768> palette{};
};
std::optional<Panorama> DecodePanorama(const std::vector<std::uint8_t>& file);

}  // namespace protocoss::formats

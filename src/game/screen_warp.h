// 화면을 네 조각(160x100)으로 떠서 조각마다 기울이며 늘이거나 줄이는 효과 (PROTOCOS.EXE 0x00024810 ~ 0x00025038).
// 필드에서 전투가 시작될 때 (0x0001217C, 조각이 안쪽으로 줄어든다) 와 전투 화면이 나타날 때
// (0x000618CA, 조각이 갈라지며 사라진다) 쓴다.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "core/video/vga.h"

namespace protocoss::game {

class ScreenWarp {
public:
    // 0x000248C4: 페이지에서 네 조각을 뜬다 ((16,16), (176,16), (16,116), (176,116))
    void Grab(const video::Vga& vga, std::uint32_t page);
    // 0x00024E94: 갈라지는 시작 모양 / 0x00024DE4: 화면 그대로
    void SetShatter();
    void SetWhole();
    // 0x000249C8 x 4: 지금 모양으로 캔버스에 그린다
    void RenderAll();
    // 0x00025038(d): 갈라지며 줄어든다. 계속하면 true
    bool StepShatter(int d);
    // 0x00024F4C(d): 안쪽으로 줄어든다. 마지막 조각 그리기 결과를 돌려준다
    bool StepShrink(int d);
    void Clear() { canvas_.fill(0); }                 // 0x0002CA50
    void CopyTo(video::Vga& vga, std::uint32_t page) const;  // 0x0002CDDD

private:
    bool Render(int n, int dir);  // 0x000249C8

    struct Quad {
        int v[8] = {};  // 0x0007E200 + n x 0x24: [0]..[7]
        std::array<std::uint8_t, 16000> pixels{};
    };
    std::array<Quad, 4> q_{};
    std::array<std::uint8_t, 64000> canvas_{};  // 0x0007E29C
    std::array<int, 320> path_x_{};             // 0x0007E298
    std::array<int, 320> path_y_{};             // 0x0007E294
};

}  // namespace protocoss::game

// 메뉴 입력 (PROTOCOS.EXE 0x000148B4).
//
// 메뉴 화면이 한 번 돌 때마다 부른다. 돌려주는 값은 DOS 스캔코드다:
//   0x48 위, 0x50 아래, 0x4B 왼쪽, 0x4D 오른쪽, 0x39 스페이스, 0x1C 엔터, 0x01 취소(Esc 또는 Ctrl), 0 없음.
// 방향키는 처음 누를 때 바로 한 번 나오고, 계속 누르고 있으면 14번째 호출부터 9번마다 다시 나온다.
#pragma once

#include <cstdint>

#include "core/input/keyboard.h"

namespace protocoss::game {

class MenuKey {
public:
    int Poll(input::Keyboard& kb);

private:
    // 누르고 있는 방향 하나를 따라가며 반복 간격을 센다.
    int Follow(input::Keyboard& kb, std::uint8_t self, std::uint8_t opposite, const std::uint8_t (&order)[3]);

    std::uint8_t current_ = 0;  // 0x0007B829
    std::uint8_t counter_ = 0;  // 0x0007B828
};

}  // namespace protocoss::game

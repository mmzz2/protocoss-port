#include "game/menu_key.h"

namespace protocoss::game {

namespace {

using input::scan::kDown;
using input::scan::kLeft;
using input::scan::kRight;
using input::scan::kUp;

constexpr int kRepeatDelay = 13;   // 이 횟수를 넘으면 반복
constexpr int kRepeatRestart = 5;  // 반복 뒤 카운터 값 (그래서 이후 9번마다)

// 상태표 칸(확장 키) -> 돌려주는 스캔코드
int Result(std::uint8_t key) { return key & 0x7F; }

}  // namespace

int MenuKey::Follow(input::Keyboard& kb, std::uint8_t self, std::uint8_t opposite,
                    const std::uint8_t (&order)[3]) {
    int result = 0;
    if (kb.Down(opposite)) {
        counter_ = 0;
    } else {
        bool any = false;
        for (std::uint8_t key : order) {
            if (kb.Down(key)) {
                any = true;
                if (++counter_ > kRepeatDelay) {
                    counter_ = kRepeatRestart;
                    result = Result(key);
                }
                break;
            }
        }
        if (!any) {
            current_ = 0;
            counter_ = 0;
        }
    }
    if (!kb.Down(self)) {
        current_ = static_cast<std::uint8_t>(result);
    }
    return result;
}

int MenuKey::Poll(input::Keyboard& kb) {
    int result = 0;
    switch (current_) {
        case 0:
            counter_ = 0;
            if (kb.Down(kUp)) {
                result = 0x48;
            } else if (kb.Down(kDown)) {
                result = 0x50;
            } else if (kb.Down(kLeft)) {
                result = 0x4B;
            } else if (kb.Down(kRight)) {
                result = 0x4D;
            }
            current_ = static_cast<std::uint8_t>(result);
            break;
        case 0x48: {
            static constexpr std::uint8_t order[3] = {kLeft, kRight, kUp};
            result = Follow(kb, kUp, kDown, order);
            break;
        }
        case 0x4B: {
            static constexpr std::uint8_t order[3] = {kUp, kDown, kLeft};
            result = Follow(kb, kLeft, kRight, order);
            break;
        }
        case 0x4D: {
            static constexpr std::uint8_t order[3] = {kUp, kDown, kRight};
            result = Follow(kb, kRight, kLeft, order);
            break;
        }
        case 0x50: {
            static constexpr std::uint8_t order[3] = {kLeft, kRight, kDown};
            result = Follow(kb, kDown, kUp, order);
            break;
        }
        default:
            break;
    }
    // 뒤에 확인하는 키가 앞의 결과를 덮어쓴다.
    if (kb.Take(input::scan::kSpace)) {
        current_ = counter_ = 0;
        result = 0x39;
    }
    if (kb.Take(input::scan::kEnter)) {
        current_ = counter_ = 0;
        result = 0x1C;
    }
    const bool esc = kb.Take(input::scan::kEsc);
    const bool ctrl = kb.Take(input::scan::kCtrl);
    if (esc || ctrl) {
        current_ = counter_ = 0;
        result = 1;
    }
    return result;
}

}  // namespace protocoss::game

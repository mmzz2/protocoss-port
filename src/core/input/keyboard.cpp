#include "core/input/keyboard.h"

namespace protocoss::input {

bool IsLatchedKey(std::uint8_t code) {
    // 메뉴 입력(PROTOCOS.EXE 0x000148B4)이 읽고 지우는 키
    return code == scan::kSpace || code == scan::kEnter || code == scan::kEsc || code == scan::kCtrl;
}

void Keyboard::Release(std::uint8_t code) {
    if (!IsLatchedKey(code)) {
        state_[code].store(0, std::memory_order_relaxed);
    }
}

void Keyboard::ReleaseAll() {
    for (int code = 0; code < 256; ++code) {
        Release(static_cast<std::uint8_t>(code));
    }
}

}  // namespace protocoss::input

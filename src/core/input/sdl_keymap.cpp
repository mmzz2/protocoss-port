#include "core/input/sdl_keymap.h"

namespace protocoss::input {

std::uint8_t ToDosScancode(SDL_Scancode sc) {
    // 글자 키 (세트 1 배열)
    static constexpr std::uint8_t kLetters[26] = {
        0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,  // A..M
        0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C,  // N..Z
    };
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) {
        return kLetters[sc - SDL_SCANCODE_A];
    }
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) {
        return static_cast<std::uint8_t>(0x02 + (sc - SDL_SCANCODE_1));
    }
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F10) {
        return static_cast<std::uint8_t>(0x3B + (sc - SDL_SCANCODE_F1));
    }
    switch (sc) {
        case SDL_SCANCODE_0: return 0x0B;
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_AC_BACK: return 0x01;  // 안드로이드 뒤로 가기
        case SDL_SCANCODE_MINUS: return 0x0C;
        case SDL_SCANCODE_EQUALS: return 0x0D;
        case SDL_SCANCODE_BACKSPACE: return 0x0E;
        case SDL_SCANCODE_TAB: return 0x0F;
        case SDL_SCANCODE_RETURN: return 0x1C;
        case SDL_SCANCODE_KP_ENTER: return 0x1C;  // 원본은 0x1C 칸만 본다
        case SDL_SCANCODE_LCTRL: return 0x1D;
        case SDL_SCANCODE_RCTRL: return 0x1D;
        case SDL_SCANCODE_LSHIFT: return 0x2A;
        case SDL_SCANCODE_RSHIFT: return 0x36;
        case SDL_SCANCODE_LALT: return 0x38;
        case SDL_SCANCODE_RALT: return 0x38;
        case SDL_SCANCODE_SPACE: return 0x39;
        case SDL_SCANCODE_F11: return 0x57;
        case SDL_SCANCODE_F12: return 0x58;
        case SDL_SCANCODE_UP: return 0xC8;
        case SDL_SCANCODE_LEFT: return 0xCB;
        case SDL_SCANCODE_RIGHT: return 0xCD;
        case SDL_SCANCODE_DOWN: return 0xD0;
        case SDL_SCANCODE_HOME: return 0xC7;
        case SDL_SCANCODE_END: return 0xCF;
        case SDL_SCANCODE_PAGEUP: return 0xC9;
        case SDL_SCANCODE_PAGEDOWN: return 0xD1;
        case SDL_SCANCODE_INSERT: return 0xD2;
        case SDL_SCANCODE_DELETE: return 0xD3;
        default: return 0;
    }
}

}  // namespace protocoss::input

// SDL 키 -> DOS 스캔코드 (세트 1, 확장 키는 | 0x80). 대응이 없으면 0.
#pragma once

#include <SDL3/SDL_scancode.h>

#include <cstdint>

namespace protocoss::input {

std::uint8_t ToDosScancode(SDL_Scancode sc);

}  // namespace protocoss::input

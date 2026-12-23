// 필드: 메인 루프 한 바퀴 (PROTOCOS.EXE 0x00013148).
#include <SDL3/SDL.h>

#include "core/input/keyboard.h"
#include "game/engine.h"
#include "game/field.h"

namespace protocoss::game {

void Field::Frame() {
    auto& kb = e_.Keyboard();
    // 엔터: 메뉴 (0x00018DCC, 5단계). 한 칸을 다 걸은 뒤에만 연다.
    if (kb.Take(input::scan::kEnter) && step_ == 0) {
        SDL_Log("field: menu is not implemented yet");
    }
    // 스페이스: 바라보는 칸을 조사하고, 앞의 인물에게 말을 건다.
    if (kb.Take(input::scan::kSpace) && step_ == 0) {
        CheckInspect();
        TalkToPerson();
    }
    UpdatePeople();
    UpdatePlayer();
    ScrollMove(dir_);
    UpdateTileAnimation();
    DrawSprites();
    FlipPanned();
    RestoreSprites();
    // 무작위 전투 (0x0001303C) 는 6단계에서 옮긴다.
}

}  // namespace protocoss::game

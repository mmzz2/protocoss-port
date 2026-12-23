// 필드: 메인 루프 한 바퀴 (PROTOCOS.EXE 0x00013148).
#include <SDL3/SDL.h>

#include "core/input/keyboard.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"

namespace protocoss::game {

void Field::Frame() {
    auto& kb = e_.Keyboard();
    // 엔터: 메뉴 (0x00018DCC). 한 칸을 다 걸은 뒤에만 연다.
    if (kb.Take(input::scan::kEnter) && step_ == 0 && menu_) {
        menu_();
        step_ = 0;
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

bool Field::TakeTileTick() {
    const bool on = tick_tiles_;
    tick_tiles_ = false;
    return on;
}

// 0x00016E78
bool Field::FacingInspectCell() const {
    const int base_x = (player_x_ >> 3) + scroll_x_;
    int x = base_x - 1;
    int y = scroll_y_ + (player_y_ >> 3);
    if (frame_ < 4) {
        if (frame_ == 0) {
            --y;
        }
    } else if (frame_ < 5) {
        x = base_x + 1;
    } else if (frame_ > 7) {
        if (frame_ < 9) {
            ++y;
        } else if (frame_ == 12) {
            x = base_x - 3;
        }
    }
    return (CellByte(x + Row(y), 2) & 0x04) != 0;
}

void Field::StoreToState() {
    if (!state_) {
        return;
    }
    state_->SetMem32(0x7E03C, area_);
    state_->SetMem32(0x7D7F8, map_index_);
    state_->SetMem32(0x7D7FC, scroll_x_);
    state_->SetMem32(0x7D800, scroll_y_);
    state_->SetMem32(0x7E1E4, player_x_);
    state_->SetMem32(0x7E1E8, player_y_);
    state_->Mem8(0x7E1F8) = static_cast<std::uint8_t>(dir_);
    state_->Mem8(0x7E1FB) = static_cast<std::uint8_t>(layer_);
    state_->Mem8(0x7E1FC) = static_cast<std::uint8_t>(frame_);
    state_->Var(4) = static_cast<std::uint16_t>(music_ < 0 ? 0 : music_);  // 0x0007E2A8
    state_->Var(297) = static_cast<std::uint16_t>(speed_);                 // 0x0007E4F2 <- 0x0007E510
}

}  // namespace protocoss::game

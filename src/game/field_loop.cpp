// 필드: 메인 루프 한 바퀴 (PROTOCOS.EXE 0x00013148).
#include <SDL3/SDL.h>

#include "core/input/keyboard.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/battle.h"
#include "game/game_state.h"
#include "game/screen_warp.h"

namespace protocoss::game {

void Field::Frame() {
    auto& kb = e_.Keyboard();
    // 무작위 전투 (0x00013148 앞부분): 걷기 시작하면 세고, 칸에 멈춰 서면 확인한다
    if (step_ != 0 && encounter_walk_ == 0 && encounter_on_) {
        encounter_walk_ = 1;
    }
    if (step_ == 0 && encounter_on_) {
        CheckEncounter();
    }
    // 엔터: 메뉴 (0x00018DCC). 한 칸을 다 걸은 뒤에만 연다. 메뉴 동안은 걸음을 세지 않는다.
    if (kb.Take(input::scan::kEnter)) {
        if (encounter_walk_ == 1) {
            encounter_walk_ = 2;
        }
        if (step_ == 0 && menu_) {
            menu_();
            step_ = 0;
        }
        if (encounter_walk_ == 2) {
            encounter_walk_ = 1;
        }
    }
    // 스페이스: 바라보는 칸을 조사하고, 앞의 인물에게 말을 건다.
    if (kb.Take(input::scan::kSpace) && step_ == 0) {
        CheckInspect();
        TalkToPerson();
    }
    // 치트: 걸어 둔 타나토스의 구슬을 스크립트의 획득 명령(0x11)과 같은 알림으로 준다. 알림은 마지막 장면의
    // 어두운 띠를 보이는 페이지에 남기므로, 원본 스크립트가 0x11 다음에 언제나 부르는 대화창 닫기(0x18)로
    // 두 페이지를 다 지운다 (빠뜨리면 띠가 한 페이지에만 남아 깜빡인다).
    if (step_ == 0 && e_.TakeOrbGift()) {
        GainNotice(kOrbGiftWeapon, 1, 1);
        CloseTextBox();
    }
    UpdatePeople();
    UpdatePlayer();
    ScrollMove(dir_);
    UpdateTileAnimation();
    DrawSprites();
    FlipPanned();
    RestoreSprites();
}

// 0x000124B4: 걸음이 다 되었으면 선 칸의 무리를 꺼내 (칸은 비운다) 싸운다
void Field::CheckEncounter() {
    if (encounter_steps != 0 || !battle_) {
        return;
    }
    const int at = (player_x_ >> 3) + scroll_x_ - 1 + (scroll_y_ + (player_y_ >> 3)) * width_;
    if (at < 0 || static_cast<std::size_t>(at) >= encounter_grid_.size()) {
        return;
    }
    const int group = encounter_grid_[static_cast<std::size_t>(at)];
    if (group == -1) {
        return;
    }
    encounter_grid_[static_cast<std::size_t>(at)] = -1;
    // 원본 데이터에 빈 무리를 가리키는 칸이 있다 (지역 4 맵 1 의 두 칸이 무리 226). 원본은 거기서 게임을
    // 끝내고 DOS 로 나가지만 포트는 싸우지 않고 지나간다.
    if (!MonsterGroupExists(e_, group)) {
        SDL_Log("field: encounter cell points to empty monster group %d, skipped", group);
        return;
    }
    // 치트: 전투 칸을 2·4·8 번에 한 번만 싸우고 나머지는 그냥 지나간다. 난수를 쓰지 않아 원본의
    // 난수 흐름이 그대로다.
    const int level = EncounterLevel(e_.Cheats());
    if (level > 0 && ++encounter_count_ % (1 << level) != 0) {
        return;
    }
    EncounterSpin();
    battle_(group, 0);
}

// 0x0001217C: 화면이 네 조각으로 안쪽으로 줄어드는 동안 주인공이 돈다 (PEOPLE 0xB4 의 12프레임)
void Field::EncounterSpin() {
    auto& vga = e_.Vga();
    const formats::ImageBank spin = LoadPeopleSet(0xB4);
    ScreenWarp warp;
    warp.Grab(vga, e_.DrawAt());
    warp.SetWhole();
    warp.RenderAll();
    e_.PlaySfx(0x0E);
    bool more = true;
    for (int k = 0; k < 12; ++k) {
        warp.Clear();
        if (more) {
            more = warp.StepShrink(0x11);
        }
        warp.CopyTo(vga, e_.DrawAt());
        video::DrawPlanarSprite(vga, player_x_ + pan_px_, player_y_, spin.Item(static_cast<std::size_t>(k)), e_.DrawAt());
        e_.Flip();
    }
    warp.Clear();
    warp.CopyTo(vga, e_.DrawAt());
    e_.Flip();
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

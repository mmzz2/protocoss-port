#include "game/scenes/title.h"

#include "game/engine.h"
#include "game/menu_key.h"

namespace protocoss::game {

namespace {

// STATMENU.IMG 안의 그림 번호
constexpr int kBackground = 0;
constexpr int kNewStartFrames = 1;   // 1..6: NEW START 강조
constexpr int kContinueFrames = 7;   // 7..12: CONTINUE 강조
constexpr int kCursorFrames = 13;    // 13..17: 보석 커서

// 효과음 번호 (E00nn.EFF)
constexpr int kSfxMove = 12;
constexpr int kSfxSelect = 8;
constexpr int kSfxSparkle = 7;

// 메뉴 연출 상태 (0x0001D330 의 인자)
enum class MenuState { kNewStart = 0, kContinue = 1, kNewStartChosen = 2, kContinueChosen = 3 };

struct MenuLayout {
    int image;            // 첫 강조 그림
    int x, y;             // 강조 그림 위치
    int cursor_x, cursor_y;
    int highlight_frames; // 강조 그림을 바꿔 가며 보이는 프레임 수
    int cursor_frames;    // 그다음 커서를 바꿔 가며 보이는 프레임 수
};

MenuLayout Layout(MenuState s) {
    const bool cont = s == MenuState::kContinue || s == MenuState::kContinueChosen;
    const bool chosen = s == MenuState::kNewStartChosen || s == MenuState::kContinueChosen;
    MenuLayout l{};
    l.image = cont ? kContinueFrames : kNewStartFrames;
    l.x = cont ? 0x78 : 0x74;
    l.y = cont ? 0xBE : 0xA8;
    l.cursor_x = 0x57;
    l.cursor_y = cont ? 0xBA : 0xA4;
    l.highlight_frames = chosen ? 6 : 1;
    l.cursor_frames = chosen ? 5 : 0;
    return l;
}

// 한 프레임: 그리는 페이지에 강조 그림과 커서를 그리고 넘긴 뒤, 새 그리는 페이지를 깨끗한 배경으로 되돌린다.
void ShowFrame(Engine& e, const MenuLayout& l, int image, int cursor) {
    e.DrawImage(l.x, l.y, static_cast<std::size_t>(image), e.draw);
    e.DrawImage(l.cursor_x, l.cursor_y, static_cast<std::size_t>(cursor), e.draw);
    e.Flip();
}

void RestoreDrawPage(Engine& e) {
    video::CopyRectWrapSource(e.Vga(), 0x10, 0x10, 0x140, 200, e.draw, e.clean);
}

// 0x0001D330
void AnimateMenu(Engine& e, MenuState state) {
    const MenuLayout l = Layout(state);
    for (int i = 0; i < l.highlight_frames; ++i) {
        ShowFrame(e, l, l.image + i, kCursorFrames);
        RestoreDrawPage(e);
        e.Delay(2);
    }
    for (int i = 0; i < l.cursor_frames; ++i) {
        ShowFrame(e, l, l.image, kCursorFrames + i);
        if (i == 3) {
            e.PlaySfx(kSfxSparkle);
        }
        RestoreDrawPage(e);
        e.Delay(2);
    }
    if (l.cursor_frames != 0) {
        ShowFrame(e, l, l.image, kCursorFrames);
        RestoreDrawPage(e);
    }
}

}  // namespace

TitleChoice RunTitle(Engine& e) {
    e.FadeOut();
    e.ResetPages();
    e.LoadImageBank("STATMENU.IMG");
    // 배경을 보이는 페이지에 그리고 나머지 두 페이지로 복사한다.
    e.DrawImage(0x10, 0x10, kBackground, e.shown);
    video::CopyRectWrapSource(e.Vga(), 0x10, 0x10, 0x140, 200, e.draw, e.shown);
    video::CopyRectWrapDest(e.Vga(), 0x10, 0x10, 0x140, 200, e.clean, e.shown);

    MenuKey keys;
    int selected = 0;
    AnimateMenu(e, MenuState::kNewStart);
    e.FadeIn();
    while (true) {
        AnimateMenu(e, selected == 0 ? MenuState::kNewStart : MenuState::kContinue);
        const int key = keys.Poll(e.Keyboard());
        if (key == 0x01) {
            e.PlaySfx(kSfxSelect);
            e.FadeOut();
            return TitleChoice::kQuit;  // 포트: 앱을 끝낸다
        }
        if (key == 0x39 || key == 0x1C) {
            e.PlaySfx(kSfxSelect);
            break;
        }
        if (key == 0x48 || key == 0x50) {
            selected = selected == 0 ? 1 : 0;
            e.PlaySfx(kSfxMove);
        }
    }
    AnimateMenu(e, selected == 0 ? MenuState::kNewStartChosen : MenuState::kContinueChosen);
    return selected == 0 ? TitleChoice::kNewStart : TitleChoice::kContinue;
}

}  // namespace protocoss::game

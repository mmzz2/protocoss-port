// 필드: 대화창 (스크립트 0x03 대사, 0x18 닫기, 0x19 열기).
//
// 대사 문자열의 제어 기호 (0x0001F8B0):
//   /[n Sp 이름]  말하는 사람. n = 타자음 효과음 번호, Sp = 초상화 번호(COMMON.IMG, 없으면 이름만)
//   /N            줄바꿈
//   /D            스페이스를 기다린 뒤, 다음이 기호가 아니면 둘째 줄을 첫째 줄로 올린다
//   /E            스페이스를 기다린 뒤 끝
// 그 밖의 글자는 한 프레임에 한 글자(한글은 두 바이트)씩 나타나며 타자음을 낸다.
#include <cstdlib>

#include "core/input/keyboard.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"

namespace protocoss::game {

namespace {

constexpr int kBoxX = 0x10, kBoxY = 0x96, kBoxW = 0x140, kBoxRows = 0x28;
constexpr int kNameY = 0x86;
constexpr int kTextX = 0x1E, kTextY = 0x9B;
constexpr int kPortraitY = 0x4E;
constexpr std::uint8_t kNameColor = 1;
constexpr std::uint8_t kTextColor = 0xFF;

// 대화창이 열리고 닫히는 5단계 (y, 높이). 0x000107B0, 0x000107D8
constexpr int kBoxStepY[5] = {170, 165, 160, 155, 150};
constexpr int kBoxStepH[5] = {1, 10, 20, 30, 40};

int ParseNumber(const std::string& s, std::size_t& i) {
    int v = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        v = v * 10 + (s[i] - '0');
        ++i;
    }
    return v;
}

}  // namespace

void Field::OverlayBegin() {
    UpdatePeople();
    UpdateTileAnimation();
    DrawCurrent();
}

void Field::OverlayEnd(int restore_x, int restore_y, int restore_w, int restore_h) {
    e_.Flip();
    RestoreCurrent();
    video::CopyRectWrapSource(e_.Vga(), restore_x, restore_y, restore_w, restore_h, e_.draw + e_.scroll, e_.clean + e_.scroll);
}

std::uint32_t Field::DrawPage() const { return static_cast<std::uint32_t>(e_.draw + e_.scroll); }

// 0x000133E0
void Field::OpenTextBox() {
    shade_table_ = tileset_->extra.data() + 4 * 256;
    for (int i = 0; i < 5; ++i) {
        OverlayBegin();
        video::RemapRect(e_.Vga(), kBoxX, kBoxStepY[i], kBoxW, kBoxStepH[i], shade_table_, DrawPage());
        OverlayEnd(0x10, 0x96, 0x140, 0x32);
    }
}

// 0x000132A4
void Field::CloseTextBox() {
    for (int i = 4; i >= 0; --i) {
        OverlayBegin();
        video::RemapRect(e_.Vga(), kBoxX, kBoxStepY[i], kBoxW, kBoxStepH[i], shade_table_, DrawPage());
        e_.Flip();
        RestoreCurrent();
        video::CopyRectWrapSource(e_.Vga(), 0, 0x96, 0x150, 0x32, DrawPage(), static_cast<std::uint32_t>(e_.clean + e_.scroll));
        video::CopyRectWrapSource(e_.Vga(), 0x1E, 0x3C, 0x5A, 0x5A, DrawPage(), static_cast<std::uint32_t>(e_.clean + e_.scroll));
    }
    DrawCurrent();
    e_.Flip();
    RestoreCurrent();
    video::CopyRectWrapSource(e_.Vga(), 0, 0x96, 0x150, 0x38, DrawPage(), static_cast<std::uint32_t>(e_.clean + e_.scroll));
}

// 초상화와 이름이 왼쪽에서 들어온다 (0x0001F73C) / 나간다 (0x0001F5E4).
void Field::SlidePortrait(const std::string& name, int portrait, bool entering) {
    const int length = static_cast<int>(name.size());
    const int frames = entering ? length + (portrait < 0 ? 2 : 12) : length + (portrait < 0 ? 4 : 14);
    int x = entering ? length * -8 + 0x10 : 0x1E;
    for (int i = 0; i < frames; ++i) {
        OverlayBegin();
        video::RemapRect(e_.Vga(), kBoxX, kBoxY, kBoxW, kBoxRows, shade_table_, DrawPage());
        if (portrait < 0) {
            e_.DrawTextShadow(x, kNameY, name, kNameColor, DrawPage());
        } else {
            if (x >= 0) {
                e_.DrawPortrait(x, kPortraitY, portrait, DrawPage());
            }
            e_.DrawTextShadow(x + 0x50, kNameY, name, kNameColor, DrawPage());
        }
        OverlayEnd(0, 0x4E, 0x150, 0x70);
        if (entering) {
            x = std::min(x + 8, 0x1E);
        } else {
            x -= 8;
        }
    }
}

// 0x0001F8B0
void Field::Say(const std::string& text) {
    auto& kb = e_.Keyboard();
    e_.ClearKeys();
    OpenTextBox();
    enum class State { kTyping, kWaitPage, kWaitEnd, kScrolling };
    State state = State::kTyping;
    std::string shown;          // 화면에 나온 글 (0x0007E140)
    std::size_t line_start = 0; // 둘째 줄이 시작되는 곳 (local_34)
    int line_length = 0;        // 지금 줄의 바이트 수 (local_3c)
    int scroll = 0;             // 줄 올리기 남은 픽셀 (local_40)
    int sound = 0;              // 타자음 (local_2c)
    int portrait = -1;          // local_28
    std::string name;           // 0x00077690
    std::size_t i = 0;
    bool running = true;
    while (running) {
        if (state == State::kTyping) {
            if (i >= text.size()) {
                state = State::kWaitEnd;  // 끝 기호 없이 끝난 문자열
            } else if (static_cast<std::uint8_t>(text[i]) == '/') {
                const char code = i + 1 < text.size() ? text[i + 1] : 0;
                std::size_t next = i + 2;
                if (code == 'D') {
                    state = State::kWaitPage;
                } else if (code == 'E') {
                    state = State::kWaitEnd;
                } else if (code == 'N') {
                    shown += "/N";
                    line_start = shown.size();
                    line_length = 0;
                } else if (code == '[') {
                    if (!name.empty()) {
                        SlidePortrait(name, portrait, false);
                    }
                    std::size_t p = i + 2;
                    sound = ParseNumber(text, p);
                    if (p < text.size() && text[p] == 'S') {
                        ++p;
                        portrait = ParseNumber(text, p);
                    } else {
                        portrait = -1;
                    }
                    name.clear();
                    while (p < text.size() && text[p] != ']') {
                        name += text[p++];
                    }
                    shown.clear();
                    SlidePortrait(name, portrait, true);
                    next = p + 1;
                }
                i = next;
            } else if (static_cast<std::uint8_t>(text[i]) < 0x80) {
                shown += text[i++];
                ++line_length;
                e_.PlaySfx(sound);
            } else {
                shown += text[i];
                if (i + 1 < text.size()) {
                    shown += text[i + 1];
                }
                i += 2;
                line_length += 2;
                e_.PlaySfx(sound);
            }
        } else if (kb.Down(input::scan::kSpace)) {
            if (state == State::kWaitPage) {
                if (i < text.size() && text[i] == '/') {
                    kb.Take(input::scan::kSpace);
                    state = State::kTyping;
                } else {
                    // 둘째 줄을 첫째 줄로 올리고, 아래에서 16픽셀 올라오게 한다.
                    shown = shown.substr(line_start, static_cast<std::size_t>(line_length)) + "/N";
                    line_start = shown.size();
                    line_length = 0;
                    state = State::kScrolling;
                    scroll = 0x10;
                }
            } else if (state == State::kWaitEnd) {
                running = false;
                kb.Take(input::scan::kSpace);
            } else if (state == State::kScrolling) {
                if (scroll == 0) {
                    kb.Take(input::scan::kSpace);
                    state = State::kTyping;
                } else {
                    scroll -= 4;
                }
            }
        }
        OverlayBegin();
        video::RemapRect(e_.Vga(), kBoxX, kBoxY, kBoxW, kBoxRows, shade_table_, DrawPage());
        if (portrait < 0) {
            e_.DrawTextShadow(0x1E, kNameY, name, kNameColor, DrawPage());
        } else {
            e_.DrawPortrait(0x1E, kPortraitY, portrait, DrawPage());
            e_.DrawTextShadow(0x6E, kNameY, name, kNameColor, DrawPage());
        }
        e_.DrawText(kTextX, scroll + kTextY, shown, kTextColor, DrawPage());
        OverlayEnd(0, 0x4E, 0x150, 0x70);
    }
    SlidePortrait(name, portrait, false);
    CloseTextBox();
    OverlayBegin();
    e_.Flip();
    RestoreCurrent();
    video::CopyRectWrapSource(e_.Vga(), 0x10, 0x96, 0x140, 0x38, DrawPage(), static_cast<std::uint32_t>(e_.clean + e_.scroll));
    e_.ClearKeys();
}

}  // namespace protocoss::game

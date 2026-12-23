// 필드: 스크립트가 부르는 장면 효과 (획득 알림 0x11, 발밑 타일 바꾸기 0x0F).
#include <cstdio>
#include <string>

#include "core/formats/bytes.h"
#include "core/input/keyboard.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"

namespace protocoss::game {

namespace {

// 원본 실행 파일 안의 메시지 형식 주소 (0x00012924 에서 sprintf 에 넘긴다)
constexpr std::uint32_t kGainItemFormat = 0x702A0;   // "%s %d…" (아이템·무기)
constexpr std::uint32_t kGainMoneyFormat = 0x702B8;  // "%d…" (돈)
constexpr std::uint32_t kEmptyMessage = 0x702D0;     // (빈 상자)

// %s, %d 만 쓰는 원본 형식 문자열을 채운다.
std::string Format(const std::string& fmt, const std::string& text, int number) {
    std::string out;
    for (std::size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == '%' && i + 1 < fmt.size()) {
            if (fmt[i + 1] == 's') { out += text; ++i; continue; }
            if (fmt[i + 1] == 'd') { out += std::to_string(number); ++i; continue; }
        }
        out += fmt[i];
    }
    return out;
}

std::string RecordName(const std::uint8_t* rec) {
    std::string s;
    for (int i = 0; rec && i < 21 && rec[i]; ++i) {
        s += static_cast<char>(rec[i]);
    }
    return s;
}

}  // namespace

// 0x00012924: 아이템(kind 0)·무기(1)를 amount 개, 또는 돈(2)을 얻는다. 그 밖은 "비어 있다".
void Field::GainNotice(int index, int amount, int kind) {
    e_.ClearKeys();
    std::string message;
    int icon = -1;
    if (kind == 0 || kind == 1) {
        const std::uint32_t counts = kind == 0 ? 0x7EA38 : 0x7EA5F;
        if (state_) {
            std::uint8_t& c = state_->Mem8(counts + static_cast<std::uint32_t>(index));
            c = static_cast<std::uint8_t>(std::min(99, c + amount));
        }
        const std::uint8_t* rec = kind == 0 ? e_.ItemRecord(index) : e_.WeaponRecord(index);
        message = Format(e_.OriginalString(kGainItemFormat), RecordName(rec), amount);
        icon = rec ? formats::ReadU16(rec + 0x15) : -1;
    } else if (kind == 2) {
        message = Format(e_.OriginalString(kGainMoneyFormat), "", amount);
        if (state_) {
            state_->SetMem32(0x7EA34, std::min(999999, state_->Mem32(0x7EA34) + amount));
        }
    } else {
        message = e_.OriginalString(kEmptyMessage);
    }

    auto frame = [&](int x, int text_y, int icon_y, bool sliding_out) {
        OverlayBegin();
        video::RemapRect(e_.Vga(), 0x10, 0x96, 0x140, 0x28, e_.shade, DrawPage());
        e_.DrawText(x, text_y, message, 0xFF, DrawPage());
        if (icon_y >= 0) {
            for (int i = 0; i < amount; ++i) {
                const int ix = i * 0x14 + x + 0x10;
                if (sliding_out ? ix > -1 : ix < 0x14F) {
                    e_.DrawPortrait(ix, icon_y, icon, DrawPage());
                }
            }
        }
        OverlayEnd(0, 0x96, 0x160, 0x28);
    };

    int x = 0x14E;
    while (!e_.Keyboard().Down(input::scan::kSpace)) {
        if (kind == 0) frame(x, 0xAB, 0x98, false);
        else if (kind == 1) frame(x, 0xAE, 0x96, false);
        else frame(x, 0xA0, -1, false);
        if (x > 0x1E) {
            x -= 0x10;
        }
    }
    e_.Keyboard().Take(input::scan::kSpace);
    x = 0x1E;
    for (int i = 0; i < (static_cast<int>(message.size()) >> 1) + 1; ++i) {
        if (kind < 2) frame(x, 0xAB, 0x98, true);
        else frame(x, 0xA0, -1, true);
        x -= 0x10;
    }
    e_.ClearKeys();
}

// 0x00012720: 주인공 주변 3x2 칸을 속성 B 의 다음 타일로 바꾼다 (상자 열기, 문 열기 등).
void Field::SwapTilesAround() {
    frame_ = 0;
    dir_ = 0;
    const int ix = (player_x_ >> 3) + scroll_x_ - 2;
    const int iy = (player_y_ >> 3) + scroll_y_ - 2;
    int y = (iy - scroll_y_) * 8 + 0x10;
    for (int row = 0; row < 2; ++row, y += 8) {
        int idx = ix + Row(iy + row);
        int x = (ix - scroll_x_) * 8 + 0x10;
        for (int col = 0; col < 3; ++col, ++idx, x += 8) {
            if (idx < 0 || idx >= static_cast<int>(cells_.size())) {
                continue;
            }
            std::uint32_t& cell = cells_[static_cast<std::size_t>(idx)];
            const std::uint16_t next = tileset_->attr_b[(cell & 0xFFF) % formats::Tileset::kTiles];
            cell = (cell & 0xFFFFF000u) | (next & 0xFFFu);
            if ((next & 0xFFF) < formats::Tileset::kTiles) {
                video::DrawMaskedTile8(e_.Vga(), x, y, tileset_->Tile(next & 0xFFF), DrawPage());
            }
            video::CopyRectWrapDest(e_.Vga(), x, y, 8, 8, static_cast<std::uint32_t>(e_.clean + e_.scroll), DrawPage());
        }
    }
    DrawSprites();
    e_.Flip();
    e_.PlaySfx(1);
    RestoreSprites();
    video::CopyRectWrapSource(e_.Vga(), (ix - scroll_x_) * 8 + 0x10, (iy - scroll_y_) * 8 + 0x10, 0x18, 0x10, DrawPage(),
                              static_cast<std::uint32_t>(e_.clean + e_.scroll));
}

// 0x00011CDC: 바라보는 문을 연다. keep_blocked 가 0 이면 문간 한 줄의 막힘 비트를 지운다.
// 원본은 위·아래를 볼 때만 정의된 동작을 한다 (오른쪽·왼쪽이면 지역 변수가 정해지지 않은 채 진행된다).
void Field::Door(int keep_blocked) {
    const int ix = (player_x_ >> 3) + scroll_x_;
    const int iy = (player_y_ >> 3) + scroll_y_;
    auto clear = [&](int idx, int byte, std::uint8_t mask) {
        if (idx >= 0 && idx < static_cast<int>(cells_.size())) {
            cells_[static_cast<std::size_t>(idx)] &= ~(static_cast<std::uint32_t>(mask) << (8 * byte));
        }
    };
    int edge = 0, left = ix - 2, top = 0;
    if (frame_ < 4) {
        const int a = ix - 1 + Row(iy - 1);
        clear(a, 2, 0x08);
        clear(a - 2 * width_, 2, 0x08);
        edge = a;
        frame_ = 0;
        top = iy - 3;
    } else if (frame_ >= 8 && frame_ < 12) {
        const int a = ix - 1 + Row(iy + 1);
        clear(a, 2, 0x08);
        clear(a + 2 * width_, 2, 0x08);
        edge = a + 2 * width_;
        frame_ = 8;
        top = iy + 1;
    } else {
        return;
    }
    dir_ = 0;
    if (keep_blocked == 0) {
        for (int i = 0, idx = edge - 1; i < 3; ++i, ++idx) {
            clear(idx, 1, 0x10);
            clear(idx, 2, 0x20);
            clear(idx, 3, 0x01);
        }
    }
    int y = (top - scroll_y_) * 8 + 0x10;
    for (int row = 0; row < 3; ++row, y += 8) {
        int idx = left + Row(top + row);
        int x = (left - scroll_x_) * 8 + 0x10;
        for (int col = 0; col < 3; ++col, ++idx, x += 8) {
            if (idx < 0 || idx >= static_cast<int>(cells_.size())) {
                continue;
            }
            std::uint32_t& cell = cells_[static_cast<std::size_t>(idx)];
            const std::uint16_t next = tileset_->attr_b[(cell & 0xFFF) % formats::Tileset::kTiles];
            cell = (cell & 0xFFFFF000u) | (next & 0xFFFu);
            if ((next & 0xFFF) < formats::Tileset::kTiles) {
                video::DrawMaskedTile8(e_.Vga(), x, y, tileset_->Tile(next & 0xFFF), DrawPage());
            }
            video::CopyRectWrapDest(e_.Vga(), x, y, 8, 8, static_cast<std::uint32_t>(e_.clean + e_.scroll), DrawPage());
        }
    }
    DrawSprites();
    e_.Flip();
    e_.PlaySfx(0);
    RestoreSprites();
    video::CopyRectWrapSource(e_.Vga(), (left - scroll_x_) * 8 + 0x10, (top - scroll_y_) * 8 + 0x10, 0x18, 0x18, DrawPage(),
                              static_cast<std::uint32_t>(e_.clean + e_.scroll));
}

}  // namespace protocoss::game

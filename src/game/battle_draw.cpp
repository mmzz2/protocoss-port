// 전투 그리기 (PROTOCOS.EXE 0x0005D362 ~ 0x00064E1E 부근). battle.h 참고.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/video/vga.h"
#include "game/battle.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"

namespace protocoss::game {

namespace {

// 숫자가 튀어 오르는 높이 (0x000721E9)
constexpr int kBounce[20] = {20, 16, 12, 8, 4, 0, 4, 8, 12, 16, 20, 24, 26, 26, 24, 20, 22, 24, 20, 20};

// BAT-MENU.SPR 그림 번호
constexpr int kStatusLabels = 0x46;
constexpr int kFaceFrame = 0x4A;
constexpr int kNoOrb = 0x4D;

}  // namespace

std::uint32_t Battle::D() const { return e_.DrawAt(); }
std::uint32_t Battle::C() const { return e_.CleanAt(); }

const std::uint8_t* Battle::MenuSprite(int n) const {
    if (!menu_spr_ || n < 0 || static_cast<std::size_t>(n) >= menu_spr_->Count()) {
        throw EngineError("battle: BAT-MENU sprite out of range " + std::to_string(n));
    }
    return menu_spr_->Item(static_cast<std::size_t>(n));
}

const std::uint8_t* Battle::EffectSprite(int n) const {
    if (!effect_spr_ || n < 0 || static_cast<std::size_t>(n) >= effect_spr_->Count()) {
        throw EngineError("battle: EFFECT sprite out of range " + std::to_string(n));
    }
    return effect_spr_->Item(static_cast<std::size_t>(n));
}

// 0x0002CDDD(배경, 그리는 페이지): 선형 320x200 을 (16, 16) 에
void Battle::CopyBackground() {
    auto& vga = e_.Vga();
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            vga.At(D() + static_cast<std::uint32_t>((16 + y) * 88 + ((16 + x) >> 2)), (16 + x) & 3) =
                back_[static_cast<std::size_t>(y * 320 + x)];
        }
    }
}

// 0x0005D7F5: 배경을 그리는 페이지에 깔고 깨끗한 페이지로 남긴다
void Battle::ShowBackground() {
    CopyBackground();
    Keep();
    WaitShown();
}

void Battle::Present() {
    e_.Flip();
    video::CopyRectWrapSource(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), C());
}

void Battle::WaitShown() {
    e_.Vga().SetStartAddress(e_.ShownAt() + video::kVisibleOrigin);
    e_.Clock().WaitRetrace();
}

void Battle::Keep() { video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), D()); }

// 0x0002CC5F
void Battle::FillRect(int x, int y, int w, int h, std::uint8_t color) {
    auto& vga = e_.Vga();
    for (int r = 0; r < h; ++r) {
        for (int c = 0; c < w; ++c) {
            const int px = x + c;
            vga.At(D() + static_cast<std::uint32_t>((y + r) * 88 + (px >> 2)), px & 3) = color;
        }
    }
}

void Battle::ShadeBand() { video::RemapRect(e_.Vga(), 0x10, 0x22, 0x140, 0x18, e_.shade, D()); }

// 0x000639BF / 0x00063A58: 그림을 자르기 사각형 안에만 그린다. 머리: +0 폭, +2 높이, +4 그림.
// 사각형 안에 다 들어가면 그대로 그리고, 걸치면 선형 버퍼에 풀어 (0xFF 투명) 잘라 찍는다.
// flip 이면 x 에서 왼쪽으로 좌우를 뒤집어 그린다 (효과는 언제나 잘라 찍는 길로 간다).
void Battle::DrawClipped(int x, int y, const std::uint8_t* spr, bool flip) {
    if (!spr) {
        return;
    }
    const int w = spr[0];
    const int h = spr[2];
    if (flip) {
        x -= w;
    }
    const int kClipX0 = clip_[0], kClipY0 = clip_[1], kClipX1 = clip_[2], kClipY1 = clip_[3];
    // 0x000630BF
    int flags = 0;
    if (y + h < kClipY0 || x >= kClipX1 || y >= kClipY1 || x + w < kClipX0) {
        flags = 0x10;
    } else {
        if (y < kClipY0) flags |= 1;
        if (kClipX1 < x + w) flags |= 2;
        if (kClipY1 < y + h) flags |= 4;
        if (x < kClipX0) flags |= 8;
    }
    clip_flags_ = flags;
    if (flags == 0x10) {
        return;
    }
    auto& vga = e_.Vga();
    if (flags == 0 && !flip) {
        video::DrawPlanarSprite(vga, x, y, spr + 4, D());
        return;
    }
    // 0x000638C6: 폭 w 의 선형 버퍼로 푼다
    const std::size_t need = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (work_.size() < need) {
        work_.resize(need);
    }
    std::fill(work_.begin(), work_.begin() + static_cast<std::ptrdiff_t>(need), static_cast<std::uint8_t>(0xFF));
    const std::uint8_t* p = spr + 4;
    for (int plane = 0; plane < 4; ++plane) {
        const int columns = *p++;
        for (int col = 0; col < columns; ++col) {
            const int spans = *p++;
            int row = 0;
            for (int s = 0; s < spans; ++s) {
                row += *p++;
                const int count = *p++;
                for (int k = 0; k < count; ++k, ++row) {
                    const int px = col * 4 + plane;
                    if (px < w && row < h) {
                        work_[static_cast<std::size_t>(row * w + px)] = *p;
                    }
                    ++p;
                }
            }
        }
    }
    for (int r = 0; r < h; ++r) {
        const int sy = y + r;
        if (sy < kClipY0 || sy >= kClipY1) {
            continue;
        }
        for (int c = 0; c < w; ++c) {
            const int sx = flip ? x + (w - 1 - c) : x + c;
            if (sx < kClipX0 || sx >= kClipX1) {
                continue;
            }
            const std::uint8_t v = work_[static_cast<std::size_t>(r * w + c)];
            if (v != 0xFF) {
                vga.At(D() + static_cast<std::uint32_t>(sy * 88 + (sx >> 2)), sx & 3) = v;
            }
        }
    }
}

// 0x00063AF4: 동료의 지금 애니 프레임 (조각마다 그림 번호와 어긋남)
void Battle::DrawPc(int x, int y, int i) {
    const std::uint8_t* set = PAni(i);
    const int frame = I32(set + 2);
    const std::uint8_t* f = set + 6 + frame * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(x + S16(f + 0x17 + k * 2), y + S16(f + 0x2D + k * 2), PcFrame(i, U16(f + 1 + k * 2)));
    }
}

// 0x00064226
void Battle::DrawMonsters() {
    for (int n = 0; n < mon_alive_n_; ++n) {
        const int m = mon_alive_[static_cast<std::size_t>(n)];
        video::DrawPlanarSprite(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26), mon_[static_cast<std::size_t>(m)].sprite + 4,
                                D());
    }
}

// 0x00064B69
void Battle::DrawParty() {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = draw_order_[n];
        DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
    }
}

// 0x0006414F: 살아 있는 동료의 게이지 (명령 판이 내려간 정도 0x000721BC 만큼 아래)
void Battle::DrawGauges() {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        const int st = P(i)[0x93E3];
        if (st != 5 && st != 2 && st != 0 && P(i)[0x9340] != 0) {
            FillRect(PS(i, 0x934C) + 6, panel_y_ + PS(i, 0x934E), static_cast<std::int8_t>(P(i)[0x9340]), 2, 0x50);
        }
    }
    if (e_.CheatOn(Cheat::kEnemyGauge)) {
        DrawMonsterGauges();
    }
}

// 치트: 몬스터의 차례 게이지 (+0x14, 0~0x1C. 다 차면 차례, ReadyMonster). 원본은 그리지 않는다.
// 몬스터 그림 위 가운데에 검은 테두리, 회색 바탕, 흰 막대로 그린다. 위가 화면 밖이면 아래에 그린다.
void Battle::DrawMonsterGauges() {
    constexpr int kFull = 0x1C;
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int st = MI(m, 0x10);
        if (st == 5 || st == 0) {
            continue;
        }
        const std::uint8_t* spr = MSpr(m);
        const int w = spr ? spr[0] : 0;
        const int h = spr ? spr[2] : 0;
        const int x = MX(m) + (w - kFull) / 2;
        int y = MY(m) - 6;  // 머리 위. 화면 위로 넘치면 발밑에 그린다.
        if (y < 0x12) {
            y = std::min(MY(m) + h + 2, 0xB8 - 5);
        }
        if (x - 1 < 0x10 || x + kFull + 1 > 0x150) {
            continue;  // 화면 밖 (들어오는 연출 중 등)
        }
        const int fill = std::clamp(MI(m, 0x14), 0, kFull);
        FillRect(x - 1, y - 1, kFull + 2, 5, 0);     // 검은 테두리
        FillRect(x, y, kFull, 3, 0x58);              // 빈 부분 (회색)
        if (fill > 0) {
            FillRect(x, y, fill, 3, fill >= kFull ? 0x50 : 0x52);  // 찬 부분 (다 차면 더 밝게)
        }
    }
}

// 0x0005E2A9 (y 단계) / 0x0005D362 (고정): 동료마다 게이지 판
void Battle::DrawPanel(int step) {
    const int base = step * 0x10 + 0x19;
    video::RemapRect(e_.Vga(), 0x10, step * 0x10 + 0x3B, 0x140, 0x18, e_.shade, D());
    auto& vga = e_.Vga();
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        int gauge = 0;
        const int orb = P(i)[0x938E];
        if (orb != 0) {
            const int max = P(i)[0x93D7 + orb - 1] / 9;
            const int level = max != 0 ? P(i)[0x93CB + orb - 1] / max : 0x7FFFFFFF;
            gauge = PI(i, 0x10) + (level < 10 ? level : 9);
        }
        const int x = PS(i, 0x934C);
        const int y = base + PS(i, 0x934E);
        const int hp = P(i)[0x9344];
        const int mp = P(i)[0x9348];
        const int bar = P(i)[0x9340];
        const int st = P(i)[0x93E3];
        const std::uint8_t* face = pc_[n].face;
        const int fx = x - face[0];
        const int fy = 0x3A - face[2] + base;
        if (st == 5) {
            video::DrawPlanarSpriteRemapped(vga, x, y, panel_->Item(0) + 4, e_.shade, D());
            if (gauge != 0) {
                video::DrawPlanarSpriteRemapped(vga, x + 0x0E, y + 2, MenuSprite(gauge) + 4, e_.shade, D());
            }
            video::DrawPlanarSpriteRemapped(vga, fx, fy, face + 4, e_.shade, D());
            continue;
        }
        video::DrawPlanarSprite(vga, x, y, panel_->Item(0) + 4, D());
        if (gauge != 0) {
            video::DrawPlanarSprite(vga, x + 0x0E, y + 2, MenuSprite(gauge) + 4, D());
        }
        if (hp != 0) FillRect(x + 0x11, y + 0x20 - hp, 2, hp, 0x48);
        if (mp != 0) FillRect(x + 0x14, y + 0x20 - mp, 2, mp, 0x87);
        if (bar != 0) FillRect(x + 6, y + 0x21, static_cast<std::int8_t>(bar), 2, 0x50);
        int table = -1;
        switch (st) {
            case 1: video::DrawPlanarSprite(vga, fx, fy, face + 4, D()); break;
            case 2: table = 4; break;
            case 3: table = 1; break;
            case 4: table = 6; break;
            default: break;
        }
        if (table >= 0) {
            e_.SelectShade(table);
            video::DrawPlanarSpriteRemapped(vga, fx, fy, face + 4, e_.shade, D());
            e_.SelectShade(7);
        }
    }
}

void Battle::DrawPanelFixed() {
    auto& vga = e_.Vga();
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        int gauge = 0;
        const int orb = P(i)[0x938E];
        if (orb != 0) {
            const int max = P(i)[0x93D7 + orb - 1] / 9;
            const int level = max != 0 ? P(i)[0x93CB + orb - 1] / max : 0x7FFFFFFF;
            gauge = PI(i, 0x10) + (level < 10 ? level : 9);
        }
        const int x = PS(i, 0x934C);
        const int y = PS(i, 0x934E);
        const int hp = P(i)[0x9344];
        const int mp = P(i)[0x9348];
        const int st = P(i)[0x93E3];
        const std::uint8_t* face = pc_[n].face;
        const int fx = x - face[0];
        const int fy = 0x3A - face[2];
        if (st == 5) {
            video::DrawPlanarSpriteRemapped(vga, x, y, panel_->Item(0) + 4, e_.shade, D());
            if (gauge != 0) {
                video::DrawPlanarSpriteRemapped(vga, x + 0x0E, y + 2, MenuSprite(gauge) + 4, e_.shade, D());
            }
            video::DrawPlanarSpriteRemapped(vga, fx, fy, face + 4, e_.shade, D());
            continue;
        }
        video::DrawPlanarSprite(vga, x, y, panel_->Item(0) + 4, D());
        if (gauge != 0) {
            video::DrawPlanarSprite(vga, x + 0x0E, y + 2, MenuSprite(gauge) + 4, D());
        }
        if (hp != 0) FillRect(x + 0x11, y + 0x20 - hp, 2, hp, 0x48);
        if (mp != 0) FillRect(x + 0x14, y + 0x20 - mp, 2, mp, 0x87);
        int table = -1;
        switch (st) {
            case 1: video::DrawPlanarSprite(vga, fx, fy, face + 4, D()); break;
            case 2: table = 4; break;
            case 3: table = 1; break;
            case 4: table = 6; break;
            default: break;
        }
        if (table >= 0) {
            e_.SelectShade(table);
            video::DrawPlanarSpriteRemapped(vga, fx, fy, face + 4, e_.shade, D());
            e_.SelectShade(7);
        }
    }
}

// 0x0005D73A
void Battle::SceneWithPanel() {
    CopyBackground();
    ShadeBand();
    DrawPanelFixed();
    DrawGauges();
    DrawMonsters();
    Keep();
    WaitShown();
}

// 0x0005D87C
void Battle::SceneWithPanelParty() {
    CopyBackground();
    ShadeBand();
    DrawPanelFixed();
    DrawGauges();
    DrawMonsters();
    DrawParty();
    Keep();
    WaitShown();
}

// 0x0005E17C(n): n 이 몬스터 수와 같으면 동료와 게이지를, 아니면 쓰러지지 않은 몬스터를 깐다.
// 원본은 언제나 몬스터 수를 넘기므로 동료 쪽이 그려진다.
void Battle::SceneDeath(int n) {
    CopyBackground();
    ShadeBand();
    if (n == static_cast<int>(mon_.size())) {
        DrawParty();
        DrawGauges();
    } else {
        for (std::size_t k = 0; k < mon_.size(); ++k) {
            const int m = static_cast<int>(k);
            if (MI(m, 0x10) != 0) {
                video::DrawPlanarSprite(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26), mon_[k].sprite + 4, D());
            }
        }
    }
    DrawPanelFixed();
    Keep();
}

// 0x0005DA2B
void Battle::SceneNoPanel() {
    CopyBackground();
    DrawMonsters();
    DrawParty();
    Keep();
    WaitShown();
}

// 0x0005DD18: 명령 판 (얼굴, 구슬, 체력·마력 글자)
void Battle::SceneCommand() {
    CopyBackground();
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    DrawStatusText(pc_turn_);
    Keep();
}

void Battle::DrawStatusText(int i) {
    auto& vga = e_.Vga();
    video::DrawPlanarSprite(vga, 0x1B, 0x1D, e_.Portrait(pc_[static_cast<std::size_t>(i)].portrait), D());
    video::DrawPlanarSprite(vga, 0x1B, 0x1D, MenuSprite(kFaceFrame) + 4, D());
    if (PI(i, 0x14) == kNoOrb) {
        video::DrawPlanarSprite(vga, 0x37, 0x38, MenuSprite(kNoOrb) + 4, D());
    } else {
        video::DrawPlanarSprite(vga, 0x37, 0x38, e_.Portrait(PI(i, 0x14)), D());
    }
    video::DrawPlanarSprite(vga, 0x70, 0x1D, MenuSprite(kStatusLabels) + 4, D());
    const int values[4] = {PU(i, 0x936B), PU(i, 0x936D), PU(i, 0x936F), PU(i, 0x9371)};
    const int ys[4] = {0x22, 0x31, 0x40, 0x4F};
    for (int k = 0; k < 4; ++k) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%4d", values[k]);
        e_.DrawTextShadow(0x89, ys[k], buf, 0xD3, D());
    }
}

// 0x0005DABC
void Battle::SceneCommandFace() {
    CopyBackground();
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    video::DrawPlanarSprite(e_.Vga(), 0x1B, 0x1D, e_.Portrait(pc_[static_cast<std::size_t>(pc_turn_)].portrait), D());
    Keep();
    WaitShown();
}

// 0x0005E8C1: Esc. 얼굴과 글자를 보이고 상태 판 애니 (MENU.ANI 0x0E) 를 끝까지
void Battle::SceneStatus() {
    CopyBackground();
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    const int i = pc_turn_;
    auto& vga = e_.Vga();
    video::DrawPlanarSprite(vga, 0x1B, 0x1D, e_.Portrait(pc_[static_cast<std::size_t>(i)].portrait), D());
    video::DrawPlanarSprite(vga, 0x70, 0x1D, MenuSprite(kStatusLabels) + 4, D());
    const int values[4] = {PU(i, 0x936B), PU(i, 0x936D), PU(i, 0x936F), PU(i, 0x9371)};
    const int ys[4] = {0x22, 0x31, 0x40, 0x4F};
    for (int k = 0; k < 4; ++k) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%4d", values[k]);
        e_.DrawTextShadow(0x89, ys[k], buf, 0xD3, D());
    }
    Keep();
    SetI32(MenuAni(0x0E) + 2, 0);
    tick_ = 0;
    while (!PlayMenuAni(0x1B, 0x1D, 0x0E)) {
        DrawGauges();
        Present();
    }
}

// 0x0005EC37: 명령 판이 열린다 (얼굴이 오른쪽에서 들어오고 테두리가 미끄러진다)
void Battle::OpenCommand() {
    CopyBackground();
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    Keep();
    const int portrait = pc_[static_cast<std::size_t>(pc_turn_)].portrait;
    auto& vga = e_.Vga();
    tick_ = 0;
    for (int k = 9; k > 0; k -= 2) {
        video::DrawPlanarSprite(vga, k * 0x19 + 0x1B, 0x1D, e_.Portrait(portrait), D());
        DrawGauges();
        Present();
    }
    CopyBackground();
    DrawMonsters();
    DrawParty();
    video::DrawPlanarSprite(vga, 0x1B, 0x1D, e_.Portrait(portrait), D());
    DrawPanel(8);
    DrawGauges();
    Keep();
    tick_ = 0;
    while (tick_ < 2) {
        DrawGauges();
        WaitShown();
    }
    tick_ = 0;
    Sfx(0x27);
    for (int k = 10; k > 0; k -= 2) {
        const int x = k * 0x14 + 0x1B;
        video::DrawPlanarSprite(vga, x < 0x70 ? 0x70 : x, 0x1D, MenuSprite(kStatusLabels) + 4, D());
        video::DrawPlanarSprite(vga, x, 0x1D, MenuSprite(kFaceFrame) + 4, D());
        DrawGauges();
        Present();
    }
    tick_ = 0;
}

// 0x0005E70F: 상태판이 아래로 내려간다 (명령 판 자리를 비운다)
void Battle::PanelUp() {
    SceneNoPanel();
    for (int k = 1; k < 6; k += 2) {
        DrawPanel(k);
        Present();
    }
}

// 0x0005E759: 상태판이 다시 위로
void Battle::PanelDown() {
    if (panel_y_ == 0x21) {
        return;
    }
    SceneNoPanel();
    for (int k = 6; k > 1; k -= 2) {
        DrawPanel(k);
        Present();
    }
    panel_y_ = 0x21;
}

// 0x0005C937: 0 동료, 1 몬스터, 그 밖은 둘 다
void Battle::PanelActors(int sub) {
    if (sub == 0) {
        DrawParty();
    } else if (sub == 1) {
        DrawMonsters();
    } else {
        DrawParty();
        DrawMonsters();
    }
}

// 0x0005D0B7: 지금 열린 판 (0x00080D44) 에 맞춰 화면을 다시 깐다
void Battle::PanelMode(int mode, int sub) {
    auto& vga = e_.Vga();
    switch (mode) {
        case 0:  // 0x0005C982
            CopyBackground();
            ShadeBand();
            PanelActors(sub);
            DrawPanelFixed();
            DrawGauges();
            Keep();
            WaitShown();
            break;
        case 1:  // 0x0005CBB2
            CopyBackground();
            PanelActors(sub);
            DrawPanel(8);
            DrawGauges();
            DrawStatusText(pc_turn_);
            Keep();
            break;
        case 2:
        case 7: {  // 0x0005CE6B (0x4B 또는 0x4C)
            CopyBackground();
            PanelActors(sub);
            DrawPanel(8);
            DrawGauges();
            const int i = pc_turn_;
            video::DrawPlanarSprite(vga, 0x1B, 0x1D, e_.Portrait(pc_[static_cast<std::size_t>(i)].portrait), D());
            video::DrawPlanarSprite(vga, 0x1B, 0x1D, MenuSprite(mode == 2 ? 0x4B : 0x4C) + 4, D());
            if (PI(i, 0x14) == kNoOrb) {
                video::DrawPlanarSprite(vga, 0x37, 0x38, MenuSprite(kNoOrb) + 4, D());
            } else {
                video::DrawPlanarSprite(vga, 0x37, 0x38, e_.Portrait(PI(i, 0x14)), D());
            }
            Keep();
            break;
        }
        case 8:
        case 9:  // 0x0005D01A
            CopyBackground();
            PanelActors(sub);
            DrawPanel(8);
            DrawGauges();
            Keep();
            WaitShown();
            break;
        default: {  // 3~6: 구슬·소환·배운 마법·아이템 목록 판 (0x0005CA3F)
            CopyBackground();
            PanelActors(sub);
            DrawPanel(8);
            DrawGauges();
            video::DrawPlanarSprite(vga, 0x1B, 0x1D, e_.Portrait(pc_[static_cast<std::size_t>(pc_turn_)].portrait), D());
            video::DrawPlanarSprite(vga, 0x70, 0x12, MenuSprite(0x47) + 4, D());  // 목록 판
            if (sub == 3) {
                Keep();
            }
            // 열린 목록 (0x000549A0 / 0x0002DAA3 / 0x00054192 / 0x000581A5)
            if (mode == 4) {
                DrawSummons();
            } else if (mode == 3) {
                DrawList(orb_list_, 4, false);
            } else if (mode == 5) {
                DrawList(learned_list_, 4, true);
            } else if (mode == 6) {
                DrawList(items_, 6, true);
            }
            if (sub != 3) {
                Keep();
            }
            break;
        }
    }
}

// 0x00063EA3: MENU.ANI 세트를 한 프레임 그린다 (타이머 틱이 지났으면 다음 프레임). 끝나면 true.
bool Battle::PlayMenuAni(int x, int y, int set) {
    std::uint8_t* s = MenuAni(set);
    const int frame = U16(s + 2);
    if (tick_ != 0) {
        tick_ = 0;
        SetI32(s + 2, I32(s + 2) + 1);
    }
    const std::uint8_t* f = s + 6 + frame * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(x + S16(f + 0x17 + k * 2), y + S16(f + 0x2D + k * 2), MenuSprite(U16(f + 1 + k * 2)));
    }
    if (U16(s) <= frame + 1) {
        SetI32(s + 2, 0);
        return true;
    }
    return false;
}

// 0x00064000: 거꾸로
bool Battle::PlayMenuAniBack(int x, int y, int set) {
    std::uint8_t* s = MenuAni(set);
    const int frame = U16(s + 2);
    if (tick_ != 0) {
        tick_ = 0;
        SetI32(s + 2, I32(s + 2) - 1);
    }
    const std::uint8_t* f = s + 6 + frame * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(x + S16(f + 0x17 + k * 2), y + S16(f + 0x2D + k * 2), MenuSprite(U16(f + 1 + k * 2)));
    }
    if (frame == 0) {
        SetI32(s + 2, U16(s) - 1);
        return true;
    }
    return false;
}

// 0x0005EB17: 명령 아이콘이 펼쳐진다
void Battle::MenuAniForward(int x, int set) {
    SceneCommandFace();
    SetI32(MenuAni(set) + 2, 0);
    tick_ = 0;
    bool done = false;
    while (!done) {
        done = PlayMenuAni(x, 0x1D, set);
        DrawGauges();
        Present();
    }
}

// 0x0005EB99: 접힌다
void Battle::MenuAniBack(int x, int set) {
    SceneCommandFace();
    SetI32(MenuAni(set) + 2, U16(MenuAni(set)) - 1);
    tick_ = 0;
    bool done = false;
    while (!done) {
        done = PlayMenuAniBack(x, 0x1D, set);
        DrawGauges();
        Present();
    }
    SetI32(MenuAni(set) + 2, 0);
}

// 0x00063C62: 효과 세트 한 프레임 (틱이 지났으면 다음). 끝나면 true.
bool Battle::PlayEffect(int x, int y, int set) {
    std::uint8_t* s = EffectAni(set);
    const int frame = I32(s + 2);
    if (tick_ != 0) {
        tick_ = 0;
        SetI32(s + 2, I32(s + 2) + 1);
    }
    const std::uint8_t* f = s + 6 + frame * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(x + S16(f + 0x17 + k * 2), y + S16(f + 0x2D + k * 2), EffectSprite(U16(f + 1 + k * 2)));
    }
    if (U16(s) <= frame + 1) {
        SetI32(s + 2, 0);
        return true;
    }
    return false;
}

// 0x00063DB3: 지금 프레임만
void Battle::ShowEffect(int x, int y, int set) {
    std::uint8_t* s = EffectAni(set);
    const std::uint8_t* f = s + 6 + I32(s + 2) * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(x + S16(f + 0x17 + k * 2), y + S16(f + 0x2D + k * 2), EffectSprite(U16(f + 1 + k * 2)));
    }
}

// 0x000528DD: 좌우를 뒤집은 효과 (몬스터 쪽에서 동료 쪽으로). x 기준은 첫 그림 폭만큼 오른쪽.
bool Battle::PlayEffectFlip(int x, int y, int set) {
    std::uint8_t* s = EffectAni(set);
    const int frame = I32(s + 2);
    const int first_w = EffectSprite(U16(s + 7))[0];
    if (tick_ != 0) {
        tick_ = 0;
        SetI32(s + 2, I32(s + 2) + 1);
    }
    const std::uint8_t* f = s + 6 + frame * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(first_w + (x - S16(f + 0x17 + k * 2)), y + S16(f + 0x2D + k * 2), EffectSprite(U16(f + 1 + k * 2)),
                    true);
    }
    if (U16(s) <= frame + 1) {
        SetI32(s + 2, 0);
        return true;
    }
    return false;
}

// 0x00052A71
void Battle::ShowEffectFlip(int x, int y, int set) {
    std::uint8_t* s = EffectAni(set);
    const int frame = I32(s + 2);
    const int first_w = EffectSprite(U16(s + 7))[0];
    const std::uint8_t* f = s + 6 + frame * 0x43;
    for (int k = 0; k < f[0]; ++k) {
        DrawClipped(first_w + (x - S16(f + 0x17 + k * 2)), y + S16(f + 0x2D + k * 2), EffectSprite(U16(f + 1 + k * 2)),
                    true);
    }
}

// 0x00062F3B: 0 이면 빗나감 효과 (0x3A), 아니면 숫자가 튀어 오른다
void Battle::ShowNumber(int x, int y, int color, int value) {
    if (value == 0) {
        SetI32(EffectAni(0x3A) + 2, 0);
        Sfx(0x19);
        bool done = false;
        while (!done) {
            DrawGauges();
            done = PlayEffect(x, y + 10, 0x3A);
            Present();
            FillMonsterGauges();
            UpdateBars();
        }
        return;
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d", value);
    tick_ = 0;
    number_color_ = color;
    for (std::uint32_t k = 0; k < 0x14;) {
        DrawGauges();
        e_.DrawTextShadow(x, kBounce[k] + y, buf, static_cast<std::uint8_t>(number_color_), D());
        Present();
        k = tick_;
        ++tick_;
    }
}

// 0x0002E1FE(shade): 체력이 0 이 된 몬스터가 5프레임 색표 shade 로 그려지고 사라진다
void Battle::MonsterDeaths(int shade) {
    for (int n = 0; n < mon_alive_n_; ++n) {
        const int m = mon_alive_[static_cast<std::size_t>(n)];
        if (MI(m, 0x4F) != 0 || MI(m, 0x10) == 0) {
            continue;
        }
        SceneDeath(static_cast<int>(mon_.size()));
        e_.SelectShade(shade);
        for (int k = 0; k < 5; ++k) {
            for (int a = 0; a < mon_alive_n_; ++a) {
                const int o = mon_alive_[static_cast<std::size_t>(a)];
                const std::uint8_t* spr = mon_[static_cast<std::size_t>(o)].sprite + 4;
                if (o == m) {
                    video::DrawPlanarSpriteRemapped(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), spr, e_.shade, D());
                } else {
                    video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), spr, D());
                }
            }
            Present();
        }
        e_.SelectShade(7);
        SetMI(m, 0x10, 0);
        if (MI(m, 0) != 0) {
            // 되살아나는 몬스터: 체력을 다 채우고 한 번만 산다. 원본은 동료 마법 81 (0x00071F38) 을 지금 대상
            // 번호 그대로 불러 그 번호의 동료 위에 효과를 보이고 되살아남 표시를 켠다. 동료 번호가 아니면 건너뛴다.
            SetMI(m, 0x4F, MI(m, 0x53));
            SetMI(m, 0x10, 1);
            mon_turn_ = m;
            if (target_ >= 0 && target_ < static_cast<int>(pc_.size())) {
                PartySpell(81);
            }
            SetMI(m, 0, 0);
            SetMI(m, 4, 0);
            SetMI(m, 0x14, 1);
            SetMI(m, 0x1C, 0);
            SetMI(m, 8, 0);
            mon_turn_ = -1;
        }
    }
    AliveMonsters();
}

// 0x0002EF18(summon): 맞은 몬스터가 좌우로 흔들린다 (0x00071C3D 표, -2 인 프레임은 한 색 0x50).
// 소환수 기록 +0x25 (0x00080B21) 가 켜져 있으면 살아 있는 몬스터 모두. summon 이 음수면 맞은 몬스터만.
// 동료의 일반 공격(0x00059862)은 인자를 정하지 않아, 바로 앞 화면 복사(0x0002CA5E)가 남긴 EAX(VGA 모드
// 레지스터 & 0xFC, 보통 0x40)를 소환수 번호로 넘긴다. 그 칸은 소환수 표 밖이고 보통 0 이라 원본에서는 맞은
// 몬스터만 흔들린다. 예전 포트는 0 으로 옮겨 메딜(소환수 0)이 모두 대상(레벨 4 이상)이면 모든 적이
// 흔들렸다. 포트는 일반 공격에 -1 을 넘긴다.
void Battle::MonsterHit(int summon) {
    std::array<std::uint8_t, 5> targets{};
    int n = 1;
    targets[0] = static_cast<std::uint8_t>(target_);
    if (summon >= 0 && state_.Mem8(0x80B21 + static_cast<std::uint32_t>(summon) * 0x2E) != 0) {
        n = mon_alive_n_;
        targets = mon_alive_;
    }
    auto& vga = e_.Vga();
    for (int t = 0; t < n; ++t) {
        const int m = targets[static_cast<std::size_t>(t)];
        SceneDeath(static_cast<int>(mon_.size()));
        const int x = S16(M(m) + 0x24);
        for (int k = 0; k <= 0x14; ++k) {
            for (int a = 0; a < mon_alive_n_; ++a) {
                const int o = mon_alive_[static_cast<std::size_t>(a)];
                const std::uint8_t* spr = mon_[static_cast<std::size_t>(o)].sprite + 4;
                if (o == m) {
                    if (kShake[k] == -2) {
                        video::DrawPlanarSpriteSolid(vga, x + kShake[k], S16(M(o) + 0x26), spr, 0x50, D());
                    } else {
                        video::DrawPlanarSprite(vga, x + kShake[k], S16(M(o) + 0x26), spr, D());
                    }
                } else {
                    video::DrawPlanarSprite(vga, S16(M(o) + 0x24), S16(M(o) + 0x26), spr, D());
                }
            }
            Present();
        }
    }
}

}  // namespace protocoss::game

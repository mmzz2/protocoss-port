// 전투 마법 효과 (동료 0x00071DF4 표, 몬스터 0x00071C98 표). battle.h 참고.
//
// 효과 함수는 마법마다 하나씩 있고, 공용 도구(효과 애니, 동료·몬스터 그리기, 피해 계산)를 불러 연출한다.
// 원본 함수 순서대로 옮긴다. 아직 옮기지 않은 효과는 로그만 남긴다.
#include <SDL3/SDL.h>

#include <algorithm>

#include "core/formats/vis.h"
#include "core/video/vga.h"
#include "game/battle.h"
#include "game/engine.h"
#include "game/game_state.h"

namespace protocoss::game {

// ---------------------------------------------------------------------------
// 공용 도구

int Battle::EffFrame(int set) { return I32(EffectAni(set) + 2); }
void Battle::SetEffFrame(int set, int v) { SetI32(EffectAni(set) + 2, v); }
int Battle::EffCount(int set) { return U16(EffectAni(set)); }

// 0x00064CE3: 지금 프레임 첫 조각의 어긋남 (0 = x, 1 = y)
int Battle::PcShift(int i, int which) {
    const std::uint8_t* set = PAni(i);
    const std::uint8_t* f = set + 6 + I32(set + 2) * 0x43;
    return S16(f + (which == 0 ? 0x17 : 0x2D));
}

// 0x00064DA2 + 프레임표: 지금 프레임 첫 조각 그림 (머리 포함)
const std::uint8_t* Battle::PcSprite(int i) {
    const std::uint8_t* set = PAni(i);
    const std::uint8_t* f = set + 6 + I32(set + 2) * 0x43;
    return PcFrame(i, U16(f + 1));
}

// 동료 그림 자리 (x + 첫 조각 어긋남)
void Battle::PcAt(int i, int& x, int& y) {
    x = PS(i, 0x9328) + PcShift(i, 0);
    y = PS(i, 0x932A) + PcShift(i, 1);
}

// 피해 숫자 자리 (가운데, 머리 위)
void Battle::PcNumberAt(int i, int& x, int& y) {
    x = PS(i, 0x9328) + (FrameSize(i, 0) >> 1);
    y = PS(i, 0x932A) + FrameSize(i, 1) - 0x2D;
}

// 효과 앞에 화면 위쪽 밖(0~15줄)까지 지운다: 0x0002CC5F x 2 + 0x0002CB5F
void Battle::ClearOffscreen() {
    FillRectOn(0x10, 0, 0x140, 0xE8, 0, D());
    FillRectOn(0x10, 0, 0x140, 0x10, 0, e_.ShownAt());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
}

void Battle::FillRectOn(int x, int y, int w, int h, std::uint8_t color, std::uint32_t page) {
    auto& vga = e_.Vga();
    for (int r = 0; r < h; ++r) {
        for (int c = 0; c < w; ++c) {
            const int px = x + c;
            vga.At(page + static_cast<std::uint32_t>((y + r) * 88 + (px >> 2)), px & 3) = color;
        }
    }
}

// 0x0005D93C: 화면 전체를 색표 table 로 어둡게 깔고 판·몬스터·동료
void Battle::SceneShaded(int table) {
    CopyBackground();
    ShadeBand();
    e_.SelectShade(table);
    video::RemapRect(e_.Vga(), 0, 0, 0x160, 0xE8, e_.shade, D());
    e_.SelectShade(7);
    DrawPanelFixed();
    DrawGauges();
    DrawMonsters();
    DrawParty();
    Keep();
    WaitShown();
}

// 0x0002C110: DAC 를 목표 팔레트로
void Battle::ResetDac() {
    const std::uint8_t* pal = e_.TargetPalette();
    for (int c = 0; c < 256; ++c) {
        e_.Vga().SetDac(c, pal[c * 3], pal[c * 3 + 1], pal[c * 3 + 2]);
    }
}

// 0x00052BA4(목표 팔레트, mode): 64단계 동안 성분마다 63 쪽(올림) 또는 0 쪽(내림)으로 움직인다.
// mode 별 올리는 성분: 0 R, 1 G, 2 B, 3 RG, 4 RB, 5 GB, 6 RGB. 끝나면 목표 팔레트는 되돌리지만 DAC 는 그대로다.
void Battle::Tint(int mode) {
    std::uint8_t* pal = e_.MutableTargetPalette();
    std::array<std::uint8_t, 768> saved{};
    std::copy(pal, pal + 768, saved.begin());
    const bool up[3] = {mode == 0 || mode == 3 || mode == 4 || mode == 6, mode == 1 || mode == 3 || mode == 5 || mode == 6,
                        mode == 2 || mode == 4 || mode == 5 || mode == 6};
    e_.Clock().WaitRetrace();
    for (int step = 0; step < 0x40; ++step) {
        for (int c = 0; c < 256; ++c) {
            for (int k = 0; k < 3; ++k) {
                std::uint8_t& v = pal[c * 3 + k];
                if (up[k]) {
                    if (v < 0x3F) ++v;
                } else if (v != 0) {
                    --v;
                }
            }
        }
        e_.SetDacFraction(0x20, 0x20);
    }
    std::copy(saved.begin(), saved.end(), pal);
    e_.Delay(1);
}

// 0x00064FD5: 320x200 선형 그림을 좌우로 뒤집어 (x, y) 부근에 찍는다 (0xFF 투명). 원본의 주소 계산을 그대로 따른다:
// 줄 y+17 의 (x>>2)-5 번째 바이트에서 시작해 원본 열이 오른쪽으로 갈수록 화면에서는 왼쪽으로 간다.
void Battle::BlitMirrored(int x, int y, const std::uint8_t* src) {
    auto& vga = e_.Vga();
    std::uint32_t base = D() + static_cast<std::uint32_t>((y + 17) * 88) + static_cast<std::uint32_t>(x >> 2) - 5;
    int mask = 8 >> (x & 3);
    for (int k = 0; k < 4; ++k) {
        const int plane = mask == 8 ? 3 : mask == 4 ? 2 : mask == 2 ? 1 : 0;
        for (int c = 0; c < 80; ++c) {
            for (int r = 0; r < 200; ++r) {
                const std::uint8_t v = src[static_cast<std::size_t>(r * 320 + k + c * 4)];
                if (v != 0xFF) {
                    vga.At(base + static_cast<std::uint32_t>(r * 88) - static_cast<std::uint32_t>(c), plane) = v;
                }
            }
        }
        mask >>= 1;
        if (mask == 0) {
            mask = 8;
            --base;
        }
    }
}

// 0x0002D858 (mirror 가 아님) / 0x000300D6 (mirror): VIS 를 전투 화면 위에 덧그린다 (0xFF 투명, 프레임마다 1틱)
void Battle::PlayVisOverlay(const char* name, bool mirror, int x, int y) {
    auto file = e_.Data().Read(std::string(".\\GRP\\") + name);
    auto vis = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
    if (!vis) {
        SDL_Log("battle: %s missing or broken", name);
        return;
    }
    std::vector<std::uint8_t> screen(formats::Vis::kScreenBytes, 0xFF);
    auto& vga = e_.Vga();
    for (int k = 0; k < vis->FrameCount() - 1; ++k) {
        if (!vis->NextFrame(screen.data())) {
            break;
        }
        if (mirror) {
            BlitMirrored(x, y, screen.data());
        } else {
            // (x, y) 만큼 옮겨 자르기 사각형 안에만 찍는다
            for (int row = 0; row < 200; ++row) {
                const int py = 16 + y + row;
                if (py < clip_[1] || py >= clip_[3]) {
                    continue;
                }
                for (int col = 0; col < 320; ++col) {
                    const int px = 16 + x + col;
                    const std::uint8_t v = screen[static_cast<std::size_t>(row * 320 + col)];
                    if (v != 0xFF && px >= clip_[0] && px < clip_[2]) {
                        vga.At(D() + static_cast<std::uint32_t>(py * 88 + (px >> 2)), px & 3) = v;
                    }
                }
            }
        }
        Present();
        e_.Delay(1);
    }
}

// 0x0002FB99: 동료가 낀 장비의 속성이 마법 속성(+0x1A)과 같으면 true (머리 0x7C~0x8C, 몸 0x66~0x7B, 손 0x53~0x65)
bool Battle::ElementGuard(int t) {
    const std::uint8_t* spell = e_.MagicRecord(monster_spell_);
    const int element = spell ? spell[0x1A] : -1;
    const auto same = [&](int w) {
        const std::uint8_t* r = e_.WeaponRecord(w);
        return r && r[0x33] == element;
    };
    const int head = P(t)[0x93E4];
    if (head >= 0x7C && head <= 0x8C) {
        return same(head);
    }
    const int body = P(t)[0x93E5];
    if (body >= 0x66 && body <= 0x7B) {
        return same(body);
    }
    const int right = P(t)[0x93E6];
    if (right < 0x66 && right > 0x52) {
        return same(right);
    }
    const int left = P(t)[0x93E7];
    return left < 0x66 && left > 0x52 && same(left);
}

int Battle::HurtMember(int t, int dmg) {
    if (dmg < PU(t, 0x936B)) {
        SetP16(t, 0x936B, PU(t, 0x936B) - dmg);
    } else {
        dmg = PU(t, 0x936B);
        SetP16(t, 0x936B, 0);
    }
    return dmg < 1 ? 0 : dmg;
}

// 0x0002FE1A: 몬스터 마법이 동료 하나에게 (마법력 x 2, 일격, 속성 장비 1/5, (- 방어력) / 2)
int Battle::MonsterMagicDamage(int t) {
    const int m = mon_turn_;
    int atk = MI(m, 0x73) * 2;
    if (P(t)[0x93E3] == 2) {
        return 0;
    }
    const int roll = Rand(10);
    if (roll < M(m)[0x7D]) {
        atk += atk / 10 * roll;
    }
    if (ElementGuard(t)) {
        atk /= 5;
    }
    const int dmg = atk - PU(t, 0x9379);
    if (dmg < 1) {
        return 0;
    }
    return HurtMember(t, dmg >> 1);
}

// 0x0002FF97: 몬스터 마법이 동료 모두에게 (마법력 x 4 / 살아 있는 동료 수, 반으로 줄이지 않는다)
int Battle::MonsterMagicDamageAll(int t) {
    const int m = mon_turn_;
    int atk = (MI(m, 0x73) << 2) / std::max(1, pc_alive_n_);
    const int roll = Rand(10);
    if (roll < M(m)[0x7D]) {
        atk += atk / 10 * roll;
    }
    if (ElementGuard(t)) {
        atk /= 5;
    }
    const int dmg = atk - PU(t, 0x9379);
    if (dmg < 1) {
        return 0;
    }
    if (dmg < PU(t, 0x936B)) {
        SetP16(t, 0x936B, PU(t, 0x936B) - dmg);
    } else {
        SetP16(t, 0x936B, 0);  // 원본은 보이는 숫자를 남은 체력으로 줄이지 않는다
    }
    return dmg;
}

int Battle::HurtMonster(int m, int dmg) {
    dmg = Boost(dmg);
    if (MI(m, 0x4F) < dmg) {
        dmg = MI(m, 0x4F);
        SetMI(m, 0x4F, 0);
    } else {
        SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
    }
    return dmg < 1 ? 0 : dmg;
}

int Battle::ElementScale(int m, int atk) {
    const std::uint8_t* spell = e_.MagicRecord(chosen_spell_);
    const int element = spell ? spell[0x1A] : 0;
    if (element != 0) {
        const int r = M(m)[0x48 + element];
        if (r == 1) {
            atk <<= 1;
        } else if (r == 2) {
            atk /= 5;
        }
    }
    return atk;
}

// 0x00040688: 동료 마법이 몬스터 하나에게 (마법력 x 2 또는 일격이면 x 4, 속성, (- 방어력) x 3)
int Battle::MemberMagicDamage(int m) {
    const int i = pc_turn_;
    const int it = PU(i, 0x9381);
    int atk = it * 2;
    if (Rand(10) < PU(i, 0x9389)) {
        atk = it << 2;
    } else {
        atk = atk + PU(i, 0x9389) * (atk / 10);
    }
    atk = ElementScale(m, atk);
    const int over = atk - MI(m, 0x6F);
    return over < 1 ? 0 : HurtMonster(m, over * 3);
}

// 0x00040843: 동료 마법이 몬스터 모두에게 (마법력 x 4 / 살아 있는 몬스터 수)
int Battle::MemberMagicDamageAll(int m) {
    const int i = pc_turn_;
    const int base = (PU(i, 0x9381) << 2) / std::max(1, mon_alive_n_);
    const int roll = Rand(10);
    int atk = roll < PU(i, 0x9389) ? base << 1 : base + roll * (base / 10);
    atk = ElementScale(m, atk);
    const int over = atk - MI(m, 0x6F);
    return over < 1 ? 0 : HurtMonster(m, over * 3);
}

// 효과 세트를 틱마다 한 프레임씩 넘기며, 프레임마다 draw 를 부른다 (원본의 do { do {..} while (틱 == 0) } 모양)
void Battle::RunTicks(int set, const std::function<void()>& draw) {
    tick_ = 0;
    do {
        do {
            draw();
            Present();
        } while (tick_ == 0);
        tick_ = 0;
        SetEffFrame(set, EffFrame(set) + 1);
    } while (EffFrame(set) < EffCount(set));
}

// ---------------------------------------------------------------------------
// 몬스터 마법 (0x00071C98)

void Battle::MonsterSpell(int n) {
    switch (n) {
        case 0: MSpellFlare(); return;
        case 1: MSpellFlareAll(); return;
        case 2: MSpellBlizzard(); return;
        case 3: MSpellBlizzardAll(); return;
        case 4: MSpellAirBolt(); return;
        case 5: MSpellAirBoltAll(); return;
        case 6: MSpellPoison(); return;
        case 7: MSpellDeath(); return;
        case 8: MSpellPneuma(); return;
        case 9: MSpellBios(); return;
        case 10: MSpellBiosAll(); return;
        case 11: MSpellNone(); return;
        case 12: MSpellEsna(); return;
        case 25: MSpellNone(); return;
        case 31: MSpellNone(); return;
        case 32: MSpellNone(); return;
        case 33: MSpellNone(); return;
        case 37: MSpellNone(); return;
        case 52: MSpellNone(); return;
        case 13: MSpellCureStone(); return;
        case 14: MSpellCurePoison(); return;
        case 15: MSpellGebra(); return;
        case 16: MSpellStoner(); return;
        case 17: MSpellSpeed(); return;
        case 18: MSpellCurie(); return;
        case 19: MSpellTarka(); return;
        case 21: MSpellVaisha(); return;
        case 20: MSpellRetarka(); return;
        case 22: MSpellUnvaisha(); return;
        case 23: MSpellUnparzon(); return;
        case 24: MSpellParzon(); return;
        case 26: MSpellSamagael(); return;
        case 27: MSpellSowroel(); return;
        case 28: MSpellDetona(); return;
        case 30: MSpellTundo(); return;
        case 29: MSpellBarrier(); return;
        case 34: MSpellElprim(); return;
        case 35: MSpellElprims(); return;
        case 36: MSpellMegaElprima(); return;
        case 38: MSpellElgaim(); return;
        case 39: MSpellKorunpu(); return;
        case 40: MSpellLayupOne(); return;
        case 41: MSpellLayupAll(); return;
        case 42: MSpellHarp(); return;
        case 43: MSpellResii(); return;
        case 44: MSpellCrossSlash(); return;
        case 46: MSpellSpinkRush(); return;
        case 45: MSpellSwordGuard(); return;
        case 47: MSpellDodge(); return;
        case 48: MSpellTur(); return;
        case 49: MSpellPlasma(); return;
        case 50: MSpellPlasmaAll(); return;
        case 51: MSpellAgniMiracle(); return;
        case 53: MSpellUncurie(); return;
        case 54: MSpellSpeedUpOne(); return;
        case 55: MSpellSpeedUpAll(); return;
        case 56: MSpellMetis(); return;
        case 57: MSpellSlow(); return;
        case 58: MSpellSlowAll(); return;
        case 59: MSpellProtectOne(); return;
        case 60: MSpellProtectAll(); return;
        case 61: MSpellGnome(); return;
        case 62: MSpellNeptune(); return;
        case 63: MSpellAiroltoss(); return;
        case 64: MSpellShakra(); return;
        case 65: MSpellCornel(); return;
        case 66: MSpellKael(); return;
        case 67: MSpellThanatos(); return;
        case 68: MSpellFirestorm(); return;
        case 69: MSpellBodyCheck(); return;
        case 70: MSpellProvoke(); return;
        case 71: MSpellNando(); return;
        case 72: MSpellEarthquake(); return;
        case 73: MSpellMist(); return;
        case 74: MSpellClaw(); return;
        case 75: MSpellWeb(); return;
        case 76: MSpellHotWind(); return;
        case 77: MSpellBarrage(); return;
        case 78: MSpellLaser(); return;
        case 79: MSpellSummonAllies(); return;
        case 80: MSpellLaughter(); return;
        case 81: MSpellUndying(); return;
        case 82: MSpellRevenge(); return;
        case 83: MSpellMegaPoison(); return;
        case 84: MSpellFireClaw(); return;
        case 85: MSpellBlackHole(); return;
        case 86: MSpellAnelaiker(); return;
        default: break;
    }
    SDL_Log("battle: monster spell %d effect is not implemented yet", n);
}

// 0x000302F7 (0 프레아): 불꽃이 동료에게 날아가고, 맞는 동안 동료가 색표 2 로 깜빡인다
void Battle::MSpellFlare() {
    const int t = target_;
    ClearOffscreen();
    SceneWithPanelParty();
    SetEffFrame(8, 0);
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    const int ex = sx - 0x69;
    const int ey = sy - 0x91 + FrameSize(t, 1);
    const std::uint8_t* spr = PcSprite(t);
    Sfx(3);
    e_.SelectShade(2);
    for (bool done = false; !done;) {
        if (9 < EffFrame(8)) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr + 4, e_.shade, D());
        }
        done = PlayEffectFlip(ex, ey, 8);
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    ShowNumber(x, y, 0x50, MonsterMagicDamage(t));
}

// 0x000305F0 (1 칼프레아): 화면이 붉어졌다 돌아오고, 위에서 불꽃 4개, 그 뒤 동료마다 불꽃
void Battle::MSpellFlareAll() {
    Tint(0);
    ResetDac();
    Sfx(3);
    SceneWithPanelParty();
    SetEffFrame(8, 0);
    tick_ = 0;
    const int roll = Rand(10);
    const int base = Rand(5) * roll;
    const int xs[4] = {base + 0x1E, base + 0x32, base + 0x32, base + 0x28};
    RunTicks(8, [&] {
        for (int k = 0; k < 4; ++k) {
            ShowEffectFlip(xs[k], k << 4, 8);
        }
    });
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> px{}, py{}, ex{}, ey{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        PcAt(i, px[static_cast<std::size_t>(k)], py[static_cast<std::size_t>(k)]);
        ex[static_cast<std::size_t>(k)] = px[static_cast<std::size_t>(k)] - 0x69;
        ey[static_cast<std::size_t>(k)] = py[static_cast<std::size_t>(k)] - 0x91 + FrameSize(i, 1);
        spr[static_cast<std::size_t>(k)] = PcSprite(i);
    }
    ClearOffscreen();
    SceneWithPanel();
    SetEffFrame(8, 0);
    Sfx(3);
    e_.SelectShade(2);
    RunTicks(8, [&] {
        if (EffFrame(8) < 10) {
            DrawParty();
        } else {
            for (int k = 0; k < n; ++k) {
                const int i = draw_order_[static_cast<std::size_t>(k)];
                const std::uint8_t* s = spr[static_cast<std::size_t>(k)] + 4;
                if (P(i)[0x93E3] == 5) {
                    video::DrawPlanarSprite(e_.Vga(), px[static_cast<std::size_t>(k)], py[static_cast<std::size_t>(k)], s, D());
                } else {
                    video::DrawPlanarSpriteRemapped(e_.Vga(), px[static_cast<std::size_t>(k)], py[static_cast<std::size_t>(k)], s,
                                                    e_.shade, D());
                }
            }
        }
        for (int k = 0; k < n; ++k) {
            if (P(draw_order_[static_cast<std::size_t>(k)])[0x93E3] != 5) {
                ShowEffectFlip(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 8);
            }
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        ShowNumber(x, y, 0x50, MonsterMagicDamageAll(i));
    }
}

// 0x00030BC6 (2 브리져드): 어두운 화면, 얼음이 동료 위로, 동료가 색표 3 으로 깜빡인다
void Battle::MSpellBlizzard() {
    const int t = target_;
    SceneShaded(3);
    SetEffFrame(0x19, 0);
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    const int ex = sx + (FrameSize(t, 0) >> 1);
    const int ey = sy + (FrameSize(t, 1) >> 1) - 0x28;
    const std::uint8_t* spr = PcSprite(t);
    e_.SelectShade(3);
    Sfx(7);
    for (bool done = false; !done;) {
        if (10 < EffFrame(0x19)) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr + 4, e_.shade, D());
        }
        done = PlayEffectFlip(ex, ey, 0x19);
        Present();
    }
    SceneWithPanelParty();
    PcAt(t, sx, sy);
    e_.SelectShade(3);
    for (int k = 0; k <= 0x0B; ++k) {
        if (k % 4 != 0) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr + 4, e_.shade, D());
        }
        Present();
    }
    e_.SelectShade(7);
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SceneWithPanelParty();
    ShowNumber(x, y, 0x50, MonsterMagicDamage(t));
}

// 0x00030F0B (3 칼브리져드): 살아 있는 동료 모두에게 얼음
void Battle::MSpellBlizzardAll() {
    SceneShaded(3);
    const int n = pc_alive_n_;
    std::array<int, 5> px{}, py{}, ex{}, ey{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        PcAt(i, px[s], py[s]);
        ex[s] = px[s] + (FrameSize(i, 0) >> 1);
        ey[s] = (FrameSize(i, 1) >> 1) + py[s] - 0x28;
        spr[s] = PcSprite(i);
    }
    SetEffFrame(0x19, 0);
    e_.SelectShade(3);
    Sfx(7);
    RunTicks(0x19, [&] {
        if (10 < EffFrame(0x19)) {
            for (int k = 0; k < n; ++k) {
                const std::size_t s = static_cast<std::size_t>(k);
                video::DrawPlanarSpriteRemapped(e_.Vga(), px[s], py[s], spr[s] + 4, e_.shade, D());
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffectFlip(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x19);
        }
    });
    e_.SelectShade(7);
    SceneShaded(3);
    DrawParty();
    DrawMonsters();
    Present();
    Present();
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        ShowNumber(x, y, 0x50, MonsterMagicDamageAll(i));
    }
}

// 0x0003130A (4 에어볼트): 화면이 번쩍이고 번개가 내리친다
void Battle::MSpellAirBolt() {
    const int t = target_;
    Sfx(4);
    const int ex = PS(t, 0x9328) - 10;
    const int ey = PS(t, 0x932A) - 0x7D + FrameSize(t, 1);
    const std::uint8_t* spr = PcSprite(t);
    SceneWithPanelParty();
    e_.FillPage(0x50, D());
    DrawParty();
    DrawMonsters();
    video::DrawPlanarSprite(e_.Vga(), ex, 0, EffectSprite(0x3F) + 4, D());
    Present();
    ClearOffscreen();
    SceneWithPanelParty();
    SetEffFrame(9, 0);
    RunTicks(9, [&] { ShowEffectFlip(ex, ey, 9); });
    SceneWithPanelParty();
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    for (int k = 0; k <= 9; ++k) {
        if (k % 4 != 0) {
            video::DrawPlanarSpriteSolid(e_.Vga(), sx, sy, spr + 4, 0x50, D());
        }
        Present();
    }
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SceneWithPanelParty();
    ShowNumber(x, y, 0x50, MonsterMagicDamage(t));
}

// 0x0002FD20: 장신구 (0x8D~0xA2) 의 속성이 5(모두) 이거나 status 면 그 상태에 걸리지 않는다
bool Battle::StatusImmune(int t, int status) {
    if (e_.CheatOn(Cheat::kInvincible)) {
        return true;
    }
    const auto check = [&](int w) {
        const std::uint8_t* r = e_.WeaponRecord(w);
        return r && (r[0x33] == 5 || r[0x33] == status);
    };
    const int a = P(t)[0x93E8];
    if (a >= 0x8D && a <= 0xA2) {
        return check(a);
    }
    const int b = P(t)[0x93E9];
    return b > 0x8C && b < 0xA3 && check(b);
}

// 0x000301BB: 동료 레벨 - 몬스터 레벨 + 5 (0~10). 0~9 난수가 이보다 크면 상태에 걸린다.
int Battle::ResistLevel(int t) {
    if (e_.CheatOn(Cheat::kInvincible)) {
        return 10;  // 0~9 난수보다 언제나 크다: 상태 이상과 즉사가 걸리지 않는다
    }
    return std::clamp(P(t)[0x938D] - M(mon_turn_)[0x7B] + 5, 0, 10);
}

// 0x000316DB (5 칼에어볼트): 번개가 동료마다 떨어지고 화면이 하얘졌다 돌아온다
void Battle::MSpellAirBoltAll() {
    Sfx(4);
    const std::uint8_t* bolt = EffectSprite(0x3F) + 4;
    const int n = pc_alive_n_;
    std::array<int, 5> px{}, py{}, ex{}, ey{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        PcAt(i, px[s], py[s]);
        ex[s] = px[s] - 10;
        ey[s] = py[s] - 0x7D + FrameSize(i, 1);
        spr[s] = PcSprite(i);
    }
    SceneShaded(3);
    for (int k = 0; k < n; ++k) {
        video::DrawPlanarSprite(e_.Vga(), ex[static_cast<std::size_t>(k)], 0, bolt, D());
        Present();
    }
    Present();
    Tint(6);
    ResetDac();
    ClearOffscreen();
    SceneWithPanelParty();
    SetEffFrame(9, 0);
    Sfx(4);
    RunTicks(9, [&] {
        if (9 < EffFrame(9)) {
            for (int k = 0; k < n; ++k) {
                const std::size_t s = static_cast<std::size_t>(k);
                video::DrawPlanarSpriteSolid(e_.Vga(), px[s], py[s], spr[s] + 4, 0x50, D());
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffectFlip(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 9);
        }
    });
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        ShowNumber(x, y, 0x50, MonsterMagicDamageAll(i));
    }
}

// 0x00031BD8 (6 포이즌): 독 기운이 감싸고, 맞으면 독 (공격·방어 반)
void Battle::MSpellPoison() {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(0x1C, 0);
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    const int ex = sx + (FrameSize(t, 0) >> 1);
    const int ey = sy - 0x1E + (FrameSize(t, 1) >> 1);
    const std::uint8_t* spr = PcSprite(t);
    e_.SelectShade(1);
    Sfx(0x11);
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 0x1C);
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    PcAt(t, sx, sy);
    e_.SelectShade(1);
    for (int k = 0; k <= 0x0B; ++k) {
        if (k % 4 != 0) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr + 4, e_.shade, D());
        }
        Present();
    }
    e_.SelectShade(7);
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SceneWithPanelParty();
    const int dmg = MonsterMagicDamage(t);
    if (dmg != 0) {
        ShowNumber(x, y, 0x50, dmg);
    }
    if (StatusImmune(t, 3)) {
        ShowNumber(x, y, 0x50, 0);
        return;
    }
    if (P(t)[0x93E3] == 1 && PU(t, 0x936B) != 0) {
        const int resist = ResistLevel(t);
        if (resist < Rand(10)) {
            P(t)[0x93E3] = 3;
            SetPI(t, 8, 1);
            SetPI(t, 0x0C, 1);
            SetP16(t, 0x9375, PU(t, 0x9375) >> 1);
            SetP16(t, 0x9379, PU(t, 0x9379) >> 1);
        } else {
            ShowNumber(x, y, 0x50, 0);
        }
    }
}

// 0x00031FFF (7 데스): 저승사자가 내려와 동료를 끌어 올린다. 걸리지 않으면 혼자 올라간다.
void Battle::MSpellDeath() {
    const int t = target_;
    Sfx(0x12);
    FillRectOn(0, 0, 0x160, 0x10, 0, e_.ShownAt());
    FillRectOn(0, 0, 0x160, 0xE8, 0, D());
    SceneShaded(4);
    SetEffFrame(0x1B, 0);
    const int x0 = PS(t, 0x9328);
    const int y0 = PS(t, 0x932A);
    const int ex = x0 - 0x1E + (FrameSize(t, 0) >> 1);
    const int ey = y0 - 0x6C;
    const std::uint8_t* spr = PcSprite(t) + 4;
    for (bool done = false; !done;) {
        done = PlayEffectFlip(ex, ey, 0x1B);
        Present();
    }
    const std::uint8_t* reaper = EffectSprite(0xA4);
    const int rh = reaper[2];
    const auto frame = [&](int ry, int py) {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            if (i == t) {
                WaitShown();
                DrawClipped(ex, ry, reaper);
                video::DrawPlanarSpriteRemapped(e_.Vga(), x0, py, spr, e_.shade, D());
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    };
    ClearOffscreen();
    SceneWithPanel();
    e_.SelectShade(4);
    for (int y = y0; y0 - 0x14 < y; y -= 5) {
        frame(y - rh, y);
    }
    e_.SelectShade(7);
    int y = y0 - 0x14;
    if (ResistLevel(t) < Rand(10)) {
        ClearOffscreen();
        SceneWithPanel();
        e_.SelectShade(4);
        for (; 0x10 < y - rh; y -= 5) {
            frame(y - rh, y);
        }
        for (const int bottom = PS(t, 0x932A); y < bottom; y += 6) {
            frame(0x10, y);
        }
        e_.SelectShade(7);
        SetP16(t, 0x936B, 0);
    } else {
        SceneWithPanelParty();
        for (; 0 < y; y -= 5) {
            DrawClipped(ex, y - rh, reaper);
            Present();
        }
    }
}

// 프뉴마의 흰 줄 7개 (0x000326BB). phase 0 은 처음 50프레임, 1 은 뒤 60프레임의 굵기 표
void Battle::WhiteBands(int k, int phase) {
    const int h[7] = {
        ((phase == 0 ? k & 2 : k & 1)) + 1, (k & 2) + 1, (k & 4) + 1, (k & 4) + 1, ((k + 1) & 6) + 1, ((k + 2) & 6) + 1,
        ((k + 2) & 8) + 1,
    };
    const int range[7] = {100, 0x6E, 0x78, 0x82, 0x8C, 0x96, 0xA0};
    const int base[7] = {0x50, 0x50, 0x3C, 0x3C, 0x37, 0x37, 0x32};
    for (int b = 0; b < 7; ++b) {
        FillRect(0x10, Rand(range[b]) + base[b], 0x140, h[b], 0xFF);
    }
}

// 0x000326BB (8 프뉴마): 화면이 푸르게 어두워지고 흰 줄이 번쩍인다. 견디지 못한 동료는 밀려나 쓰러진다.
void Battle::MSpellPneuma() {
    Sfx(10);
    const std::uint8_t* pal = e_.TargetPalette();
    for (int c = 0; c < 0xFF; ++c) {
        e_.Vga().SetDac(c, pal[c * 3] / 2, pal[c * 3 + 1] / 2, pal[c * 3 + 2]);
    }
    SceneWithPanelParty();
    for (int k = 0; k < 0x32; ++k) {
        WhiteBands(k, 0);
        Present();
        e_.Delay(1);
    }
    std::array<int, 5> hit{};
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = draw_order_[n];
        hit[static_cast<std::size_t>(i)] = 0;
        if (P(i)[0x93E3] != 5 && ResistLevel(i) < Rand(10)) {
            hit[static_cast<std::size_t>(i)] = 1;
        }
    }
    FillRectOn(0x150, 0x10, 8, 200, 0, D());
    FillRectOn(0x150, 0x10, 8, 200, 0, e_.ShownAt());
    video::CopyRectWrapDest(e_.Vga(), 0x150, 0x10, 8, 200, C(), D());
    SceneWithPanel();
    for (int k = 0; k < 0x3C; ++k) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            DrawPc(PS(i, 0x9328) + (hit[static_cast<std::size_t>(i)] ? k * 2 : 0), PS(i, 0x932A), i);
        }
        WhiteBands(k, 1);
        Present();
    }
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        if (hit[n]) {
            SetP16(static_cast<int>(n), 0x936B, 0);
        }
    }
    ResetDac();
    DrawParty();
    Present();
}

// 0x00032CEE (9 비오스): 몬스터 하나의 체력을 시전자 마법력 x 4 만큼 채운다
void Battle::MSpellBios() {
    const int m = target_;
    Sfx(0x10);
    SceneWithPanelParty();
    int x = S16(M(m) + 0x24) + 7 + S16(M(m) + 0x89);
    int y = S16(M(m) + 0x26) - 0x19 + S16(M(m) + 0x8B);
    SetEffFrame(7, 0);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 7);
        Present();
    }
    int heal = static_cast<std::int16_t>(MI(mon_turn_, 0x73) << 2);
    if (MI(m, 0x53) < MI(m, 0x4F) + heal) {
        heal = static_cast<std::int16_t>(MI(m, 0x53) - MI(m, 0x4F));
        SetMI(m, 0x4F, MI(m, 0x53));
    } else {
        SetMI(m, 0x4F, MI(m, 0x4F) + heal);
    }
    x = S16(M(m) + 0x89) + S16(M(m) + 0x24);
    y = S16(M(m) + 0x8B) + S16(M(m) + 0x26);
    SceneWithPanelParty();
    if (heal != 0) {
        ShowNumber(x, y, 0x48, heal);
    }
}

// 0x00032F51 (10 비오스로): 살아 있는 몬스터 모두 (마법력 x 16 / 몬스터 수)
void Battle::MSpellBiosAll() {
    const int n = mon_alive_n_;
    std::array<int, 5> x0{}, ex{}, ey{}, nx{}, heal{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        x0[s] = S16(M(m) + 0x24);
        ex[s] = x0[s] + S16(M(m) + 0x89) + 5;
        ey[s] = S16(M(m) + 0x26) + S16(M(m) + 0x8B) - 0x19;
    }
    Sfx(0x10);
    SceneWithPanelParty();
    SetEffFrame(7, 0);
    RunTicks(7, [&] {
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 7);
        }
    });
    SceneWithPanelParty();
    const int amount = (MI(mon_turn_, 0x73) << 4) / std::max(1, n);
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        nx[s] = (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) + x0[s];
        heal[s] = static_cast<std::int16_t>(amount);
        if (MI(m, 0x53) < MI(m, 0x4F) + amount) {
            heal[s] = static_cast<std::int16_t>(MI(m, 0x53) - MI(m, 0x4F));
            SetMI(m, 0x4F, MI(m, 0x53));
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) + amount);
        }
    }
    for (int k = 0; k < n; ++k) {
        const std::size_t s = static_cast<std::size_t>(k);
        if (heal[s] != 0) {
            ShowNumber(nx[s], ey[s], 0x48, heal[s]);
        }
    }
}

// 0x000332CD (12 에스너): 빛이 몬스터 위로 내려와 상태 4 를 푼다. 아니면 빗나감.
void Battle::MSpellEsna() {
    const int m = target_;
    SceneDeath(static_cast<int>(mon_.size()));
    const int my = S16(M(m) + 0x26);
    const int x = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) - 0x10;
    int bottom = mon_[static_cast<std::size_t>(m)].sprite[2] + my - 5;
    const std::uint8_t* light = EffectSprite(0x187);
    SetEffFrame(0x1F, 0);
    DrawMonsters();
    e_.Flip();
    ClearOffscreen();
    SceneDeath(static_cast<int>(mon_.size()));
    video::RemapRect(e_.Vga(), 0x10, 0x10, 0x140, 200, e_.shade, D());
    DrawMonsters();
    Sfx(0x10);
    // 원본은 이 동안 넘기지 않고 귀선만 기다린다 (그리는 페이지는 아래에서 한꺼번에 보인다)
    for (int y = 0x0F; y < bottom; y += 3) {
        DrawClipped(x, y, light);
        for (int k = 0; k < mon_alive_n_; ++k) {
            const int o = mon_alive_[static_cast<std::size_t>(k)];
            if (my <= S16(M(o) + 0x26)) {
                video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                        D());
            }
        }
        WaitShown();
    }
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, e_.ShownAt(), D());
    WaitShown();
    bottom = S16(M(m) + 0x26) + (mon_[static_cast<std::size_t>(m)].sprite[2] - 0x14);
    SetEffFrame(0x1F, 0);
    for (int y = 0x0F; y < bottom; y += 2) {
        PlayEffect(x, y, 0x1F);
        Present();
    }
    if (MI(m, 0x10) == 4) {
        SetMI(m, 0x10, 1);
    } else {
        SceneWithPanelParty();
        ShowNumber(S16(M(m) + 0x89) + S16(M(m) + 0x24), S16(M(m) + 0x8B) + S16(M(m) + 0x26), 0x50, 0);
    }
}

// 0x00033AC1: 몬스터 하나에 효과 세트 set (같은 줄의 몬스터 위에, 아래 줄 몬스터는 위에 다시)
void Battle::MonsterBuffEffect(int set) {
    const int m = target_;
    SceneWithPanelParty();
    const int my = S16(M(m) + 0x26);
    const int x = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) + 0x0D;
    const int y = mon_[static_cast<std::size_t>(m)].sprite[2] + my - 10;
    SetEffFrame(set, 0);
    Sfx(0x13);
    RunTicks(set, [&] {
        for (int k = 0; k < mon_alive_n_; ++k) {
            const int o = mon_alive_[static_cast<std::size_t>(k)];
            if (my == S16(M(o) + 0x26)) {
                ShowEffect(x, y, set);
            }
            if (my < S16(M(o) + 0x26)) {
                video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                        D());
            }
        }
    });
}

// 0x000336F2 (13 소테리아): 돌이 된 몬스터 (상태 2) 를 푼다
void Battle::MSpellCureStone() {
    const int m = target_;
    SceneWithPanelParty();
    const int x = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) - 5;
    const int y = (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1) + S16(M(m) + 0x26) - 7;
    SetEffFrame(0x0B, 0);
    if (MI(m, 0x10) == 2) {
        Sfx(7);
        for (bool done = false; !done;) {
            done = PlayEffectFlip(x, y, 0x0B);
            Present();
        }
        SetMI(m, 0x10, 1);
    } else {
        SceneWithPanelParty();
        ShowNumber(S16(M(m) + 0x89) + S16(M(m) + 0x24) + 5, S16(M(m) + 0x8B) + S16(M(m) + 0x26), 0x50, 0);
    }
}

// 0x000338C0 (14 언포이즌): 독 (상태 3) 을 풀고 줄었던 공격·방어를 되돌린다
void Battle::MSpellCurePoison() {
    const int m = target_;
    SceneWithPanelParty();
    const int x = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) - 5;
    const int y = (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1) + S16(M(m) + 0x26) - 7;
    SetEffFrame(0x0C, 0);
    if (MI(m, 0x10) == 3) {
        Sfx(0x11);
        for (bool done = false; !done;) {
            done = PlayEffectFlip(x, y, 0x0C);
            Present();
        }
        SetMI(m, 0x10, 1);
        SetMI(m, 0x6B, MI(m, 0x6B) << 1);
        SetMI(m, 0x6F, MI(m, 0x6F) << 1);
    } else {
        SceneWithPanelParty();
        ShowNumber(S16(M(m) + 0x89) + S16(M(m) + 0x24) + 5, S16(M(m) + 0x8B) + S16(M(m) + 0x26), 0x50, 0);
    }
}

// 0x00033C7B / 0x00033D24 / 0x00033EE5: 몬스터 능력치 field 에 시전자 마법력 / 4 (5000 까지)
void Battle::MSpellBuff(int field, int set, int cap, bool quarter) {
    const int m = target_;
    MonsterBuffEffect(set);
    const int amount = static_cast<std::int16_t>(quarter ? MI(mon_turn_, 0x73) / 4 : MI(mon_turn_, 0x73) >> 1);
    if (amount + MI(m, field) < cap + 1) {
        SetMI(m, field, MI(m, field) + amount);
    } else {
        SetMI(m, field, cap);
    }
}

// 0x00033DEE (17 스핌): 속도가 처음 값보다 높지 않을 때만 마법력 / 2 만큼 (400 까지)
void Battle::MSpellSpeed() {
    const int m = target_;
    MonsterBuffEffect(0x23);
    if (MI(m, 0x77) <= MI(m, 0x18)) {
        const int amount = static_cast<std::int16_t>(MI(mon_turn_, 0x73) >> 1);
        SetMI(m, 0x77, amount + MI(m, 0x77) < 0x191 ? MI(m, 0x77) + amount : 400);
    }
}

// 0x00033FAF (19 타르카): 일격 확률 +1 (10 까지)
void Battle::MSpellTarka() {
    const int m = target_;
    MonsterBuffEffect(0x2B);
    if (++M(m)[0x7D] > 9) {
        M(m)[0x7D] = 10;
    }
}

// 0x00034267 (21 바이샤): 회피 +1 (10 까지)
void Battle::MSpellVaisha() {
    const int m = target_;
    MonsterBuffEffect(0x2C);
    if (++M(m)[0x7C] > 9) {
        M(m)[0x7C] = 10;
    }
}

// 0x00034028 (20 리타르카): 동료의 일격값 -1
void Battle::MSpellRetarka() {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(1, 0);
    const int x0 = PS(t, 0x9328);
    const int y0 = PS(t, 0x932A);
    const int ex = x0 + (FrameSize(t, 0) >> 1);
    const int ey = (FrameSize(t, 1) >> 1) + y0;
    const std::uint8_t* spr = PcSprite(t) + 4;
    e_.SelectShade(0);
    Sfx(0x0F);
    for (bool done = false; !done;) {
        if (EffFrame(1) < 2) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), x0, y0, spr, e_.shade, D());
        }
        done = PlayEffectFlip(ex, ey, 1);
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    SceneWithPanelParty();
    if (PU(t, 0x9389) != 0) {
        SetP16(t, 0x9389, PU(t, 0x9389) - 1);
    }
}

// 0x000342E0 (22 언바이샤): 동료의 회피값 -1
void Battle::MSpellUnvaisha() {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(0x1A, 0);
    const int ex = PS(t, 0x9328) + (FrameSize(t, 0) >> 1);
    const int ey = PS(t, 0x932A) + (FrameSize(t, 1) >> 1);
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    const std::uint8_t* spr = PcSprite(t) + 4;
    Sfx(0x0F);
    e_.SelectShade(0);
    for (bool done = false; !done;) {
        if (EffFrame(0x1A) < 2) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
        }
        done = PlayEffectFlip(ex, ey, 0x1A);
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    PcAt(t, sx, sy);
    e_.SelectShade(0);
    for (int k = 0; k <= 0x0B; ++k) {
        if (k % 4 != 0) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
        }
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    if (PU(t, 0x9385) != 0) {
        SetP16(t, 0x9385, PU(t, 0x9385) - 1);
    }
}

// 고른 성분을 1/k 로 어둡게 했다가 되돌리기를 세 번 (색 0~0xFE, 귀선마다 한 단계)
void Battle::DimFlash(bool r, bool g, bool b) {
    const std::uint8_t* pal = e_.TargetPalette();
    const auto apply = [&](int k) {
        for (int c = 0; c < 0xFF; ++c) {
            const int v[3] = {pal[c * 3], pal[c * 3 + 1], pal[c * 3 + 2]};
            e_.Vga().SetDac(c, static_cast<std::uint8_t>(r ? v[0] / k : v[0]), static_cast<std::uint8_t>(g ? v[1] / k : v[1]),
                            static_cast<std::uint8_t>(b ? v[2] / k : v[2]));
        }
        WaitShown();
    };
    for (int round = 0; round < 3; ++round) {
        for (int k = 1; k < 10; ++k) apply(k);
        apply(10);
        for (int k = 10; k > 1; --k) apply(k);
        apply(1);
    }
    apply(1);
}

// 0x00034604 (23 언파르죤): 모두의 마법력을 0 으로 (원래 값은 동료 +0x30, 몬스터 +0x1C 에)
void Battle::MSpellUnparzon() {
    SceneWithPanelParty();
    Present();
    Sfx(0x13);
    DimFlash(false, true, true);
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = draw_order_[n];
        if (PI(i, 0x30) == 0) {
            SetPI(i, 0x30, PU(i, 0x9381));
            SetP16(i, 0x9381, 0);
        }
    }
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x1C) == 0) {
            SetMI(m, 0x1C, MI(m, 0x73));
            SetMI(m, 0x73, 0);
        }
    }
}

// 0x000349BF (24 파르죤): 모두의 마법력을 두 배로 (동료는 기본값 x 2)
void Battle::MSpellParzon() {
    SceneWithPanelParty();
    Present();
    Sfx(0x13);
    DimFlash(true, true, false);
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        if (PI(i, 0x30) == 0) {
            SetPI(i, 0x30, PU(i, 0x9381));
            SetP16(i, 0x9381, PS(i, 0x937F) * 2);
        }
    }
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x1C) == 0) {
            SetMI(m, 0x1C, MI(m, 0x73));
            SetMI(m, 0x73, MI(m, 0x73) * 2);
        }
    }
}

// 0x00034DA0 (26 사마가엘, 체력) / 0x000354CA (27 소우로엘, 마력): 기운을 빨아 몬스터가 가져간다
void Battle::MSpellDrain(bool mp) {
    const int t = target_;
    const int set = mp ? 0x25 : 0x24;
    Sfx(0x0B);
    const std::uint8_t* spr = PcSprite(t) + 4;
    SceneWithPanelParty();
    SetEffFrame(set, 0);
    const int ty = PS(t, 0x932A);
    int x = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 5;
    int y = (FrameSize(t, 1) >> 1) + ty - 5;
    const int sh0 = PcShift(t, 0);
    const int sh1 = PcShift(t, 1);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, set);
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (ty < PS(i, 0x932A)) {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    }
    const auto blink = [&](int table) {
        SceneWithPanel();
        e_.SelectShade(table);
        for (int k = 0; k < 0x0B; ++k) {
            for (std::size_t n = 0; n < pc_.size(); ++n) {
                const int i = draw_order_[n];
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                if (k % 4 != 0 && i == t) {
                    video::DrawPlanarSpriteRemapped(e_.Vga(), PS(i, 0x9328) + sh0, PS(i, 0x932A) + sh1, spr, e_.shade, D());
                }
            }
            Present();
        }
        e_.SelectShade(7);
        SceneWithPanelParty();
    };
    if (mp) {
        SceneWithPanelParty();
        Present();
        Tint(2);
        ResetDac();
        blink(3);
    } else {
        blink(2);
        Present();
        Tint(0);
        ResetDac();
        SceneWithPanelParty();
    }
    // 몬스터 쪽으로 거꾸로 돌아간다
    const int m = mon_turn_;
    const int my = S16(M(m) + 0x26);
    x = S16(M(m) + 0x24) + S16(M(m) + 0x89) + 10;
    y = my + S16(M(m) + 0x8B) + 5;
    SetEffFrame(set, EffCount(set) - 1);
    tick_ = 0;
    do {
        do {
            for (int k = 0; k < mon_alive_n_; ++k) {
                const int o = mon_alive_[static_cast<std::size_t>(k)];
                video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                        D());
                if (my == S16(M(o) + 0x26)) {
                    ShowEffect(x, y, set);
                }
            }
            Present();
        } while (tick_ == 0);
        tick_ = 0;
        SetEffFrame(set, EffFrame(set) - 1);
    } while (-1 < EffFrame(set));
    const int field = mp ? 0x936F : 0x936B;
    int amount = mp ? MI(m, 0x73) / 4 : MI(m, 0x73) * 2;
    if (PU(t, field) < amount) {
        amount = PU(t, field);
        SetP16(t, field, 0);
    } else {
        SetP16(t, field, PU(t, field) - amount);
    }
    SceneWithPanelParty();
    int nx = 0, ny = 0;
    PcNumberAt(t, nx, ny);
    ShowNumber(nx, ny, mp ? 1 : 0x50, amount);
    const int cur = mp ? 0x57 : 0x4F;
    const int max = mp ? 0x5B : 0x53;
    if (MI(m, max) < MI(m, cur) + amount) {
        amount = MI(m, max) - MI(m, cur);
        SetMI(m, cur, MI(m, max));
    } else {
        SetMI(m, cur, MI(m, cur) + amount);
    }
    SceneWithPanelParty();
    if (amount != 0) {
        ShowNumber(S16(M(m) + 0x24) + S16(M(m) + 0x89), S16(M(m) + 0x26) + S16(M(m) + 0x8B), mp ? 0x87 : 0x48, amount);
    }
}

// 대상보다 아래 줄 (y 가 큰) 동료를 다시 그린다 (효과 위에 겹치도록)
void Battle::RedrawBelow(int y) {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = draw_order_[n];
        if (y < PS(i, 0x932A)) {
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
        }
    }
}

// 0x00035BFE (28 데토나): 상태 4 (혼란) 를 건다
void Battle::MSpellDetona() {
    const int t = target_;
    Sfx(0x13);
    SceneWithPanelParty();
    SetEffFrame(0x26, 0);
    const int ty = PS(t, 0x932A);
    const int ex = (FrameSize(t, 0) >> 1) + PS(t, 0x9328) - 0x23;
    const int ey = FrameSize(t, 1) + ty - 0x4C;
    const std::uint8_t* spr = PcSprite(t) + 4;
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 0x26);
        RedrawBelow(ty);
        Present();
    }
    SceneWithPanelParty();
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    e_.SelectShade(3);
    for (int k = 0; k <= 0x0B; ++k) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (i == t) {
                if (k % 4 == 0) {
                    video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
                } else {
                    video::DrawPlanarSprite(e_.Vga(), sx, sy, spr, D());
                }
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    if (!StatusImmune(t, 4) && ResistLevel(t) < Rand(10)) {
        P(t)[0x93E3] = 4;
    } else {
        ShowNumber(x, y, 0x16, 0);
    }
}

// 0x00036335 (30 툰도): 돌 (상태 2) 로 만든다
void Battle::MSpellTundo() {
    const int t = target_;
    Sfx(7);
    SceneWithPanelParty();
    SetEffFrame(0x28, 0);
    const int x0 = PS(t, 0x9328);
    const int y0 = PS(t, 0x932A);
    const int ex = (FrameSize(t, 0) >> 1) - 0x0F + x0;
    const int ey = y0 - 0x28 + (FrameSize(t, 1) >> 1);
    const int sx = x0 + PcShift(t, 0);
    const int sy = y0 + PcShift(t, 1);
    const std::uint8_t* spr = PcSprite(t) + 4;
    e_.SelectShade(4);
    for (bool done = false; !done;) {
        if (0x0B < EffFrame(0x28)) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
        }
        RedrawBelow(y0);
        done = PlayEffect(ex, ey, 0x28);
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanel();
    e_.SelectShade(4);
    for (int k = 0; k <= 0x0B; ++k) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (i == t && k % 4 != 0) {
                video::DrawPlanarSpriteRemapped(e_.Vga(), PS(t, 0x9328), PS(t, 0x932A), spr, e_.shade, D());
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    if (StatusImmune(t, 2)) {
        ShowNumber(x, y, 0x16, 0);
    } else if (ResistLevel(t) < Rand(10)) {
        if (P(t)[0x93E3] == 1) {
            P(t)[0x93E3] = 2;
            SetPI(t, 8, 2);
            SetPI(t, 0x0C, 2);
        }
    } else {
        ShowNumber(x, y, 7, 0);
    }
}

// 0x00036031 (29 바리어): 시전자에게 막 (+0x20) = 마법력 x 4. 이미 그보다 크면 아무 일 없다.
void Battle::MSpellBarrier() {
    const int m = mon_turn_;
    Sfx(0x13);
    SceneDeath(static_cast<int>(mon_.size()));
    const int mx = S16(M(m) + 0x24);
    const int my = S16(M(m) + 0x26);
    const int w = mon_[static_cast<std::size_t>(m)].sprite[0];
    const int h = mon_[static_cast<std::size_t>(m)].sprite[2];
    const int target = MI(m, 0x73) * 4;
    int gained = 0;
    if (MI(m, 0x20) < target) {
        SetEffFrame(0x27, 0);
        tick_ = 0;
        for (int loops = 4; 0 < loops;) {
            for (int k = 0; k < mon_alive_n_; ++k) {
                const int o = mon_alive_[static_cast<std::size_t>(k)];
                video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                        D());
                if (S16(M(o) + 0x26) == my) {
                    WaitShown();
                    ShowEffectFlip(mx + w + 5, my - 0x14 + (h >> 1), 0x27);
                }
            }
            Present();
            if (tick_ != 0) {
                tick_ = 0;
                SetEffFrame(0x27, EffFrame(0x27) + 1);
                if (EffCount(0x27) <= EffFrame(0x27)) {
                    SetEffFrame(0x27, 0);
                    --loops;
                }
            }
        }
        gained = target - MI(m, 0x20);
        SetMI(m, 0x20, target);
    }
    SceneWithPanelParty();
    if (gained != 0) {
        ShowNumber(S16(M(m) + 0x24) + w, S16(M(m) + 0x26) + S16(M(m) + 0x8B), 0x48, gained);
    }
}

// 0x000367B0 (34 엘프림): 몬스터 하나를 (시전자 +0x63 / 10) x 128 만큼 낫게 한다 (2틱마다 한 프레임)
void Battle::MSpellElprim() {
    const int m = target_;
    Sfx(8);
    SceneWithPanelParty();
    const int x0 = S16(M(m) + 0x24);
    const int w = mon_[static_cast<std::size_t>(m)].sprite[0];
    const int y0 = S16(M(m) + 0x26);
    const int dy = S16(M(m) + 0x8B);
    tick_ = 0;
    SetEffFrame(6, 0);
    do {
        do {
            for (int k = 0; k < mon_alive_n_; ++k) {
                // 원본은 고른 몬스터만 몬스터 수만큼 다시 그린다
                video::DrawPlanarSprite(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26), mon_[static_cast<std::size_t>(m)].sprite + 4,
                                        D());
                if (S16(M(m) + 0x26) == y0) {
                    ShowEffect(x0 + (w >> 1) - 0x1D, y0 + dy, 6);
                }
            }
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(6, EffFrame(6) + 1);
    } while (EffFrame(6) < EffCount(6));
    int heal = (MI(mon_turn_, 0x63) / 10) * 0x80;
    if (MI(m, 0x53) < MI(m, 0x4F) + heal) {
        heal = MI(m, 0x53) - MI(m, 0x4F);
    }
    SetMI(m, 0x4F, MI(m, 0x4F) + heal);
    SceneWithPanelParty();
    if (heal != 0) {
        ShowNumber(S16(M(m) + 0x24) + S16(M(m) + 0x89), S16(M(m) + 0x26) + S16(M(m) + 0x8B), 0x48, heal);
    }
}

// 0x00036AA4 (35 엘프림즈) / 0x00036DD6 (36 메가엘프리마): 살아 있는 몬스터 모두를 낫게 한다
void Battle::MSpellElprimAll(bool mega) {
    const int n = mon_alive_n_;
    const int set = mega ? 0x29 : 6;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        ex[s] = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) + (mega ? 5 : -0x1D);
        ey[s] = S16(M(m) + 0x26) + S16(M(m) + 0x8B) - (mega ? 0x14 : 0);
    }
    Sfx(8);
    SceneWithPanelParty();
    tick_ = 0;
    SetEffFrame(set, 0);
    do {
        do {
            for (int k = 0; k < n; ++k) {
                const int m = mon_alive_[static_cast<std::size_t>(k)];
                video::DrawPlanarSprite(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26), mon_[static_cast<std::size_t>(m)].sprite + 4,
                                        D());
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], set);
            }
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(set, EffFrame(set) + 1);
    } while (EffFrame(set) < EffCount(set));
    const int power = MI(mon_turn_, 0x63) / 10;
    // 메가는 원본처럼 앞 몬스터에서 줄어든 값을 다음 몬스터에도 쓴다
    int amount = mega ? power * (500 / std::max<int>(1, static_cast<int>(pc_.size()))) : 0;
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (!mega) {
            amount = (power << 8) / std::max(1, n);
        }
        if (MI(m, 0x53) < MI(m, 0x4F) + amount) {
            amount = MI(m, 0x53) - MI(m, 0x4F);
        }
        SetMI(m, 0x4F, MI(m, 0x4F) + amount);
        SceneWithPanelParty();
        if (amount != 0) {
            ShowNumber(S16(M(m) + 0x24) + S16(M(m) + 0x89), S16(M(m) + 0x26) + S16(M(m) + 0x8B), 0x48, amount);
        }
    }
}

// 0x0003710A (38 엘가임): 화면이 하얘진 뒤 38.VIS, 동료와 몬스터 모두 체력을 가득 채운다
void Battle::MSpellElgaim() {
    Tint(6);
    ResetDac();
    SceneDeath(static_cast<int>(mon_.size()));
    Sfx(0x1E);
    PlayVisOverlay("38.VIS", true);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const int heal = PU(i, 0x936D) - PU(i, 0x936B);
        SetP16(i, 0x936B, PU(i, 0x936B) + heal);
        if (heal != 0) {
            int x = 0, y = 0;
            PcNumberAt(i, x, y);
            ShowNumber(x, y, 0x48, heal);
        }
    }
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int heal = MI(m, 0x53) - MI(m, 0x4F);
        SetMI(m, 0x4F, MI(m, 0x4F) + heal);
        if (heal != 0) {
            ShowNumber(S16(M(m) + 0x24) + S16(M(m) + 0x89), S16(M(m) + 0x26) + S16(M(m) + 0x8B), 0x48, heal);
        }
    }
}

// 0x000373A3 (39 코룬푸): 39.VIS, 동료 모두에게 (+0x63 / 10) x 700 / 동료 수. 방어력보다 작으면 0.
void Battle::MSpellKorunpu() {
    std::array<int, 5> x0{}, y0{};
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        x0[static_cast<std::size_t>(k)] = PS(i, 0x9328);
        y0[static_cast<std::size_t>(k)] = PS(i, 0x932A);
    }
    ClearOffscreen();
    SceneDeath(static_cast<int>(mon_.size()));
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    Sfx(0x21);
    PlayVisOverlay("39.VIS", true);
    const int total = (MI(mon_turn_, 0x63) / 10) * 700;
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int dmg = static_cast<std::int16_t>(total / std::max(1, pc_alive_n_));
        if (dmg < PU(i, 0x9379)) {
            dmg = 0;
        }
        if (PU(i, 0x936B) < dmg) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        const int nx = (FrameSize(i, 0) >> 1) + x0[static_cast<std::size_t>(k)];
        const int ny = FrameSize(i, 1) + y0[static_cast<std::size_t>(k)] - 0x2D;
        ShowNumber(nx, ny, 0x50, dmg);
    }
}

// 0x000377D3 (40 레이업) / 0x00037A71 (41 마니레에업): 공격력 + (+0x63 / 10) x 32 (5000 까지), 효과 0x2E 세 바퀴
void Battle::MSpellLayup(bool all) {
    // 모두에게 거는 경우 원본은 지난 대상 번호를 그대로 쓴다. 몬스터 번호가 아니면 시전자로 바꾼다.
    const int m0 = target_ >= 0 && target_ < static_cast<int>(mon_.size()) ? target_ : mon_turn_;
    std::array<int, 5> ex{}, ey{};
    int count = 1;
    if (all) {
        count = mon_alive_n_;
        for (int k = 0; k < count; ++k) {
            const int m = mon_alive_[static_cast<std::size_t>(k)];
            ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) - 5;
            ey[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + S16(M(m) + 0x8B) - 0x14;
            Sfx(0x13);
        }
        SceneWithPanelParty();
    } else {
        SceneDeath(static_cast<int>(mon_.size()));
        ex[0] = S16(M(m0) + 0x24) + (mon_[static_cast<std::size_t>(m0)].sprite[0] >> 1) - 5;
        ey[0] = S16(M(m0) + 0x26) + S16(M(m0) + 0x8B) - 0x14;
        Sfx(0x13);
    }
    const int my = S16(M(m0) + 0x26);
    SetEffFrame(0x2E, 0);
    tick_ = 0;
    for (int loops = 3; loops != 0;) {
        for (int k = 0; k < mon_alive_n_; ++k) {
            const int o = mon_alive_[static_cast<std::size_t>(k)];
            video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                    D());
            if (all) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x2E);
            } else if (my == S16(M(o) + 0x26)) {
                ShowEffect(ex[0], ey[0], 0x2E);
            }
        }
        Present();
        if (1 < tick_) {
            tick_ = 0;
            SetEffFrame(0x2E, EffFrame(0x2E) + 1);
            if (EffCount(0x2E) <= EffFrame(0x2E)) {
                SetEffFrame(0x2E, 0);
                --loops;
            }
        }
    }
    const int amount = (MI(mon_turn_, 0x63) / 10) * 0x20;
    for (int k = 0; k < count; ++k) {
        const int m = all ? mon_alive_[static_cast<std::size_t>(k)] : m0;
        const int add = all ? amount : static_cast<std::int16_t>(amount);
        SetMI(m, 0x6B, add + MI(m, 0x6B) < 5000 ? MI(m, 0x6B) + add : 5000);
    }
}

// 0x00037D56 (42 하프의 유혹): 42.VIS. 견디지 못한 동료는 공격력이 반으로
void Battle::MSpellHarp() {
    Sfx(0x1F);
    Tint(6);
    ResetDac();
    SceneDeath(static_cast<int>(mon_.size()));
    PlayVisOverlay("42.VIS", true);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        if (ResistLevel(i) < Rand(10)) {
            const int half = PU(i, 0x9375) >> 1;
            SetP16(i, 0x9375, PU(i, 0x9375) - half < 0 ? 0 : PU(i, 0x9375) - half);
        }
    }
}

// 0x00037F58 (43 레시이): 화면이 붉어지고 43.VIS, 동료 모두에게 (+0x63 / 10) x 256 - 방어력
void Battle::MSpellResii() {
    Tint(0);
    ResetDac();
    std::array<int, 5> x0{}, y0{};
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        x0[static_cast<std::size_t>(k)] = PS(i, 0x9328);
        y0[static_cast<std::size_t>(k)] = PS(i, 0x932A);
    }
    SceneDeath(static_cast<int>(mon_.size()));
    Sfx(0x20);
    PlayVisOverlay("43.VIS");
    const int power = (MI(mon_turn_, 0x63) / 10) << 8;
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int dmg = power < PU(i, 0x9379) ? 0 : static_cast<std::int16_t>(power - PU(i, 0x9379));
        if (PU(i, 0x936B) < dmg) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber((FrameSize(i, 0) >> 1) + x0[static_cast<std::size_t>(k)], y0[static_cast<std::size_t>(k)] + FrameSize(i, 1) - 0x2D,
                   0x50, dmg);
    }
}

// 0x000381BC: 몬스터의 기술 공격 (효과 set). 0x2A 는 물리 피해, 0x18 은 레벨 차로 체력을 모두 앗는다.
// 막는 소환수 (+0x34) 나 보호막 (0x00071F68) 이 있으면 그쪽이 맞는다. 맞은 동료가 반격 상태면 되친다.
void Battle::MonsterSkillHit(int set) {
    const int t = target_;
    const int m = mon_turn_;
    SetEffFrame(set, 0);
    int x = 0, y = 0, dmg = 0;
    const auto instant = [&](int pool) {
        const int chance = std::clamp(5 - (P(t)[0x938D] - M(m)[0x7B]), 0, 10);
        return Rand(10) < chance ? pool : 0;
    };
    if (shield_ == 0) {
        if (PI(t, 0x34) == 0) {
            int ex = PS(t, 0x9328);
            y = PS(t, 0x932A) - 0x14;
            SetPI(t, 8, PI(t, 0x0C));
            if (PI(t, 0) % 2 == 0) {
                SetPI(t, 0x0C, 4);
                if (set == 0x2A) {
                    dmg = MonsterDamage(t);
                } else if (set == 0x18 && ResistLevel(t) < Rand(10)) {
                    dmg = PU(t, 0x936B);
                    SetP16(t, 0x936B, 0);
                }
            } else {
                ex -= 0x14;
                SetPI(t, 0x0C, 3);
            }
            SetI32(PAni(t) + 2, 1);
            SceneWithPanelParty();
            Sfx(0x18);
            for (bool done = false; !done;) {
                done = PlayEffect(ex, y, set);
                Present();
            }
            SceneWithPanel();
            SetPI(t, 0x38 + kAniSet + 2, 0);  // 원본은 루프가 남긴 1 로 세트 1 의 프레임을 지운다
            busy_[static_cast<std::size_t>(t)] = 1;
            while (busy_[static_cast<std::size_t>(t)] != 0) {
                DrawParty();
                Present();
                AdvanceAniOf(t);
            }
            SetPI(t, 0x0C, PI(t, 8));
            x = PS(t, 0x9328) + (FrameSize(t, 0) >> 1);
            y = y + FrameSize(t, 1) - 0x19;
            if (PI(t, 0) == 1) {
                SetPI(t, 0, 0);
            } else if (PI(t, 0) == 3) {
                SetPI(t, 0, 2);
            }
        } else {
            x = PS(t, 0x9328) - 0x0F;
            const int sy = PS(t, 0x932A);
            SetEffFrame(0x27, 0);
            SceneWithPanel();
            Sfx(0x18);
            for (bool done = false; !done;) {
                for (std::size_t n = 0; n < pc_.size(); ++n) {
                    const int i = draw_order_[n];
                    DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                    if (PS(i, 0x932A) == sy) {
                        ShowEffect(x, sy, 0x27);
                    }
                }
                done = PlayEffect(x, sy - 0x0F, set);
                Present();
            }
            y = FrameSize(t, 1) + sy - 0x2D;
            dmg = set == 0x2A ? MonsterPower() : set == 0x18 ? instant(static_cast<std::int16_t>(PI(t, 0x34))) : 0;
            if (PI(t, 0x34) < dmg) {
                dmg = static_cast<std::int16_t>(PI(t, 0x34));
                SetPI(t, 0x34, 0);
            } else {
                SetPI(t, 0x34, PI(t, 0x34) - dmg);
            }
        }
    } else {
        SceneWithPanel();
        Sfx(0x18);
        SetEffFrame(0x2D, 0);
        for (bool done = false; !done;) {
            AdvanceAni();
            DrawParty();
            ShowEffect(0xAA, 0x10, 0x2D);
            done = PlayEffect(0xAA, 0x42, set);
            Present();
        }
        x = 0xB4;
        y = 100;
        dmg = set == 0x2A ? MonsterPower() : set == 0x18 ? instant(static_cast<std::int16_t>(shield_)) : 0;
        if (dmg < shield_) {
            shield_ -= dmg;
        } else {
            dmg = static_cast<std::int16_t>(shield_);
            shield_ = 0;
        }
    }
    SceneWithPanelParty();
    ShowNumber(x, y, 0x50, dmg);
    if (PI(t, 0) > 1) {
        const int member = pc_turn_;
        const int panel = panel_y_;
        panel_y_ = 0x21;
        pc_turn_ = t;
        target_ = mon_turn_;
        Hit();
        SetPI(t, 0x0C, PI(t, 8));
        SetP16(t, 0x9328, PS(t, 0x932C));
        SetP16(t, 0x932A, PS(t, 0x932E));
        SetPI(t, 0, PI(t, 0) - 2);
        panel_y_ = panel;
        pc_turn_ = member;
        AliveMonsters();
    }
}

// 0x00038B47 (44 십자 베기): 공격력을 두 배로 해 기술 공격 0x2A
void Battle::MSpellCrossSlash() {
    const int m = mon_turn_;
    const int atk = static_cast<std::int16_t>(MI(m, 0x6B));
    SetMI(m, 0x6B, atk * 2);
    MonsterSkillHit(0x2A);
    SetMI(m, 0x6B, atk);
}

// 0x00038BC3 (45 검으로 막기): 시전자 +0x08 을 0 → 1, 2 → 3 (다음 공격을 한 번 막는다)
void Battle::MSpellSwordGuard() {
    const int m = mon_turn_;
    SceneWithPanelParty();
    const int x = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) - 5;
    const int y = S16(M(m) + 0x26) - 0x19 + S16(M(m) + 0x8B);
    SetEffFrame(7, 0);
    Sfx(0x10);
    RunTicks(7, [&] { ShowEffectFlip(x, y, 7); });
    if (MI(m, 8) == 0) {
        SetMI(m, 8, 1);
    } else if (MI(m, 8) == 2) {
        SetMI(m, 8, 3);
    }
}

// 0x00038D6E (47 회피공격): 시전자 +0x08 에 2 를 더한다 (맞으면 되친다, 2틱마다 한 프레임)
void Battle::MSpellDodge() {
    const int m = mon_turn_;
    SceneWithPanelParty();
    const int x = (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) + S16(M(m) + 0x24) - 5;
    const int y = S16(M(m) + 0x8B) + S16(M(m) + 0x26) - 0x19;
    SetEffFrame(7, 0);
    tick_ = 0;
    Sfx(0x10);
    do {
        do {
            ShowEffect(x, y, 7);
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(7, EffFrame(7) + 1);
    } while (EffFrame(7) < EffCount(7));
    if (MI(m, 8) < 2) {
        SetMI(m, 8, MI(m, 8) + 2);
    }
}

// 0x00038EB0 (48 튜르): 화면이 푸르러지고 48B.VIS, 동료 모두에게 (+0x63 / 10) x 256 - 방어력
void Battle::MSpellTur() {
    Tint(2);
    ResetDac();
    std::array<int, 5> x0{}, y0{};
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        x0[static_cast<std::size_t>(k)] = PS(i, 0x9328);
        y0[static_cast<std::size_t>(k)] = PS(i, 0x932A);
    }
    FillRectOn(0x10, 0, 0x140, 0x10, 0, e_.ShownAt());
    FillRectOn(0x10, 0, 0x140, 0xE8, 0, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    SceneWithPanelParty();
    Sfx(3);
    PlayVisOverlay("48B.VIS", true);
    const int power = (MI(mon_turn_, 0x63) / 10) << 8;
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int dmg = power < PU(i, 0x9379) ? 0 : static_cast<std::int16_t>(power - PU(i, 0x9379));
        if (PU(i, 0x936B) < dmg) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber((FrameSize(i, 0) >> 1) + x0[static_cast<std::size_t>(k)], y0[static_cast<std::size_t>(k)] + FrameSize(i, 1) - 0x2D,
                   0x50, dmg);
    }
}

// 0x000392B3 (49 플레즈마): 위에서 내리꽂힌다. 피해 (+0x63 / 10) x 128 (방어력 무시)
void Battle::MSpellPlasma() {
    const int t = target_;
    const int ty = PS(t, 0x932A);
    const int x = PS(t, 0x9328) - 0x0B + (FrameSize(t, 0) >> 1);
    const int y = ty - 0xB4 + FrameSize(t, 1);
    SceneWithPanelParty();
    SetEffFrame(0x31, 0);
    Sfx(0x1C);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 0x31);
        RedrawBelow(ty);
        Present();
    }
    int dmg = static_cast<std::int16_t>((MI(mon_turn_, 0x63) / 10) << 7);
    if (PU(t, 0x936B) < dmg) {
        dmg = PU(t, 0x936B);
        SetP16(t, 0x936B, 0);
    } else {
        SetP16(t, 0x936B, PU(t, 0x936B) - dmg);
    }
    SceneWithPanelParty();
    int nx = 0, ny = 0;
    PcNumberAt(t, nx, ny);
    ShowNumber(nx, ny, 0x50, dmg);
}

// 0x00039568 (50 메가플레즈마): 화면이 붉어지고 동료 모두에게
void Battle::MSpellPlasmaAll() {
    Tint(0);
    ResetDac();
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) + (FrameSize(i, 0) >> 1) - 0x0B;
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + FrameSize(i, 1) - 0xB4;
    }
    SceneWithPanel();
    SetEffFrame(0x31, 0);
    Sfx(0x1C);
    RunTicks(0x31, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x31);
        }
    });
    SceneWithPanelParty();
    const int power = (MI(mon_turn_, 0x63) / 10) << 7;
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int nx = 0, ny = 0;
        PcNumberAt(i, nx, ny);
        int dmg = power;
        if (PU(i, 0x936B) < power) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - power);
        }
        ShowNumber(nx, ny, 0x50, static_cast<std::int16_t>(dmg));
    }
}

// 0x000398BE (51 아그니의 기적): 다른 몬스터들의 공격력 합을 대상 몬스터에 더한다 (5000 까지)
void Battle::MSpellAgniMiracle() {
    const int m = target_;
    Tint(2);
    ResetDac();
    SceneWithPanelParty();
    const int x = S16(M(m) + 0x24) + S16(M(m) + 0x89) + 0x1E;
    const int y = S16(M(m) + 0x26) + S16(M(m) + 0x8B) + 10;
    SetEffFrame(0x0D, 0);
    Sfx(0x10);
    RunTicks(0x0D, [&] { ShowEffect(x, y, 0x0D); });
    int sum = 0;
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int o = mon_alive_[static_cast<std::size_t>(k)];
        if (o != m) {
            sum = static_cast<std::int16_t>(sum + static_cast<std::int16_t>(MI(o, 0x6B)));
        }
    }
    SetMI(m, 0x6B, sum + MI(m, 0x6B) < 5000 ? MI(m, 0x6B) + sum : 5000);
}

// 0x00039ABC (53 언큐어리): 동료의 마법력을 반으로
void Battle::MSpellUncurie() {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(0x30, 0);
    const int x = PS(t, 0x9328) - 0x23;
    const int y = PS(t, 0x932A) - 0x0F;
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    const std::uint8_t* spr = PcSprite(t) + 4;
    e_.SelectShade(2);
    Sfx(1);
    for (bool done = false; !done;) {
        if (7 < EffFrame(0x30)) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
        }
        done = PlayEffectFlip(x, y, 0x30);
        Present();
    }
    e_.SelectShade(7);
    const int half = PS(t, 0x9381) >> 1;
    SetP16(t, 0x9381, PU(t, 0x9381) < half ? 0 : PU(t, 0x9381) - half);
}

// 0x00039CE9 (54 스피덥) / 0x00039EDC (55 메가스피덥): 속도 + (+0x63 / 10) x 16 (처음 값보다 높지 않을 때, 400 까지)
void Battle::MSpellSpeedUp(bool all) {
    SceneShaded(3);
    const int n = all ? mon_alive_n_ : 1;
    std::array<int, 5> mons{}, ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = all ? mon_alive_[static_cast<std::size_t>(k)] : target_;
        mons[static_cast<std::size_t>(k)] = m;
        ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + S16(M(m) + 0x89);
        ey[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    }
    if (all) {
        e_.SelectShade(3);
    }
    SetEffFrame(0x1E, 0);
    Sfx(0x15);
    RunTicks(0x1E, [&] {
        if (all && EffFrame(0x1E) == 9) {
            for (int k = 0; k < n; ++k) {
                const int m = mons[static_cast<std::size_t>(k)];
                video::DrawPlanarSpriteRemapped(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26),
                                                mon_[static_cast<std::size_t>(m)].sprite + 4, e_.shade, D());
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1E);
        }
    });
    if (all) {
        e_.SelectShade(7);
        SceneWithPanelParty();
    }
    const int add = (MI(mon_turn_, 0x63) / 10) * 0x10;
    for (int k = 0; k < n; ++k) {
        const int m = mons[static_cast<std::size_t>(k)];
        if (MI(m, 0x77) <= MI(m, 0x18)) {
            const int a = all ? add : static_cast<std::int16_t>(add);
            SetMI(m, 0x77, a + MI(m, 0x77) < (all ? 0x191 : 400) ? MI(m, 0x77) + a : 400);
        }
    }
}

// 0x0003A234 (56 메티스): 살아 있는 몬스터의 마법력을 세 배로 (상태 1·3 인 몬스터에 효과, 5000 까지)
void Battle::MSpellMetis() {
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + 0x0D + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1);
        ey[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) - 10 + mon_[static_cast<std::size_t>(m)].sprite[2];
    }
    SceneDeath(static_cast<int>(mon_.size()));
    SetEffFrame(0x21, 0);
    Sfx(0x13);
    RunTicks(0x21, [&] {
        for (int k = 0; k < n; ++k) {
            const int m = mon_alive_[static_cast<std::size_t>(k)];
            video::DrawPlanarSprite(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26), mon_[static_cast<std::size_t>(m)].sprite + 4,
                                    D());
            if (MI(m, 0x10) == 1 || MI(m, 0x10) == 3) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x21);
            }
        }
    });
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int add = MI(m, 0x73) * 2;
        SetMI(m, 0x73, MI(m, 0x73) + add < 5000 ? MI(m, 0x73) + add : 5000);
    }
}

// 0x0003A51E (57 스로우): 동료의 민첩성을 (+0x63 / 10) x 16 만큼 (50 아래로는 내려가지 않는다)
void Battle::MSpellSlow() {
    const int t = target_;
    SceneShaded(3);
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SetEffFrame(0x1D, 0);
    Sfx(0x14);
    RunTicks(0x1D, [&] { ShowEffect(x, y, 0x1D); });
    const int power = MI(mon_turn_, 0x63);
    if (PI(t, 0x28) <= PU(t, 0x937D) && ResistLevel(t) < Rand(10)) {
        const int sub = static_cast<std::int16_t>(power / 10 << 4);
        if (PU(t, 0x937D) - sub < 0x33) {
            SetP16(t, 0x937D, 0x32);
        } else {
            SetP16(t, 0x937D, PU(t, 0x937D) - sub);
        }
    }
}

// 0x0003A70D (58 메가스로우): 살아 있는 동료 모두의 민첩성을 줄인다
void Battle::MSpellSlowAll() {
    SceneShaded(3);
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        PcNumberAt(i, ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x1D, 0);
    Sfx(0x14);
    RunTicks(0x1D, [&] {
        for (int k = 0; k < n; ++k) {
            if (P(draw_order_[static_cast<std::size_t>(k)])[0x93E3] != 5) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1D);
            }
        }
    });
    SceneWithPanelParty();
    const int sub = (MI(mon_turn_, 0x63) / 10) << 4;
    for (int i = 0; i < n; ++i) {
        if (P(i)[0x93E3] != 5 && PI(i, 0x28) <= PU(i, 0x937D) && ResistLevel(i) < Rand(10)) {
            const int s = static_cast<std::int16_t>(sub);
            if (PU(i, 0x937D) - s < 0x33) {
                SetP16(i, 0x937D, 0x32);
            } else {
                SetP16(i, 0x937D, PU(i, 0x937D) - s);
            }
        }
    }
}

// 0x0003A9D6 (59 프로텍트) / 0x0003AC36 (60 메가프로텍트): 방어력 + (+0x63 / 10) x 32 (5000 까지, 2틱마다 한 프레임)
void Battle::MSpellProtect(bool all) {
    // 모두에게 거는 경우 원본은 지난 대상 번호를 그대로 쓴다. 몬스터 번호가 아니면 시전자로 바꾼다.
    const int m0 = target_ >= 0 && target_ < static_cast<int>(mon_.size()) ? target_ : mon_turn_;
    const int my = S16(M(m0) + 0x26);
    std::array<int, 5> ex{}, ey{};
    const int n = all ? mon_alive_n_ : 1;
    for (int k = 0; k < n; ++k) {
        const int m = all ? mon_alive_[static_cast<std::size_t>(k)] : m0;
        ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1) + 0x18;
        ey[static_cast<std::size_t>(k)] = (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1) + S16(M(m) + 0x26) - 0x17;
    }
    SceneDeath(static_cast<int>(mon_.size()));
    SetEffFrame(0x2F, 0);
    tick_ = 0;
    Sfx(0x13);
    do {
        do {
            for (int k = 0; k < mon_alive_n_; ++k) {
                const int o = mon_alive_[static_cast<std::size_t>(k)];
                video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                        D());
                if (all) {
                    ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x2F);
                } else if (S16(M(o) + 0x26) == my) {
                    ShowEffect(ex[0], ey[0], 0x2F);
                }
            }
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(0x2F, EffFrame(0x2F) + 1);
    } while (EffFrame(0x2F) < EffCount(0x2F));
    if (all) {
        SceneWithPanelParty();
    }
    const int add = (MI(mon_turn_, 0x63) / 10) * 0x20;
    for (int k = 0; k < n; ++k) {
        const int m = all ? mon_alive_[static_cast<std::size_t>(k)] : m0;
        const int a = all ? add : static_cast<std::int16_t>(add);
        SetMI(m, 0x6F, a + MI(m, 0x6F) < 5000 ? MI(m, 0x6F) + a : 5000);
    }
}

void Battle::PutPixel(int x, int y, std::uint8_t color) {
    e_.Vga().At(D() + static_cast<std::uint32_t>(y * 88 + (x >> 2)), x & 3) = color;
}

// 0x00062AAB: 왼쪽은 0, 오른쪽은 0x153 에서 자른다
void Battle::HLine(int x0, int y, int x1, std::uint8_t color) {
    int len = (x1 - x0) + 1;
    if (x0 < 0) {
        len += x0;
        x0 = 0;
    }
    if (0x154 < x1) {
        len = 0x154 - x0;
    }
    for (int x = x0; x < x0 + len; ++x) {
        PutPixel(x, y, color);
    }
}

// 0x00062B34: 가로 반지름 r, 세로 반지름 r/3 인 채운 타원 (중점 알고리즘, 원본의 자르기 조건 그대로)
void Battle::Ellipse(int cx, int cy, int r, std::uint8_t color) {
    int y = r / 3;
    const int b = r / 3;
    const int a2 = r * r;
    const int b2 = b * b;
    int d = (b2 - a2 * b) + a2 / 4;
    int dx = 0;
    int dy = a2 * 2 * b;
    int x = 0;
    const auto points = [&] {
        if (cx + x < 0x154 && cy - y < 0xDC) {
            PutPixel(cx + x, cy - y, color);
            if (cy + y < 0xDC) PutPixel(cx + x, cy + y, color);
        }
        if (0 < cx - x && cy - y < 0xDC) {
            PutPixel(cx - x, cy - y, color);
            if (cy + y < 0xDC) PutPixel(cx - x, cy + y, color);
        }
    };
    while (dx < dy) {
        if (cx + x < 0x154 && cy - y < 0xDC) {
            PutPixel(cx + x, cy - y, color);
            if (cy + y < 0xDC) PutPixel(cx + x, cy + y, color);
        }
        if (0 < cx - x && cy - y < 0xDC) {
            if (cy + y < 0xDC) PutPixel(cx - x, cy + y, color);
            PutPixel(cx - x, cy - y, color);
        }
        if (0 < d) {
            if (cy + y < 0xDD) HLine(cx - x, cy + y - 1, cx + x, color);
            if (cy - y < 0xDC) HLine(cx - x, (cy - y) + 1, cx + x, color);
            --y;
            dy -= a2 * 2;
            d -= dy;
        }
        ++x;
        dx += b2 * 2;
        d += b2 + dx;
    }
    d += ((a2 - b2) * 3 / 2 - (dx + dy)) / 2;
    for (; -1 < y; --y) {
        points();
        if (y == 0 && cy < 0xDC) {
            HLine(cx - x, cy, cx + x, color);
            HLine(cx - x, cy, cx + x, color);
        }
        if (d < 0) {
            if (cy - y < 0xDC) HLine(cx - x, (cy - y) + 1, cx + x, color);
            if (cy + y < 0xDD) HLine(cx - x, cy + y - 1, cx + x, color);
            ++x;
            dx += b2 * 2;
            d += dx;
        }
        if (0 < y) {
            if (cy - y < 0xDC) HLine(cx - x, (cy - y) + 1, cx + x, color);
            if (cy + y < 0xDD) HLine(cx - x, cy + y - 1, cx + x, color);
        }
        dy -= a2 * 2;
        d += a2 - dy;
    }
}

void Battle::SaveClip() {
    saved_clip_ = clip_;
    clip_ = {0, 0, 0x140, 200};
}

void Battle::RestoreClip() { clip_ = saved_clip_; }

// 0x0003AEEB (61 놈): 동료마다 발밑에 검은 구멍이 열린다. 견디지 못하면 빠져 쓰러진다 (되살리기 장신구·마법이 있으면 되살아난다).
void Battle::MSpellGnome() {
    const std::array<std::uint8_t, 5> victims = pc_alive_;
    const int n = pc_alive_n_;
    SceneWithPanel();
    SaveClip();
    // 원본은 대상의 발밑(cy)으로 줄인 자르기 사각형으로 동료 전원을 그려, 대상보다 아래에 선 동료가 잘리거나
    // 사라졌다(화면 오른쪽 16픽셀도 잘린다). 포트는 빠지는 대상만 발밑에서 자르고 나머지는 평소 사각형으로 그린다.
    const std::array<int, 4> normal = saved_clip_;
    const auto draw_party = [&](int v, int cy, int dy) {  // dy < 0 이면 대상도 서 있는 그대로
        const auto working = clip_;
        for (std::size_t q = 0; q < pc_.size(); ++q) {
            const int i = draw_order_[q];
            clip_ = normal;
            if (i == v) {
                clip_[3] = cy;
                if (dy >= 0) {
                    DrawClipped(PS(i, 0x9328), PS(i, 0x932A) + dy, PcSprite(i));
                    continue;
                }
            }
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
        }
        clip_ = working;
    };
    for (int k = 0; k < n; ++k) {
        const int v = victims[static_cast<std::size_t>(k)];
        const int half = FrameSize(v, 0) >> 1;
        const int cx = PS(v, 0x9328) + half + PcShift(v, 0);
        const int rmax = half + 0x14;
        const int h = FrameSize(v, 1);
        const int cy = (h + PS(v, 0x932A) - 5) + PcShift(v, 1);
        clip_[3] = cy;
        for (int r = 10; r < rmax; ++r) {
            Ellipse(cx, cy, r, 0);
            draw_party(v, cy, -1);
            Present();
        }
        e_.Delay(1);
        if (ResistLevel(v) < Rand(10)) {
            for (int dy = 0; dy < h; dy += 2) {
                Ellipse(cx, cy, rmax, 0);
                draw_party(v, cy, dy);
                Present();
            }
            const auto die = [&] {
                SetP16(v, 0x936B, 0);
                P(v)[0x93E3] = 5;
                SetPI(v, 0x0C, 10);
                SetPI(v, 8, 10);
                const int id = PI(v, 4);
                static constexpr std::int16_t kShift[11][2] = {
                    {-25, 33}, {15, 26}, {-1, 14}, {13, 28}, {12, 27}, {13, 6}, {16, 23}, {11, 25}, {2, 24}, {7, 8}, {4, 25},
                };
                if (id >= 0 && id < 11) {
                    SetP16(v, 0x9328, PS(v, 0x9328) + kShift[id][0]);
                    SetP16(v, 0x932A, PS(v, 0x932A) + kShift[id][1]);
                }
                AliveParty();
            };
            const auto revive = [&] {
                SetP16(v, 0x936B, PU(v, 0x936D));
                P(v)[0x93E3] = 1;
                SetPI(v, 8, 0);
                SetPI(v, 0x0C, 0);
            };
            if (PI(v, 0x18) == 0) {
                if ((P(v)[0x93E8] == 0x94 || P(v)[0x93E9] == 0x94) && Rand(10) < PU(v, 0x9389)) {
                    revive();
                } else {
                    die();
                }
            } else {
                revive();
                SetPI(v, 0x18, 0);
            }
        }
        for (int r = rmax; 10 < r; --r) {
            Ellipse(cx, cy, r, 0);
            draw_party(v, cy, -1);
            Present();
        }
    }
    RestoreClip();
}

// 0x0003B5AB (62 넵튠의 분노): 살아 있는 몬스터의 공격력을 두 배로 (상태 1·3 에 효과, 5000 까지)
void Battle::MSpellNeptune() {
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + 0x0D + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1);
        ey[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + (mon_[static_cast<std::size_t>(m)].sprite[2] - 10);
        Sfx(0x13);
    }
    SceneDeath(static_cast<int>(mon_.size()));
    SetEffFrame(0x20, 0);
    RunTicks(0x20, [&] {
        for (int k = 0; k < n; ++k) {
            const int m = mon_alive_[static_cast<std::size_t>(k)];
            video::DrawPlanarSprite(e_.Vga(), S16(M(m) + 0x24), S16(M(m) + 0x26), mon_[static_cast<std::size_t>(m)].sprite + 4,
                                    D());
            if (MI(m, 0x10) == 1 || MI(m, 0x10) == 3) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x20);
            }
        }
    });
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int add = MI(m, 0x6B);
        SetMI(m, 0x6B, MI(m, 0x6B) + add < 5000 ? MI(m, 0x6B) + add : 5000);
    }
}

// 0x0003B83F (63 이롤토스): 몬스터 모두 빨라지고 (+0x63/10 x 16), 동료 모두 느려진다 (50 아래로는 안 된다)
void Battle::MSpellAiroltoss() {
    Tint(6);
    ResetDac();
    SceneShaded(3);
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + S16(M(m) + 0x89);
        ey[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    }
    SetEffFrame(0x1E, 0);
    Sfx(0x15);
    RunTicks(0x1E, [&] {
        for (int k = 0; k < mon_alive_n_; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1E);
        }
    });
    for (int k = 0; k < pc_alive_n_; ++k) {
        PcNumberAt(pc_alive_[static_cast<std::size_t>(k)], ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x1D, 0);
    Sfx(0x14);
    RunTicks(0x1D, [&] {
        for (int k = 0; k < pc_alive_n_; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1D);
        }
    });
    FillRect(0x10, 0x10, 0x140, 200, 0x50);
    Present();
    SceneWithPanelParty();
    const int step = static_cast<std::int16_t>((MI(mon_turn_, 0x63) / 10) << 4);
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        if (PI(i, 0x28) <= PU(i, 0x937D)) {
            SetP16(i, 0x937D, PU(i, 0x937D) - step < 0x33 ? 0x32 : PU(i, 0x937D) - step);
        }
    }
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x77) <= MI(m, 0x18)) {
            SetMI(m, 0x77, step + MI(m, 0x77) < 0x191 ? MI(m, 0x77) + step : 400);
        }
    }
}

// 0x0003BD34 (64 샤크라): 몬스터 회피 -1 (10 미만일 때, 0 이면 원본처럼 255 가 된다), 동료 일격값 -1
void Battle::MSpellShakra() {
    Tint(6);
    ResetDac();
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + 0x0D + (mon_[static_cast<std::size_t>(m)].sprite[0] >> 1);
        ey[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + (mon_[static_cast<std::size_t>(m)].sprite[2] - 10);
        Sfx(0x13);
    }
    SceneWithPanelParty();
    SetEffFrame(0x2B, 0);
    RunTicks(0x2B, [&] {
        for (int k = 0; k < mon_alive_n_; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x2B);
        }
    });
    SceneWithPanelParty();
    std::array<int, 5> who{};
    for (int k = 0; k < pc_alive_n_; ++k) {
        // 원본은 살아 있는 동료 번호로 그리는 순서표를 읽는다
        const int i = draw_order_[pc_alive_[static_cast<std::size_t>(k)] % 5];
        who[static_cast<std::size_t>(k)] = i;
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) + (FrameSize(i, 0) >> 1);
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + (FrameSize(i, 1) >> 1);
        Sfx(0x16);
    }
    SetEffFrame(0x1A, 0);
    RunTicks(0x1A, [&] {
        for (int k = 0; k < pc_alive_n_; ++k) {
            const int st = P(who[static_cast<std::size_t>(k)])[0x93E3];
            if (st == 1 || st == 3) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1A);
            }
        }
    });
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (M(m)[0x7C] < 10) {
            --M(m)[0x7C];
        }
    }
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        if (PU(i, 0x9389) != 0) {
            SetP16(i, 0x9389, PU(i, 0x9389) - 1);
        }
    }
}

// 0x0003C115 (65 코넬): 65.VIS. 몬스터 앞에 막 (0x00072000) 1000 이 생긴다
void Battle::MSpellCornel() {
    Tint(6);
    ResetDac();
    SceneShaded(3);
    Sfx(10);
    PlayVisOverlay("65.VIS", true);
    boss_ = 1000;
}

int Battle::LevelChance(int i) { return std::clamp(5 - (P(i)[0x938D] - M(mon_turn_)[0x7B]), 0, 10); }

// 0x0003C180 (66 카엘): 66C.VIS. 걸린 동료는 방어·마법·공격력이 1/4
void Battle::MSpellKael() {
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    Sfx(10);
    PlayVisOverlay("66C.VIS", true);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const int chance = LevelChance(i);
        if (Rand(10) < chance) {
            SetP16(i, 0x9379, PU(i, 0x9379) >> 2);
            SetP16(i, 0x9381, PU(i, 0x9381) >> 2);
            SetP16(i, 0x9375, PU(i, 0x9375) >> 2);
        }
    }
}

// 0x0003C2D9 (67 타나토스): 화면이 붉어지고 67.VIS. 걸린 동료는 체력을 모두 잃는다
void Battle::MSpellThanatos() {
    Tint(0);
    ResetDac();
    SceneDeath(static_cast<int>(mon_.size()));
    Sfx(0x12);
    PlayVisOverlay("67.VIS", true);
    std::array<int, 5> x0{}, y0{};
    for (int k = 0; k < pc_alive_n_; ++k) {
        // 원본은 살아 있는 동료 번호로 그리는 순서표를 읽는다
        const int i = draw_order_[pc_alive_[static_cast<std::size_t>(k)] % 5];
        x0[static_cast<std::size_t>(k)] = PS(i, 0x9328);
        y0[static_cast<std::size_t>(k)] = PS(i, 0x932A);
    }
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int lost = 0;
        const int chance = LevelChance(i);
        if (Rand(10) < chance) {
            lost = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        }
        ShowNumber((FrameSize(i, 0) >> 1) + x0[static_cast<std::size_t>(k)], y0[static_cast<std::size_t>(k)] + FrameSize(i, 1) - 0x2D,
                   0x50, static_cast<std::int16_t>(lost));
    }
}

// 0x0003C4F2 (68 화염폭풍): SSTAR5.VIS, 동료 모두에게 마법력 x 6 / 동료 수 (속성 장비는 1/5, 방어 무시)
void Battle::MSpellFirestorm() {
    SceneShaded(2);
    Sfx(0x1B);
    PlayVisOverlay("SSTAR5.VIS", true);
    const int each = MI(mon_turn_, 0x73) * 6 / std::max(1, pc_alive_n_);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        int dmg = ElementGuard(i) ? each / 5 : each;
        if (PU(i, 0x936B) < dmg) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003C6C9 (69 바디체크): 몬스터가 왼쪽에서 동료를 향해 몸통으로 들이받는다. 체력 반.
void Battle::MSpellBodyCheck() {
    const int t = target_;
    const int m = mon_turn_;
    const int cy = PS(t, 0x932A) + PcShift(t, 1) + (FrameSize(t, 1) >> 1);
    const std::uint8_t* spr = mon_[static_cast<std::size_t>(m)].sprite;
    const int h = spr[2];
    int x = 0xAF - spr[0];
    const auto scene = [&](bool moving) {
        for (int k = 0; k < mon_alive_n_; ++k) {
            const int o = mon_alive_[static_cast<std::size_t>(k)];
            if (o == m) {
                if (moving) {
                    DrawClipped(x, cy - (h >> 1), spr);
                } else {
                    video::DrawPlanarSprite(e_.Vga(), x, S16(M(o) + 0x26), spr + 4, D());
                }
            } else {
                video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), mon_[static_cast<std::size_t>(o)].sprite + 4,
                                        D());
            }
        }
        Present();
    };
    SceneDeath(static_cast<int>(mon_.size()));
    scene(false);
    Sfx(0x1A);
    e_.Delay(1);
    const int saved = PI(t, 0x0C);
    SetPI(t, 0x0C, 4);
    SetPI(t, 0x24F6, 1);
    SceneDeath(static_cast<int>(mon_.size()));
    do {
        scene(true);
        x += 0x14;
    } while (x < 0x141);
    Sfx(1);
    SceneWithPanelParty();
    const int px = PS(t, 0x9328);
    const int py = PS(t, 0x932A);
    SetEffFrame(0, 0);
    for (bool done = false; !done;) {
        done = PlayEffectFlip(px, py, 0);
        Present();
    }
    SceneWithPanel();
    SetPI(t, 0x24F6, 0);
    busy_[static_cast<std::size_t>(t)] = 1;
    while (busy_[static_cast<std::size_t>(t)] != 0) {
        DrawParty();
        Present();
        AdvanceAniOf(t);
    }
    SetPI(t, 0x0C, saved);
    int dmg = PU(t, 0x936B) / 2;
    SceneWithPanelParty();
    if (dmg < 2) {
        dmg = PU(t, 0x936B);
        SetP16(t, 0x936B, 0);
    } else {
        SetP16(t, 0x936B, PU(t, 0x936B) - dmg);
    }
    ShowNumber(px, py, 0x50, dmg);
}

// 0x0003CB1B (70 도발): 걸리면 공격·방어·마법력 반, 민첩성 반 (50 까지)
void Battle::MSpellProvoke() {
    const int t = target_;
    SceneWithPanelParty();
    const std::uint8_t* spr = PcSprite(t) + 4;
    SetEffFrame(0x3B, 0);
    Sfx(0x28);
    for (bool done = false; !done;) {
        done = PlayEffect(PS(t, 0x9328) - 0x32, PS(t, 0x932A), 0x3B);
        Present();
    }
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    SceneWithPanel();
    e_.SelectShade(2);
    for (int k = 0; k <= 0x0B; ++k) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (i == t && k % 4 != 0) {
                video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    }
    e_.SelectShade(7);
    if (ResistLevel(t) < Rand(10)) {
        SetP16(t, 0x9375, PS(t, 0x9375) >> 1);
        SetP16(t, 0x9379, PS(t, 0x9379) >> 1);
        SetP16(t, 0x9381, PS(t, 0x9381) >> 1);
        const int sp = PS(t, 0x937D);
        if (PI(t, 0x28) <= PU(t, 0x937D)) {
            SetP16(t, 0x937D, sp / 2 < 0x33 ? 0x32 : sp >> 1);
        }
    }
}

// 0x0003CF5F (71 난도100): 칼바람이 동료들을 밀어낸다. 마법력 x 4 / 동료 수 (속성 장비 1/5, 방어 무시)
void Battle::MSpellNando() {
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{}, saved{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) - 100;
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + (FrameSize(i, 1) >> 1) - 10;
        saved[static_cast<std::size_t>(i)] = PI(i, 0x0C);
    }
    Sfx(0x18);
    SceneWithPanel();
    SetEffFrame(0x38, 0);
    int shift = 0;
    RunTicks(0x38, [&] {
        if (5 < EffFrame(0x38)) {
            shift += 2;
        }
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            const int st = P(i)[0x93E3];
            if (st == 5 || st == 2) {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            } else {
                if (EffFrame(0x38) == 4) {
                    SetPI(i, 0x0C, 4);
                }
                DrawPc(PS(i, 0x9328) + shift, PS(i, 0x932A), i);
                ShowEffectFlip(ex[static_cast<std::size_t>(k)] + shift, ey[static_cast<std::size_t>(k)], 0x38);
            }
        }
    });
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        SetPI(i, 0x0C, saved[static_cast<std::size_t>(i)]);
    }
    const int each = (MI(mon_turn_, 0x73) << 2) / std::max(1, pc_alive_n_);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        int dmg = static_cast<std::int16_t>(ElementGuard(i) ? each / 5 : each);
        if (PU(i, 0x936B) < dmg) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003D469 (72 어스퀘이크): 화면이 흔들린다. 마법력 x 4 / 동료 수 (속성 장비 1/5, 방어 무시)
void Battle::MSpellEarthquake() {
    ClearOffscreen();
    Sfx(0x1B);
    SceneShaded(4);
    QuakeShake();
    const int each = (MI(mon_turn_, 0x73) << 2) / std::max(1, pc_alive_n_);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        const int dmg = ElementGuard(i) ? each / 5 : each;
        if (PU(i, 0x936B) < each) {
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber(x, y, 0x50, static_cast<std::int16_t>(dmg));
    }
}

// 0x0003D724 (73 물안개): 공격력 반. 원본은 여기서만 난수가 저항값보다 작을 때 걸린다.
void Battle::MSpellMist() {
    const int t = target_;
    SceneShaded(4);
    SetEffFrame(0x32, 0);
    Sfx(0x0F);
    for (bool done = false; !done;) {
        done = PlayEffect(PS(t, 0x9328), PS(t, 0x932A), 0x32);
        Present();
    }
    const std::uint8_t* spr = PcSprite(t) + 4;
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    SceneWithPanel();
    e_.SelectShade(4);
    for (int k = 0; k <= 0x0B; ++k) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (i == t && k % 4 != 0) {
                video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    }
    e_.SelectShade(7);
    const int resist = ResistLevel(t);
    if (Rand(10) < resist) {
        const int half = PU(t, 0x9375) >> 1;
        SetP16(t, 0x9375, half < 2 ? 0 : PU(t, 0x9375) - half);
    }
}

// 0x0003DA63 (74 할퀴기): 동료 모두를 할퀸다. 마법력 x 4 / 동료 수 (방어 무시)
void Battle::MSpellClaw() {
    SceneWithPanelParty();
    const int n = pc_alive_n_;
    std::array<int, 5> sx{}, sy{}, px{}, py{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        px[s] = PS(i, 0x9328);
        py[s] = PS(i, 0x932A);
        sx[s] = px[s] + PcShift(i, 0);
        sy[s] = py[s] + PcShift(i, 1);
        spr[s] = PcSprite(i) + 4;
    }
    SetEffFrame(0x33, 0);
    e_.SelectShade(2);
    Sfx(0x16);
    RunTicks(0x33, [&] {
        for (int k = 0; k < n; ++k) {
            const std::size_t s = static_cast<std::size_t>(k);
            if (EffFrame(0x33) == 2) {
                video::DrawPlanarSpriteRemapped(e_.Vga(), sx[s], sy[s], spr[s], e_.shade, D());
            }
            ShowEffectFlip(px[s], py[s], 0x33);
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    const int each = (MI(mon_turn_, 0x73) << 2) / std::max(1, n);
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        int dmg = each;
        if (PU(i, 0x936B) < each) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - each);
        }
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003DE97 (75 거미줄): 민첩성 반 (50 까지). 이것도 난수가 저항값보다 작을 때 걸린다.
void Battle::MSpellWeb() {
    const int t = target_;
    SceneShaded(4);
    const int ex = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 10;
    const int ey = PS(t, 0x932A) + (FrameSize(t, 1) >> 1) - 0x14;
    const std::uint8_t* spr = PcSprite(t) + 4;
    SetEffFrame(0x34, 0);
    Sfx(0x11);
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 0x34);
        Present();
    }
    int sx = 0, sy = 0;
    PcAt(t, sx, sy);
    SceneWithPanel();
    e_.SelectShade(4);
    for (int k = 0; k <= 0x0B; ++k) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (i == t && k % 4 != 0) {
                video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, spr, e_.shade, D());
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    }
    e_.SelectShade(7);
    const int resist = ResistLevel(t);
    if (Rand(10) < resist && PI(t, 0x28) <= PU(t, 0x937D)) {
        const int half = PU(t, 0x937D) >> 1;
        SetP16(t, 0x937D, half < 0x32 ? 0x32 : PU(t, 0x937D) - half);
    }
}

// 0x0003E24C (76 사화열풍): 76.VIS, 동료 모두에게 마법력 x 5 / 동료 수 (속성 장비 1/5, 방어 무시)
void Battle::MSpellHotWind() {
    SceneShaded(2);
    Sfx(0x1B);
    PlayVisOverlay("76.VIS", true);
    const int each = MI(mon_turn_, 0x73) * 5 / std::max(1, pc_alive_n_);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        int dmg = ElementGuard(i) ? each / 5 : each;
        if (PU(i, 0x936B) < each) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003E423 (77 난타난무): 연타로 밀어낸다. 공격력 x 4 - 방어력 (방어력이 더 크면 아무 일 없다)
void Battle::MSpellBarrage() {
    const int t = target_;
    const int x0 = PS(t, 0x9328);
    const int y0 = PS(t, 0x932A);
    const int saved = static_cast<std::int16_t>(PI(t, 0x0C));
    SetPI(t, 0x24F6, 1);
    SceneWithPanel();
    SetEffFrame(0x39, 0);
    int shift = 0;
    Sfx(0x18);
    RunTicks(0x39, [&] {
        if (5 < EffFrame(0x39)) {
            shift += 2;
        }
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            if (i == t) {
                if (EffFrame(0x39) == 4 && P(i)[0x93E3] != 2) {
                    SetPI(i, 0x0C, 4);
                }
                DrawPc(PS(i, 0x9328) + shift, PS(i, 0x932A), i);
                ShowEffectFlip(x0 + shift, y0, 0x39);
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
    });
    SetPI(t, 0x0C, saved);
    const int power = MI(mon_turn_, 0x6B) * 4;
    if (PU(t, 0x9379) <= power) {
        const int over = power - PU(t, 0x9379);
        int shown = t;  // 원본은 맞지 않았을 때 앞의 값 (그리는 순서의 동료 번호) 을 보인다
        const int resist = ResistLevel(t);
        if (Rand(10) < resist) {
            if (PU(t, 0x936B) < over) {
                shown = PU(t, 0x936B);
                SetP16(t, 0x936B, 0);
            } else {
                SetP16(t, 0x936B, PU(t, 0x936B) - over);
                shown = over;
            }
        }
        SceneWithPanelParty();
        int x = 0, y = 0;
        PcNumberAt(t, x, y);
        ShowNumber(x, y, 0x50, static_cast<std::int16_t>(shown));
    }
}

// 0x0003E80B (78 레이저빔): MAC-W04.VIS, 동료 모두에게 마법력 x 4 / 동료 수 (속성 장비 1/5)
void Battle::MSpellLaser() {
    SceneWithPanelParty();
    Sfx(0x1C);
    PlayVisOverlay("MAC-W04.VIS");
    const int each = (MI(mon_turn_, 0x73) << 2) / std::max(1, pc_alive_n_);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int dmg = ElementGuard(i) ? each / 5 : each;
        if (dmg < PU(i, 0x936B)) {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        } else {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        }
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003E9E2 (79 부하부르기): 쓰러진 몬스터를 모두 되살려 왼쪽에서 들어오게 한다. 없으면 빗나감.
void Battle::MSpellSummonAllies() {
    const int m = mon_turn_;
    const int x = S16(M(m) + 0x24) + 5 + S16(M(m) + 0x89);
    const int y = S16(M(m) + 0x26) - 0x19 + S16(M(m) + 0x8B);
    SetEffFrame(7, 0);
    SceneWithPanelParty();
    Sfx(0x10);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 7);
        Present();
    }
    if (mon_alive_n_ == static_cast<int>(mon_.size())) {
        ShowNumber(x, y, 0x50, 0);
        return;
    }
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        const int o = static_cast<int>(n);
        if (MI(o, 0x10) != 0) {
            continue;
        }
        Sfx(0x10);
        SceneDeath(static_cast<int>(mon_.size()));
        SetMI(o, 0x10, 1);
        SetMI(o, 0x14, 1);
        SetMI(o, 0x18, MI(o, 0x77));
        SetMI(o, 8, 0);
        SetMI(o, 0x1C, 0);
        SetMI(o, 0x20, 0);
        SetMI(o, 0, 0);
        SetMI(o, 4, 0);
        SetMI(o, 0x4F, MI(o, 0x53));
        SetMI(o, 0x57, MI(o, 0x5B));
        AliveMonsters();
        const int step = S16(M(o) + 0x24) / 10;
        for (int k = 0; k < 10; ++k) {
            // 원본은 살아 있는 몬스터 수만큼 몬스터 번호 0, 1, … 를 그린다
            for (int q = 0; q < mon_alive_n_; ++q) {
                if (q == o) {
                    DrawClipped(k * step, S16(M(q) + 0x26), mon_[static_cast<std::size_t>(q)].sprite);
                } else {
                    video::DrawPlanarSprite(e_.Vga(), S16(M(q) + 0x24), S16(M(q) + 0x26), mon_[static_cast<std::size_t>(q)].sprite + 4,
                                            D());
                }
            }
            Present();
        }
    }
}

// 0x0003ED9A (80 폭소): 동료마다 NW-KKF3.VIS 가 겹치고 맞는 몸짓, 마법력 x 4 / 동료 수 (방어 무시)
void Battle::MSpellLaughter() {
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        SceneWithPanelParty();
        const int vx = 0x140 - (FrameSize(i, 0) + PS(i, 0x9328) - 0x10);
        const int vy = PS(i, 0x932A) - 0x74;
        if (vy + 200 < clip_[1] || vx >= clip_[2] || vy >= clip_[3] || vx + 0x140 < clip_[0]) {
            continue;
        }
        // 원본은 잘린 영역 (0x000631C0) 의 왼쪽 위로 VIS 를 옮긴다. 포트는 잘린 만큼 원점을 맞춰 한 장 전체를 찍는다.
        const int cx = std::max(vx, clip_[0]);
        const int cy = std::max(vy, clip_[1]);
        PlayVisOverlay("NW-KKF3.VIS", true, 0x160 - cx, cy);
        SceneWithPanel();
        const int saved = PI(i, 0x0C);
        SetPI(i, 0x0C, 4);
        SetI32(PAni(i) + 2, 0);
        busy_[static_cast<std::size_t>(i)] = 1;
        Sfx(0x24);
        while (busy_[static_cast<std::size_t>(i)] != 0) {
            DrawParty();
            Present();
            AdvanceAniOf(i);
        }
        SetPI(i, 0x0C, saved);
    }
    const int each = (MI(mon_turn_, 0x73) << 2) / std::max(1, pc_alive_n_);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int dmg = each;
        if (each < PU(i, 0x936B)) {
            SetP16(i, 0x936B, PU(i, 0x936B) - each);
        } else {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        }
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003F0EE (81 불사신): 시전자 +0x00 = 1 (쓰러지면 한 번 되살아난다, 0x0002E1FE)
void Battle::MSpellUndying() {
    const int m = mon_turn_;
    SceneWithPanelParty();
    const int x = S16(M(m) + 0x24) + 5 + S16(M(m) + 0x89);
    const int y = S16(M(m) + 0x8B) + S16(M(m) + 0x26) - 0x19;
    SetEffFrame(7, 0);
    Sfx(0x10);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 7);
        Present();
    }
    SetMI(m, 0, 1);
}

// 0x0003F1FC (82 복수의 칼): 대상 몬스터 +0x04 = 시전자 마법력 x 4 (반격 힘, 0x0005AF89)
void Battle::MSpellRevenge() {
    const int m = target_;
    SceneWithPanelParty();
    const int x = S16(M(m) + 0x24) + 5 + S16(M(m) + 0x89);
    const int y = S16(M(m) + 0x8B) + S16(M(m) + 0x26) - 0x19;
    SetEffFrame(7, 0);
    Sfx(0x10);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 7);
        Present();
    }
    SetMI(m, 4, MI(mon_turn_, 0x73) << 2);
}

// 0x0003F323 (83 메가포이즌): 동료 모두에게 마법력 x 4 / 동료 수, 그리고 독. 원본은 막는 장신구를 언제나
// 살아 있는 넷째 동료 (0x00080D37) 로, 상태 4 로 확인하고, 회피값이 난수보다 크면 독에 걸린다.
void Battle::MSpellMegaPoison() {
    SceneWithPanelParty();
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> sx{}, sy{}, ex{}, ey{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        PcAt(i, sx[s], sy[s]);
        ex[s] = sx[s] + (FrameSize(i, 0) >> 1);
        ey[s] = sy[s] - 0x1E + (FrameSize(i, 1) >> 1);
        spr[s] = PcSprite(i) + 4;
        Sfx(0x11);
    }
    e_.SelectShade(1);
    SetEffFrame(0x1C, 0);
    RunTicks(0x1C, [&] {
        if (9 < EffFrame(0x1C)) {
            for (int k = 0; k < n; ++k) {
                const std::size_t s = static_cast<std::size_t>(k);
                if (P(draw_order_[s])[0x93E3] == 5) {
                    video::DrawPlanarSprite(e_.Vga(), sx[s], sy[s], spr[s], D());
                } else {
                    video::DrawPlanarSpriteRemapped(e_.Vga(), sx[s], sy[s], spr[s], e_.shade, D());
                }
            }
        }
        for (int k = 0; k < n; ++k) {
            const std::size_t s = static_cast<std::size_t>(k);
            if (P(draw_order_[s])[0x93E3] != 5) {
                ShowEffect(ex[s], ey[s], 0x1C);
            }
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    const int each = (MI(mon_turn_, 0x73) << 2) / std::max(1, pc_alive_n_);
    std::array<int, 5> nx{}, ny{};
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        PcNumberAt(i, nx[static_cast<std::size_t>(k)], ny[static_cast<std::size_t>(k)]);
        int dmg = each;
        if (PU(i, 0x936B) < each) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - each);
        }
        if (dmg != 0) {
            ShowNumber(nx[static_cast<std::size_t>(k)], ny[static_cast<std::size_t>(k)], 0x50, dmg);
        }
    }
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        if (StatusImmune(pc_alive_[3], 4)) {
            ShowNumber(nx[static_cast<std::size_t>(k)], ny[static_cast<std::size_t>(k)], 0x16, 0);
            continue;
        }
        if (P(i)[0x93E3] == 1 && PU(i, 0x936B) != 0) {
            if (Rand(10) < PU(i, 0x9385) && !e_.CheatOn(Cheat::kInvincible)) {
                P(i)[0x93E3] = 3;
                SetPI(i, 8, 0);
                SetPI(i, 0x0C, 1);
                SetP16(i, 0x9375, PU(i, 0x9375) >> 1);
                SetP16(i, 0x9379, PU(i, 0x9379) >> 1);
            } else {
                ShowNumber(nx[static_cast<std::size_t>(k)], ny[static_cast<std::size_t>(k)], 0x50, 0);
            }
        }
    }
}

// 0x0003F934 (84 화염할퀴기): 동료 모두에게 마법력 x 5 / 동료 수 (속성 장비 1/5, 방어 무시)
void Battle::MSpellFireClaw() {
    SceneWithPanelParty();
    const int n = pc_alive_n_;
    std::array<int, 5> sx{}, sy{}, px{}, py{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        px[s] = PS(i, 0x9328);
        py[s] = PS(i, 0x932A);
        sx[s] = px[s] + PcShift(i, 0);
        sy[s] = py[s] + PcShift(i, 1);
        spr[s] = PcSprite(i) + 4;
    }
    SetEffFrame(0x35, 0);
    e_.SelectShade(2);
    Sfx(0x22);
    RunTicks(0x35, [&] {
        for (int k = 0; k < n; ++k) {
            const std::size_t s = static_cast<std::size_t>(k);
            if (EffFrame(0x35) == 2) {
                video::DrawPlanarSpriteRemapped(e_.Vga(), sx[s], sy[s], spr[s], e_.shade, D());
            }
            ShowEffect(px[s], py[s], 0x35);
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    const int each = MI(mon_turn_, 0x73) * 5 / std::max(1, n);
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        int dmg = ElementGuard(i) ? each / 5 : each;
        if (PU(i, 0x936B) < dmg) {
            dmg = PU(i, 0x936B);
            SetP16(i, 0x936B, 0);
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) - dmg);
        }
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x0003FD8B (85 블랙홀): 동료 쪽에 검은 구멍 두 개. 상태 이상 (1·5 가 아닌) 동료는 빠져서 체력을 잃는다.
// 원본은 저항을 대상 (0x00080D2A) 한 명의 레벨로만 본다.
void Battle::MSpellBlackHole() {
    const int saved_clip = clip_[3];
    // 놈(61)과 같은 문제: 빠지는 동료만 발밑에서 자르고 나머지는 평소 사각형으로 그린다.
    const std::array<int, 4> normal = clip_;
    Sfx(0x12);
    SceneWithPanelParty();
    const auto holes = [&](int r) {
        Ellipse(0x104, 0xBE, r, 0);
        Ellipse(0x122, 0x96, r, 0);
        WaitShown();
    };
    for (int r = 10; r < 0x6E; r += 4) {
        holes(r);
        DrawParty();
        Present();
    }
    SceneWithPanel();
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        Sfx(0x12);
        const int v = draw_order_[n];
        const int st = P(v)[0x93E3];
        if (st == 1 || st == 5) {
            continue;
        }
        const int h = FrameSize(v, 1);
        clip_[3] = PS(v, 0x932A) + h - 5;
        const int resist = ResistLevel(target_);
        if (resist <= Rand(10)) {
            for (int dy = 0; dy < h; dy += 3) {
                holes(0x6E);
                for (std::size_t q = 0; q < pc_.size(); ++q) {
                    const int i = draw_order_[q];
                    if (i == v) {
                        DrawClipped(PcShift(i, 0) + PS(i, 0x9328), PS(i, 0x932A) + PcShift(i, 1) + dy, PcSprite(i));
                    } else {
                        const int bottom = clip_[3];
                        clip_ = normal;
                        DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                        clip_[3] = bottom;
                    }
                }
                Present();
            }
            SetP16(v, 0x936B, 0);
        }
    }
    clip_ = normal;
    for (int r = 0x6E; 10 < r; r -= 4) {
        holes(r);
        DrawParty();
        Present();
    }
    AliveParty();
    clip_[3] = saved_clip;
}

// 0x00040262 (86 아넬라이커): 86.VIS 위로 동료 모양이 어둡게 깔리고 (색표 3), 살아 있는 동료의 체력이 모두 1 이 된다
void Battle::MSpellAnelaiker() {
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> px{}, py{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int i = 0; i < n; ++i) {
        px[static_cast<std::size_t>(i)] = PS(i, 0x9328);
        py[static_cast<std::size_t>(i)] = PS(i, 0x932A);
        spr[static_cast<std::size_t>(i)] = PcSprite(i) + 4;
    }
    ClearOffscreen();
    SceneWithPanel();
    e_.SelectShade(3);
    auto file = e_.Data().Read(".\\GRP\\86.VIS");
    auto vis = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
    Sfx(0x1D);
    if (vis) {
        std::vector<std::uint8_t> screen(formats::Vis::kScreenBytes, 0xFF);
        auto& vga = e_.Vga();
        for (int k = 0; k < vis->FrameCount() - 1 && vis->NextFrame(screen.data()); ++k) {
            for (int row = 0; row < 200; ++row) {
                for (int col = 0; col < 320; ++col) {
                    const std::uint8_t v = screen[static_cast<std::size_t>(row * 320 + col)];
                    if (v != 0xFF) {
                        vga.At(D() + static_cast<std::uint32_t>((16 + row) * 88 + ((16 + col) >> 2)), (16 + col) & 3) = v;
                    }
                }
            }
            for (int i = 0; i < n; ++i) {
                video::ShadePlanarSprite(vga, px[static_cast<std::size_t>(i)], py[static_cast<std::size_t>(i)],
                                         spr[static_cast<std::size_t>(i)], e_.shade, D());
            }
            Present();
            e_.Delay(1);
        }
    } else {
        SDL_Log("battle: 86.VIS missing or broken");
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        const int lost = static_cast<std::int16_t>(PU(i, 0x936B) - 1);
        SetP16(i, 0x936B, 1);
        if (lost != 0) {
            ShowNumber(x, y, 0x50, lost);
        }
    }
}

// ---------------------------------------------------------------------------
// 동료 마법 (0x00071DF4)

void Battle::PartySpell(int n) {
    switch (n) {
        case 0: PSpellFlare(); return;
        case 1: PSpellFlareAll(); return;
        case 2: PSpellBlizzard(); return;
        case 3: PSpellBlizzardAll(); return;
        case 4: PSpellAirBolt(); return;
        case 5: PSpellAirBoltAll(); return;
        case 6: PSpellPoison(); return;
        case 7: PSpellDeath(); return;
        case 8: PSpellPneuma(); return;
        case 9: PSpellBios(); return;
        case 10: PSpellBiosAll(); return;
        case 11: PSpellRevive(); return;
        case 12: PSpellCureSilence(); return;
        case 13: PSpellCureStone(); return;
        case 14: PSpellCurePoison(); return;
        case 15: PSpellAttackUp(); return;
        case 16: PSpellDefenseUp(); return;
        case 17: PSpellSpeed(); return;
        case 18: PSpellMagicUp(); return;
        case 19: PSpellTarka(); return;
        case 20: PSpellRetarka(); return;
        case 21: PSpellVaisha(); return;
        case 22: PSpellUnvaisha(); return;
        case 23: PSpellUnparzon(); return;
        case 24: PSpellParzon(); return;
        case 25: PSpellEscape(); return;
        case 26: PSpellSamagael(); return;
        case 27: PSpellSowroel(); return;
        case 28: PSpellSilence(); return;
        case 29: PSpellBarrier(); return;
        case 30: PSpellStone(); return;
        case 31: PSpellScan(); return;
        case 32: PSpellRaise(); return;
        case 33: PSpellSacrifice(); return;
        case 34: PSpellOrbHeal(); return;
        case 35: PSpellOrbHealAllSmall(); return;
        case 36: PSpellOrbHealAllBig(); return;
        case 37: PSpellOrbRevive(); return;
        case 38: PSpellElgaim(); return;
        case 39: PSpellKorunpu(); return;
        case 40: PSpellLayupOne(); return;
        case 41: PSpellLayupAll(); return;
        case 42: PSpellHarp(); return;
        case 43: PSpellResii(); return;
        case 44: PSpellCrossSlash(); return;
        case 45: PSpellSwordGuard(); return;
        case 46: PSpellSpinkRush(); return;
        case 47: PSpellDodge(); return;
        case 48: PSpellTur(); return;
        case 49: PSpellPlasma(); return;
        case 50: PSpellPlasmaAll(); return;
        case 51: PSpellAgniMiracle(); return;
        case 52: PSpellReviveAll(); return;
        case 53: PSpellUncurie(); return;
        case 54: PSpellSpeedUpOne(); return;
        case 55: PSpellSpeedUpAll(); return;
        case 56: PSpellMetis(); return;
        case 57: PSpellSlow(); return;
        case 58: PSpellSlowAll(); return;
        case 59: PSpellProtectOne(); return;
        case 60: PSpellProtectAll(); return;
        case 61: PSpellGnome(); return;
        case 62: PSpellNeptune(); return;
        case 63: PSpellAiroltoss(); return;
        case 64: PSpellShakra(); return;
        case 65: PSpellCornel(); return;
        case 66: PSpellKael(); return;
        case 67: PSpellThanatos(); return;
        case 68: PSpellFirestorm(); return;
        case 69: PSpellBodyCheck(); return;
        case 70: PSpellProvoke(); return;
        case 71: PSpellNando(); return;
        case 72: PSpellEarthquake(); return;
        case 73: PSpellMist(); return;
        case 74: PSpellClaw(); return;
        case 75: PSpellWeb(); return;
        case 76: PSpellHotWind(); return;
        case 77: PSpellBarrage(); return;
        case 78: PSpellMacW04(); return;
        case 79: PSpellNone(); return;
        case 80: PSpellLaughter(); return;
        case 81: PSpellUndying(); return;
        case 82: PSpellRevenge(); return;
        case 83: PSpellMegaPoison(); return;
        case 84: PSpellFireClaw(); return;
        case 85: PSpellBlackHole(); return;
        case 86: PSpellAnelaiker(); return;
        default: break;
    }
    SDL_Log("battle: party spell %d effect is not implemented yet", n);
}


// 몬스터 피해 숫자 자리 (+0x89, +0x8B 어긋남)
void Battle::MonNumberAt(int m, int& x, int& y) {
    x = MX(m) + S16(M(m) + 0x89);
    y = MY(m) + S16(M(m) + 0x8B);
}

void Battle::DrawMonsterPlain(int m) { video::DrawPlanarSprite(e_.Vga(), MX(m), MY(m), MSpr(m) + 4, D()); }
void Battle::DrawMonsterSolid(int m, std::uint8_t color) {
    video::DrawPlanarSpriteSolid(e_.Vga(), MX(m), MY(m), MSpr(m) + 4, color, D());
}
void Battle::DrawMonsterShaded(int m) {
    video::DrawPlanarSpriteRemapped(e_.Vga(), MX(m), MY(m), MSpr(m) + 4, e_.shade, D());
}

// 맞은 몬스터 깜빡임: last+1 장 동안 살아 있는 몬스터를 그리되 대상은 draw_target(장 번호) 로 그린다.
// by_index 면 원본처럼 대상 번호를 살아 있는 몬스터 목록의 순번과 비교한다 (4 에어볼트).
void Battle::BlinkMonster(int t, int last, const std::function<void(int)>& draw_target, bool by_index) {
    for (int k = 0; k <= last; ++k) {
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int o = mon_alive_[static_cast<std::size_t>(j)];
            if (by_index ? j == t : o == t) {
                draw_target(k);
            } else {
                DrawMonsterPlain(o);
            }
        }
        Present();
    }
}

// 0x00040A77 (0 프레아): 불꽃이 몬스터에게 날아가고, 몬스터가 색표 2 로 물든 뒤 깜빡인다
void Battle::PSpellFlare() {
    const int t = target_;
    ClearOffscreen();
    SceneWithPanelParty();
    SetEffFrame(8, 0);
    const int ex = MX(t) + 0x69 + (MSpr(t)[0] >> 1);
    const int ey = MY(t) - 0x91 + MSpr(t)[2];
    e_.SelectShade(2);
    Sfx(3);
    for (bool done = false; !done;) {
        if (9 < EffFrame(8)) {
            DrawMonsterShaded(t);
        }
        done = PlayEffect(ex, ey, 8);
        Present();
    }
    e_.SelectShade(7);
    SceneDeath(static_cast<int>(mon_.size()));
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterSolid(t, 7); });
    const int dmg = MemberMagicDamage(t);
    SceneWithPanelParty();
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    ShowNumber(x, y, 0x50, dmg);
}

// 0x00040E6E (1 칼프레아): 오른쪽 위에서 불꽃 4개, 그 뒤 몬스터마다 불꽃
void Battle::PSpellFlareAll() {
    SceneWithPanelParty();
    SetEffFrame(8, 0);
    const int roll = Rand(10);
    const int base = Rand(0x14) * roll;
    const int xs[4] = {base + 0xAA, base + 0x96, base + 0xB9, base + 0xA5};
    Sfx(3);
    RunTicks(8, [&] {
        for (int k = 0; k < 4; ++k) {
            ShowEffect(xs[k], k << 4, 8);
        }
    });
    ClearOffscreen();
    SceneWithPanelParty();
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = MX(m) + 0x69 + (MSpr(m)[0] >> 1);
        ey[static_cast<std::size_t>(k)] = MY(m) - 0x91 + MSpr(m)[2];
    }
    SetEffFrame(8, 0);
    e_.SelectShade(2);
    Sfx(3);
    RunTicks(8, [&] {
        if (6 < EffFrame(8)) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterShaded(mon_alive_[static_cast<std::size_t>(k)]);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 8);
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        ShowNumber(x, y, 0x50, MemberMagicDamageAll(m));
    }
}

// 0x00041363 (2 브리져드): 어두운 화면, 얼음이 몬스터 위로, 몬스터가 색표 3 으로 깜빡인다
void Battle::PSpellBlizzard() {
    const int t = target_;
    SceneShaded(3);
    SetEffFrame(0x19, 0);
    const int ex = MX(t) + S16(M(t) + 0x89) - 10;
    const int ey = MY(t) + S16(M(t) + 0x8B) - 0x1E;
    e_.SelectShade(3);
    Sfx(7);
    for (bool done = false; !done;) {
        if (10 < EffFrame(0x19)) {
            DrawMonsterShaded(t);
        }
        done = PlayEffect(ex, ey, 0x19);
        Present();
    }
    e_.SelectShade(7);
    SceneShaded(3);
    DrawParty();
    DrawMonsters();
    Present();
    Present();
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(3);
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    e_.SelectShade(7);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    const int dmg = MemberMagicDamage(t);
    SceneWithPanelParty();
    ShowNumber(x, y, 0x50, dmg);
}

// 0x000416C9 (3 칼브리져드): 살아 있는 몬스터 모두에게 얼음
void Battle::PSpellBlizzardAll() {
    SceneShaded(3);
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = MX(m) + S16(M(m) + 0x89) - 10;
        ey[static_cast<std::size_t>(k)] = MY(m) + S16(M(m) + 0x8B) - 0x1E;
    }
    SetEffFrame(0x19, 0);
    e_.SelectShade(3);
    Sfx(7);
    RunTicks(0x19, [&] {
        if (10 < EffFrame(0x19)) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterShaded(mon_alive_[static_cast<std::size_t>(k)]);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x19);
        }
    });
    e_.SelectShade(7);
    SceneShaded(3);
    DrawParty();
    DrawMonsters();
    Present();
    Present();
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        ShowNumber(x, y, 0x50, MemberMagicDamageAll(m));
    }
}

// 0x00041A2E (4 에어볼트): 화면이 번쩍이고 번개가 몬스터에게 내리친다
void Battle::PSpellAirBolt() {
    const int t = target_;
    const int ex = (MSpr(t)[0] >> 1) + MX(t) - 10;
    const int ey = MY(t) - 0x7D + MSpr(t)[2];
    Sfx(4);
    SceneWithPanelParty();
    e_.FillPage(0x50, D());
    DrawParty();
    DrawMonsters();
    video::DrawPlanarSprite(e_.Vga(), ex, 0, EffectSprite(0x3F) + 4, D());
    Present();
    ClearOffscreen();
    SceneWithPanelParty();
    SetEffFrame(9, 0);
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 9);
        Present();
    }
    SceneDeath(static_cast<int>(mon_.size()));
    // 원본은 대상 번호를 살아 있는 몬스터 순번과 비교한다
    BlinkMonster(t, 9, [&](int k) { k % 4 == 0 ? DrawMonsterSolid(t, 0x50) : DrawMonsterPlain(t); }, true);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    const int dmg = MemberMagicDamage(t);
    SceneWithPanelParty();
    ShowNumber(x, y, 0x50, dmg);
}

// 0x00041E42 (5 칼에어볼트): 번개가 몬스터마다 떨어지고 화면이 하얘졌다 돌아온다
void Battle::PSpellAirBoltAll() {
    Sfx(4);
    const std::uint8_t* bolt = EffectSprite(0x3F) + 4;
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = MX(m) + (MSpr(m)[0] >> 1) - 0x14;
        ey[static_cast<std::size_t>(k)] = MY(m) - 0x7D + MSpr(m)[2];
    }
    SceneShaded(3);
    for (int k = 0; k < n; ++k) {
        DrawParty();
        DrawMonsters();
        video::DrawPlanarSprite(e_.Vga(), ex[static_cast<std::size_t>(k)], 0, bolt, D());
        Present();
    }
    Tint(6);
    ResetDac();
    ClearOffscreen();
    SceneWithPanelParty();
    SetEffFrame(9, 0);
    Sfx(4);
    RunTicks(9, [&] {
        if (9 < EffFrame(9)) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterSolid(mon_alive_[static_cast<std::size_t>(k)], 0x50);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 9);
        }
    });
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        ShowNumber(x, y, 0x50, MemberMagicDamageAll(m));
    }
}


// 0x000409F0: 몬스터 레벨 - 시전자 레벨 + add (0~10). 0~9 난수가 이보다 크면 걸린다.
int Battle::MonResist(int m, int add) { return std::clamp(M(m)[0x7B] - P(pc_turn_)[0x938D] + add, 0, 10); }

// (*0x0007FD44)(그리는 페이지): 그리는 페이지를 바로 보이고 귀선을 기다린다 (그리는 과정이 그대로 보인다)
void Battle::ShowDraw() {
    e_.Vga().SetStartAddress(D() + video::kVisibleOrigin);
    e_.Clock().WaitRetrace();
}

// 죽은 몬스터: 되살아나는 몬스터 (+0 이 0 이 아님) 는 체력을 다 채우고 한 번만 되살아난다
void Battle::KillOrRevive(int m) {
    SetMI(m, 0x4F, 0);
    SetMI(m, 0x10, 0);
    if (MI(m, 0) != 0) {
        SetMI(m, 0x4F, MI(m, 0x53));
        SetMI(m, 0x10, 1);
        SetMI(m, 0, 0);
    }
}

// 0x000422C1 (6 포이즌): 독 기운이 감싸고 마법력 / 4 의 피해, 견디지 못하면 독 (공격·방어 반)
void Battle::PSpellPoison() {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(0x1C, 0);
    const int ex = MX(t) + (MSpr(t)[0] >> 1);
    const int ey = MY(t) - 10 + S16(M(t) + 0x8B);
    e_.SelectShade(1);
    Sfx(0x11);
    for (bool done = false; !done;) {
        if (9 < EffFrame(0x1C)) {
            DrawMonsterShaded(t);
        }
        done = PlayEffect(ex, ey, 0x1C);
        Present();
    }
    e_.SelectShade(7);
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(1);
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    e_.SelectShade(7);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    const int dmg = HurtMonster(t, static_cast<std::int16_t>(PU(pc_turn_, 0x9381) >> 2));
    SceneWithPanelParty();
    if (dmg != 0) {
        ShowNumber(x, y, 0x50, dmg);
    }
    if (MI(t, 0x10) == 1 && MI(t, 0x4F) != 0) {
        if (MonResist(t, 5) < Rand(10)) {
            SetMI(t, 0x10, 3);
            SetMI(t, 0x6B, MI(t, 0x6B) / 2);
            SetMI(t, 0x6F, MI(t, 0x6F) / 2);
        } else {
            ShowNumber(x, y, 0x50, 0);
        }
    }
}

// 0x0004275F (7 데스): 어두운 화면에 저승사자가 내려와 몬스터를 끌어올린다
void Battle::PSpellDeath() {
    const int t = target_;
    FillRectOn(0, 0, 0x160, 0xE8, 0, D());
    SceneShaded(4);
    SetEffFrame(0x1B, 0);
    Sfx(0x12);
    const int sx = MX(t);
    const int sy = MY(t);
    const int ex = sx - 0x1E + (MSpr(t)[0] >> 1);
    const int ey = sy - 0x6C;
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 0x1B);
        Present();
    }
    const std::uint8_t* reaper = EffectSprite(0xA4);
    const int rh = reaper[2];
    const auto frame = [&](int y) {
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int o = mon_alive_[static_cast<std::size_t>(j)];
            if (o == t) {
                DrawClipped(ex, y - rh, reaper);
                video::DrawPlanarSpriteRemapped(e_.Vga(), sx, y, MSpr(t) + 4, e_.shade, D());
            } else {
                DrawMonsterPlain(o);
            }
        }
        Present();
    };
    const auto leave = [&](int y) {
        e_.SelectShade(7);
        SceneWithPanelParty();
        for (; 0 < y; y -= 5) {
            DrawClipped(ex, y - rh, reaper);
            Present();
        }
    };
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(4);
    for (int y = sy; sy - 0x14 < y; y -= 5) {
        frame(y);
    }
    int y = sy - 0x14;
    if (M(t)[0x4C] == 2) {  // 죽음 속성을 막는 몬스터
        leave(y);
        return;
    }
    if (MonResist(t, 5) < Rand(10) && flag_ == 0) {
        SceneDeath(static_cast<int>(mon_.size()));
        for (; 0 < y; y -= 5) {
            frame(y);
        }
        e_.SelectShade(7);
        KillOrRevive(t);
    } else {
        leave(y);
    }
}

// 0x00042CD1 (8 프뉴마): 화면이 푸르게 어두워지고 흰 줄이 번쩍인다. 견디지 못한 몬스터는 왼쪽으로 밀려나 쓰러진다.
void Battle::PSpellPneuma() {
    Sfx(10);
    const std::uint8_t* pal = e_.TargetPalette();
    for (int c = 0; c < 0xFF; ++c) {
        e_.Vga().SetDac(c, pal[c * 3] / 2, pal[c * 3 + 1] / 2, pal[c * 3 + 2]);
    }
    SceneWithPanelParty();
    for (int k = 0; k < 0x32; ++k) {
        WhiteBands(k, 0);
        Present();
        e_.Delay(1);
    }
    std::array<int, 8> hit{};
    for (int j = 0; j < mon_alive_n_; ++j) {
        const int m = mon_alive_[static_cast<std::size_t>(j)];
        hit[static_cast<std::size_t>(m)] = 0;
        if (flag_ == 0) {
            // 원본은 +0x4E 를 아직 정하지 않은 포인터로 읽는다. 여기서는 이 몬스터의 값을 쓴다.
            if (MonResist(m, 5) < Rand(10) || M(m)[0x4E] == 2) {
                hit[static_cast<std::size_t>(m)] = 1;
            }
        }
    }
    FillRectOn(0x10, 0, 0x140, 0x10, 0, e_.ShownAt());
    FillRectOn(0x150, 0, 8, 0xE8, 0, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x150, 0xE8, C(), D());
    SceneDeath(static_cast<int>(mon_.size()));
    for (int k = 0; k < 0x32; ++k) {
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int m = mon_alive_[static_cast<std::size_t>(j)];
            if (hit[static_cast<std::size_t>(m)] == 0) {
                DrawMonsterPlain(m);
            } else {
                DrawClipped(MX(m) - k * 4, MY(m), MSpr(m));
            }
        }
        WaitShown();
        WhiteBands(k, 1);
        Present();
    }
    for (int j = 0; j < mon_alive_n_; ++j) {
        const int m = mon_alive_[static_cast<std::size_t>(j)];
        if (hit[static_cast<std::size_t>(m)] != 0) {
            // 원본 순서 그대로: 되살아나는 몬스터도 끝에 상태가 0 이 된다
            if (MI(m, 0) == 0) {
                SetMI(m, 0x4F, 0);
            } else {
                SetMI(m, 0x4F, MI(m, 0x53));
                SetMI(m, 0x10, 1);
                SetMI(m, 0, 0);
            }
            SetMI(m, 0x10, 0);
        }
    }
    ResetDac();
    Present();
    AliveMonsters();
}

// 0x000433FC (9 비오스): 동료 하나의 체력을 마법력 x 4 만큼 채운다
void Battle::PSpellBios() {
    const int t = target_;
    int heal = 0;
    if (P(t)[0x93E3] != 5) {
        SceneWithPanelParty();
        const int ex = (FrameSize(t, 0) >> 1) + PS(t, 0x9328) - 5;
        const int ey = FrameSize(t, 1) + PS(t, 0x932A) - 0x2D;
        SetEffFrame(7, 0);
        Sfx(0x10);
        RunTicks(7, [&] { ShowEffect(ex, ey, 7); });
        heal = static_cast<std::int16_t>(PU(pc_turn_, 0x9381) * 4);
        if (PU(t, 0x936D) < PU(t, 0x936B) + heal) {
            heal = static_cast<std::int16_t>(PU(t, 0x936D) - PU(t, 0x936B));
            SetP16(t, 0x936B, PU(t, 0x936D));
        } else {
            SetP16(t, 0x936B, PU(t, 0x936B) + heal);
        }
    }
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SceneWithPanelParty();
    if (heal != 0) {
        ShowNumber(x, y, 0x48, heal);
    }
}

// 0x000436A3 (10 비오스로): 살아 있는 동료 모두 (마법력 x 16 / 동료 수)
void Battle::PSpellBiosAll() {
    const int n = pc_alive_n_;
    std::array<int, 5> ex{}, ey{}, heal{};
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = (FrameSize(i, 0) >> 1) + PS(i, 0x9328) - 5;
        ey[static_cast<std::size_t>(k)] = FrameSize(i, 1) + PS(i, 0x932A) - 0x2D;
    }
    SceneWithPanelParty();
    SetEffFrame(7, 0);
    Sfx(0x10);
    RunTicks(7, [&] {
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 7);
        }
    });
    SceneWithPanelParty();
    const int each = (PU(pc_turn_, 0x9381) << 4) / std::max(1, n);
    for (int k = 0; k < n; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const std::size_t s = static_cast<std::size_t>(k);
        ex[s] = (FrameSize(i, 0) >> 1) + PS(i, 0x9328);
        heal[s] = static_cast<std::int16_t>(each);
        if (PU(i, 0x936D) < each + PU(i, 0x936B)) {
            heal[s] = static_cast<std::int16_t>(PU(i, 0x936D) - PU(i, 0x936B));
            SetP16(i, 0x936B, PU(i, 0x936D));
        } else {
            SetP16(i, 0x936B, PU(i, 0x936B) + each);
        }
    }
    for (int k = 0; k < n; ++k) {
        const std::size_t s = static_cast<std::size_t>(k);
        if (heal[s] != 0) {
            ShowNumber(ex[s], ey[s], 0x48, heal[s]);
        }
    }
}

// 0x00043A15 (11 리바이브): 어두워진 화면에 빛줄기가 내려오고, 쓰러진 동료가 최대 체력의 1/4 로 일어난다
void Battle::PSpellRevive() {
    const int t = target_;
    Sfx(8);
    SceneWithPanel();
    const int sx = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 0x0F;
    const int bottom = FrameSize(t, 1) + PS(t, 0x932A) - 6;
    const std::uint8_t* beam = EffectSprite(0x12E);
    SetEffFrame(0x1F, 0);
    DrawParty();
    e_.Flip();
    video::RemapRect(e_.Vga(), 0x10, 0x10, 0x140, 200, e_.shade, D());
    DrawParty();
    for (int y = 0; y < bottom; y += 3) {
        bool front = false;
        DrawClipped(sx, y, beam);
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            if (i == t || front) {  // 대상과 그 앞 (아래) 에 선 동료를 빛줄기 위에 다시 그린다
                front = true;
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        ShowDraw();
    }
    // 빛줄기 자국을 남긴 채 깨끗한 페이지와 보이는 페이지로 옮긴다
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, e_.ShownAt(), D());
    ShowDraw();
    const int end = PS(t, 0x932A) + FrameSize(t, 1) - 0x14;
    SetEffFrame(0x1F, 0);
    for (int y = 0x0F; y < end; y += 2) {
        PlayEffect(sx, y, 0x1F);
        Present();
    }
    // 원본은 0x00055DD8 이 0 을 돌려줄 때 지금 체력을 보인다. 되살린 경우 되살아난 체력을 보인다.
    const int shown = ItemEffect(9, t, 0);
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    if (shown != 0) {
        ShowNumber(x, y, 0x48, shown);
    }
}

// 0x00043DBC (12 리퓨어): 빛줄기가 내려오고 침묵 (상태 4) 을 푼다
void Battle::PSpellCureSilence() {
    const int t = target_;
    SceneWithPanel();
    const int sx = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 0x0F;
    const int ty = PS(t, 0x932A);
    const int bottom = FrameSize(t, 1) + ty - 3;
    const std::uint8_t* beam = EffectSprite(0x187);
    SetEffFrame(0x1F, 0);
    DrawParty();
    e_.Flip();
    video::RemapRect(e_.Vga(), 0x10, 0x10, 0x140, 200, e_.shade, D());
    DrawParty();
    Sfx(0x10);
    for (int y = 0x0F; y < bottom; y += 3) {
        DrawClipped(sx, y, beam);
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            if (ty <= PS(i, 0x932A)) {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        ShowDraw();
    }
    // 빛줄기 자국을 남긴 채 깨끗한 페이지와 보이는 페이지로 옮긴다
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, e_.ShownAt(), D());
    ShowDraw();
    const int end = PS(t, 0x932A) + FrameSize(t, 1) - 0x14;
    SetEffFrame(0x1F, 0);
    for (int y = 0x0F; y < end; y += 2) {
        PlayEffect(sx, y, 0x1F);
        Present();
    }
    if (P(t)[0x93E3] == 4) {
        P(t)[0x93E3] = 1;
        Tint(6);
        ResetDac();
    }
}


// 0x000440CA (13 소테리아): 돌이 된 동료 (상태 2) 를 풀고 게이지를 처음부터
void Battle::PSpellCureStone() {
    const int t = target_;
    SceneWithPanelParty();
    const int x = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 5;
    const int y = (FrameSize(t, 1) >> 1) + PS(t, 0x932A) - 7;
    SetEffFrame(0x0B, 0);
    if (P(t)[0x93E3] != 2) {
        return;
    }
    Sfx(7);
    do {
        PlayEffect(x, y, 0x0B);
        Present();
    } while (EffFrame(0x0B) < 6);
    P(t)[0x93E3] = 1;
    SetPI(t, 8, 0);
    SetPI(t, 0x0C, 0);
    SetPI(t, 0x9344, BarLength(PU(t, 0x936B), PU(t, 0x936D)));
    SetPI(t, 0x9348, BarLength(PU(t, 0x936F), PU(t, 0x9371)));
    SceneWithPanelParty();
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 0x0B);
        Present();
    }
}

// 0x00044367 (14 언포이즌): 독 (상태 3) 을 풀고 공격·방어를 기본값으로
void Battle::PSpellCurePoison() {
    const int t = target_;
    SceneWithPanelParty();
    const int x = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 5;
    const int y = (FrameSize(t, 1) >> 1) + PS(t, 0x932A) - 7;
    SetEffFrame(0x0C, 0);
    if (P(t)[0x93E3] != 3) {
        return;
    }
    Sfx(0x11);
    do {
        PlayEffect(x, y, 0x0C);
        Present();
    } while (EffFrame(0x0C) < 4);
    P(t)[0x93E3] = 1;
    SetPI(t, 8, 0);
    SetPI(t, 0x0C, 0);
    SceneWithPanelParty();
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 0x0C);
        Present();
    }
    SetP16(t, 0x9375, PU(t, 0x20));
    SetP16(t, 0x9379, PU(t, 0x24));
}

// 동료 하나에 효과 세트 set (같은 줄의 동료 뒤, 앞 줄 동료보다 먼저) (0x00044570 등)
void Battle::AllyBuffEffect(int set, bool sfx_first) {
    const int t = target_;
    if (sfx_first) {
        Sfx(0x13);
    }
    SceneWithPanel();
    const int ty = PS(t, 0x932A);
    const int ex = PS(t, 0x9328) + 0x1B;
    const int ey = FrameSize(t, 1) + ty - 10;
    SetEffFrame(set, 0);
    if (!sfx_first) {
        Sfx(0x13);
    }
    RunTicks(set, [&] {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (PS(i, 0x932A) == ty) {
                ShowEffect(ex, ey, set);
            }
        }
    });
}

// 0x00044570 (15 메이크업): 공격력 + 마법력 / 2 (기본값 x 2 까지)
void Battle::PSpellAttackUp() {
    const int t = target_;
    AllyBuffEffect(0x20);
    const int add = static_cast<std::int16_t>(PU(pc_turn_, 0x9381) / 2);
    SetP16(t, 0x9375, PI(t, 0x20) * 2 < PU(t, 0x9375) + add ? PI(t, 0x20) * 2 : PU(t, 0x9375) + add);
}

// 0x000447D9 (16 프로텍트): 방어력 + 마법력 / 2 (기본값 x 2 까지)
void Battle::PSpellDefenseUp() {
    const int t = target_;
    AllyBuffEffect(0x22);
    const int add = static_cast<std::int16_t>(PU(pc_turn_, 0x9381) / 2);
    SetP16(t, 0x9379, PI(t, 0x24) * 2 < PU(t, 0x9379) + add ? PI(t, 0x24) * 2 : PU(t, 0x9379) + add);
}

// 0x00044A42 (17 스피드): 민첩 + 마법력 / 2 (400 까지). 이미 기본값보다 빠르면 그대로.
void Battle::PSpellSpeed() {
    const int t = target_;
    if (P(t)[0x93E3] == 5) {
        return;
    }
    AllyBuffEffect(0x23, true);
    const int add = static_cast<std::int16_t>(PU(pc_turn_, 0x9381) / 2);
    if (PU(t, 0x937D) <= PI(t, 0x28)) {
        SetP16(t, 0x937D, add + PU(t, 0x937D) < 0x191 ? PU(t, 0x937D) + add : 400);
    }
}

// 0x00044CD7 (18 큐리): 마법력 + 시전자 마법력 / 2 (기본값 x 2 까지)
void Battle::PSpellMagicUp() {
    const int t = target_;
    AllyBuffEffect(0x21);
    const int add = static_cast<std::int16_t>(PU(pc_turn_, 0x9381) / 2);
    SetP16(t, 0x9381, PI(t, 0x2C) * 2 < PU(t, 0x9381) + add ? PI(t, 0x2C) * 2 : PU(t, 0x9381) + add);
}

// 0x00044F40 (19 타르카): 일격값 +1 (10 까지)
void Battle::PSpellTarka() {
    const int t = target_;
    AllyBuffEffect(0x2B);
    SetP16(t, 0x9389, PU(t, 0x9389) + 1);
    if (9 < PU(t, 0x9389)) {
        SetP16(t, 0x9389, 10);
    }
}

// 0x00045472 (21 바이샤): 회피값 +1 (10 까지)
void Battle::PSpellVaisha() {
    const int t = target_;
    AllyBuffEffect(0x2C);
    SetP16(t, 0x9385, PU(t, 0x9385) + 1);
    if (9 < PU(t, 0x9385)) {
        SetP16(t, 0x9385, 10);
    }
}

// 몬스터 하나가 색표 0 으로 물들고 효과 set, 깜빡임 (0x00045144 / 0x00045676)
void Battle::MonsterDebuffEffect(int set) {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(set, 0);
    const int x = MX(t) + S16(M(t) + 0x89);
    const int y = MY(t) + S16(M(t) + 0x8B);
    e_.SelectShade(0);
    Sfx(0x0F);
    for (bool done = false; !done;) {
        if (EffFrame(set) < 2) {
            DrawMonsterShaded(t);
        }
        done = PlayEffect(x, y, set);
        Present();
    }
    e_.SelectShade(7);
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(0);
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    e_.SelectShade(7);
}

// 0x00045144 (20 리타르카): 몬스터의 일격값 -1
void Battle::PSpellRetarka() {
    MonsterDebuffEffect(1);
    if (M(target_)[0x7D] != 0) {
        --M(target_)[0x7D];
    }
}

// 0x00045676 (22 언바이샤): 몬스터의 회피값 -1
void Battle::PSpellUnvaisha() {
    MonsterDebuffEffect(0x1A);
    if (M(target_)[0x7C] != 0) {
        --M(target_)[0x7C];
    }
}

// 0x000459A4 (23 언파르죤): 모두의 마법력을 1/5 로. 다시 쓰면 원래대로 (원래 값은 동료 +0x30, 몬스터 +0x1C 에)
void Battle::PSpellUnparzon() {
    SceneWithPanelParty();
    Present();
    Sfx(0x13);
    DimFlash(false, true, true);
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = draw_order_[n];
        if (PI(i, 0x30) == 0) {
            SetPI(i, 0x30, PU(i, 0x9381));
            SetP16(i, 0x9381, PI(i, 0x30) / 5);
        } else {
            SetP16(i, 0x9381, PI(i, 0x30));
            SetPI(i, 0x30, 0);
        }
    }
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x1C) == 0) {
            SetMI(m, 0x1C, MI(m, 0x73));
            SetMI(m, 0x73, MI(m, 0x1C) / 5);
        } else {
            SetMI(m, 0x73, MI(m, 0x1C));
            SetMI(m, 0x1C, 0);
        }
    }
}

// 0x00045E39 (24 파르죤): 모두의 마법력을 두 배로. 다시 쓰면 원래대로 (동료는 +0x2C 에 둔다)
void Battle::PSpellParzon() {
    SceneWithPanelParty();
    Present();
    Sfx(0x13);
    DimFlash(true, true, false);
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        if (PI(i, 0x2C) == 0) {
            SetPI(i, 0x2C, PU(i, 0x9381));
            SetP16(i, 0x9381, PU(i, 0x9381) * 2);
        } else {
            SetP16(i, 0x9381, PI(i, 0x2C));
            SetPI(i, 0x2C, 0);
        }
    }
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x1C) == 0) {
            SetMI(m, 0x1C, MI(m, 0x73));
            SetMI(m, 0x73, MI(m, 0x73) * 2);
        } else {
            SetMI(m, 0x73, MI(m, 0x1C));
            SetMI(m, 0x1C, 0);
        }
    }
}


// 동료를 그리되 시전자는 돌아서서 (좌우를 뒤집어) shift 만큼 오른쪽에. move 면 시전자 자리를 0x20 옮긴다.
void Battle::DrawPartyTurned(int shift, bool move) {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = draw_order_[n];
        const std::uint8_t* set = PAni(i);
        const std::uint8_t* f = set + 6 + I32(set + 2) * 0x43;
        for (int k = 0; k < f[0]; ++k) {
            const int x = PS(i, 0x9328) + S16(f + 0x17 + k * 2);
            const int y = PS(i, 0x932A) + S16(f + 0x2D + k * 2);
            const std::uint8_t* spr = PcFrame(i, U16(f + 1 + k * 2));
            if (i == pc_turn_) {
                DrawClipped(x + shift, y, spr, true);
                if (move) {
                    SetP16(i, 0x9328, PS(i, 0x9328) + 0x20);
                    SetP16(i, 0x932C, PS(i, 0x932C) + 0x20);
                }
            } else {
                video::DrawPlanarSprite(e_.Vga(), x, y, spr + 4, D());
            }
        }
    }
    Present();
}

// 0x000462B2 (25 텔레포): 화면이 세 번 어두워졌다 밝아지고, 성공하면 시전자가 돌아서서 달아난다 (전투 끝)
void Battle::PSpellEscape() {
    Sfx(0x13);
    SceneWithPanel();
    DrawPartyTurned(0x10, false);
    for (int round = 0; round < 3; ++round) {
        for (int k = 0x20; 0x10 < k; --k) {
            e_.SetDacFraction(k, 0x20);
            WaitShown();
        }
        DrawPartyTurned(0x10, false);
        for (int k = 0x10; k < 0x20; ++k) {
            e_.SetDacFraction(k, 0x20);
            WaitShown();
        }
    }
    e_.SetDacFraction(0x20, 0x20);
    // 원본 그대로: 0~9 난수가 시전자의 회피값보다 크면 성공한다
    if (flag_ == 0 && PU(pc_turn_, 0x9385) < Rand(10)) {
        e_.SetDacFraction(0x10, 0x20);
        DrawPartyTurned(0x20, true);
        fled_ = true;
    } else {
        Sfx(0x19);
    }
}

// 0x000468B4 (26 사마가엘, 체력 마법력 x 2) / 0x00046FD5 (27 소우로엘, 마력 마법력 / 4): 몬스터의 기운을 빨아 시전자가 가져온다
void Battle::PSpellDrain(bool mp) {
    const int t = target_;
    const int set = mp ? 0x25 : 0x24;
    SceneWithPanelParty();
    SetEffFrame(set, 0);
    const int my = MY(t);
    const int mx = MX(t) + S16(M(t) + 0x89) + 10;
    const int mny = my + S16(M(t) + 0x8B) + 5;
    Sfx(0x0B);
    for (bool done = false; !done;) {
        done = PlayEffect(mx, mny, set);
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int o = mon_alive_[static_cast<std::size_t>(j)];
            if (my < MY(o)) {
                DrawMonsterPlain(o);
            }
        }
        Present();
    }
    SceneWithPanelParty();
    Present();
    Tint(mp ? 2 : 0);
    ResetDac();
    SceneWithPanelParty();
    const int c = pc_turn_;
    const int cy = PS(c, 0x932A);
    const int cx = PS(c, 0x9328) + (FrameSize(c, 0) >> 1) - 5;
    const int ccy = (FrameSize(c, 1) >> 1) + cy - 5;
    SetEffFrame(set, EffCount(set) - 1);  // 거꾸로 돌린다
    tick_ = 0;
    do {
        do {
            for (std::size_t k = 0; k < pc_.size(); ++k) {
                const int i = draw_order_[k];
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                if (PS(i, 0x932A) == cy) {
                    ShowEffect(cx, ccy, set);
                }
            }
            Present();
        } while (tick_ == 0);
        tick_ = 0;
        SetEffFrame(set, EffFrame(set) - 1);
    } while (-1 < EffFrame(set));
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(mp ? 3 : 2);
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    e_.SelectShade(7);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    const int off = mp ? 0x57 : 0x4F;
    int amount = static_cast<std::int16_t>(mp ? PU(c, 0x9381) >> 2 : PU(c, 0x9381) * 2);
    if (MI(t, off) < amount) {
        amount = static_cast<std::int16_t>(MI(t, off));
        SetMI(t, off, 0);
    } else {
        SetMI(t, off, MI(t, off) - amount);
    }
    SceneWithPanelParty();
    ShowNumber(x, y, mp ? 1 : 0x50, amount);
    const int cur = mp ? 0x936F : 0x936B;
    const int max = mp ? 0x9371 : 0x936D;
    if (PU(c, max) < PU(c, cur) + amount) {
        amount = static_cast<std::int16_t>(PU(c, max) - PU(c, cur));
        SetP16(c, cur, PU(c, max));
    } else {
        SetP16(c, cur, PU(c, cur) + amount);
    }
    PcNumberAt(c, x, y);
    if (amount != 0) {
        ShowNumber(x, y, mp ? 0x87 : 0x48, amount);
    }
}

// 몬스터 하나에 효과를 씌우고 깜빡인 뒤, 견디지 못하면 상태 status (0x0004771B / 0x00047D24)
void Battle::MonsterStatusSpell(int set, int shade, int frames_before, int status, int tint, int sfx) {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(set, 0);
    const int my = MY(t);
    if (frames_before >= 0) {
        e_.SelectShade(shade);
    }
    Sfx(sfx);
    for (bool done = false; !done;) {
        if (frames_before >= 0 && frames_before < EffFrame(set)) {
            DrawMonsterShaded(t);
        }
        if (frames_before < 0) {
            done = PlayEffect((MSpr(t)[0] >> 1) + MX(t) - 0x23, MSpr(t)[2] + my - 0x4C, set);
            for (int j = 0; j < mon_alive_n_; ++j) {
                const int o = mon_alive_[static_cast<std::size_t>(j)];
                if (my < MY(o)) {
                    DrawMonsterPlain(o);
                }
            }
        } else {
            done = PlayEffect(MX(t) + (MSpr(t)[0] >> 1), my - 0x1E + S16(M(t) + 0x8B), set);
        }
        Present();
    }
    e_.SelectShade(7);
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(shade);
    if (frames_before < 0) {
        BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterShaded(t) : DrawMonsterPlain(t); });
    } else {
        BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    }
    e_.SelectShade(7);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    SceneWithPanelParty();
    if (MonResist(t, 5) < Rand(10) && flag_ == 0) {
        SetMI(t, 0x10, status);
        if (tint >= 0) {
            Tint(tint);
            ResetDac();
        }
    } else {
        ShowNumber(x, y, 0x87, 0);
    }
}

// 0x0004771B (28 사일런스): 몬스터가 침묵 (상태 4) 에 걸린다
void Battle::PSpellSilence() {
    MonsterStatusSpell(0x26, 3, -1, 4, 2, 0x13);
}

// 0x00047D24 (30 스톤): 몬스터가 돌 (상태 2) 이 된다
void Battle::PSpellStone() {
    MonsterStatusSpell(0x28, 4, 0x0B, 2, -1, 7);
}

// 0x00047AD8 (29 배리어): 시전자 앞에 방벽 (효과 0x27 네 바퀴). 방벽 값 (+0x34) = 마법력 x 4
void Battle::PSpellBarrier() {
    const int c = pc_turn_;
    SceneWithPanel();
    const int cy = PS(c, 0x932A);
    const int ex = PS(c, 0x9328) - 0x0F;
    SetEffFrame(0x27, 0);
    tick_ = 0;
    Sfx(0x13);
    for (int rounds = 4; rounds != 0;) {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (PS(i, 0x932A) == cy) {
                ShowEffect(ex, cy, 0x27);
            }
        }
        Present();
        if (tick_ != 0) {
            tick_ = 0;
            SetEffFrame(0x27, EffFrame(0x27) + 1);
            if (EffCount(0x27) <= EffFrame(0x27)) {
                SetEffFrame(0x27, 0);
                --rounds;
            }
        }
    }
    const int value = static_cast<std::int16_t>(PU(c, 0x9381) << 2);
    SetPI(c, 0x34, value);
    SceneWithPanelParty();
    ShowNumber(PS(c, 0x9328) - 0x14, PS(c, 0x932A), 0x50, value);
}


// 0x000480B9 (32): 효과 7, 쓰러진 동료면 되살리고 체력 +1
void Battle::PSpellRaise() {
    const int t = target_;
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SetEffFrame(7, 0);
    Sfx(8);
    for (bool done = false; !done;) {
        done = PlayEffect(x - 5, y, 7);
        Present();
    }
    if (P(t)[0x93E3] == 5) {
        ItemEffect(9, t, 0);
    }
    int heal = 1;
    if (PU(t, 0x936D) < PU(t, 0x936B) + 1) {
        heal = static_cast<std::int16_t>(PU(t, 0x936D) - PU(t, 0x936B));
        SetP16(t, 0x936B, PU(t, 0x936D));
    } else {
        SetP16(t, 0x936B, PU(t, 0x936B) + 1);
    }
    SceneWithPanelParty();
    if (heal != 0) {
        ShowNumber(x, y, 0x48, heal);
    }
}

// 0x000483D2 (33): 시전자가 쓰러지는 대신 다른 동료를 모두 되살려 체력을 다 채운다 (모두 살아 있으면 아무 일도 없다)
void Battle::PSpellSacrifice() {
    const int n = static_cast<int>(pc_.size());
    if (n == pc_alive_n_) {
        return;
    }
    const int c = pc_turn_;
    std::array<int, 5> x{}, y{};
    for (int i = 0; i < n; ++i) {
        PcNumberAt(i, x[static_cast<std::size_t>(i)], y[static_cast<std::size_t>(i)]);
        x[static_cast<std::size_t>(i)] -= 5;
    }
    SceneWithPanelParty();
    SetEffFrame(7, 0);
    Sfx(0x10);
    RunTicks(7, [&] {
        for (int i = 0; i < n; ++i) {
            if (i != c) {
                ShowEffect(x[static_cast<std::size_t>(i)], y[static_cast<std::size_t>(i)], 7);
            }
        }
    });
    SceneWithPanelParty();
    for (int i = 0; i < n; ++i) {
        if (i == c) {
            continue;
        }
        ItemEffect(9, i, 0);
        SetP16(i, 0x936B, PU(i, 0x936D));
        if (PU(i, 0x936B) != 0) {
            ShowNumber(x[static_cast<std::size_t>(i)], y[static_cast<std::size_t>(i)], 0x48, PU(i, 0x936B));
        }
    }
    SceneWithPanel();
    DrawParty();
    Present();
    SetPI(c, 0x0C, 5);
    SetI32(PAni(c) + 2, 0);
    busy_[static_cast<std::size_t>(c)] = 1;
    while (busy_[static_cast<std::size_t>(c)] != 0) {
        DrawParty();
        Present();
        AdvanceAniOf(c);
    }
    Fallen(c);
    SetPI(c, 8, 10);
    P(c)[0x93E3] = 5;
    SetPI(c, 0x0C, 10);
}

// 체력을 amount 만큼 (최대까지) 채우고 채운 양을 shown[slot] 에
void Battle::HealShown(int i, int amount, std::array<int, 5>& shown, int slot) {
    if (PU(i, 0x936D) < amount + PU(i, 0x936B)) {
        amount = PU(i, 0x936D) - PU(i, 0x936B);
    }
    SetP16(i, 0x936B, PU(i, 0x936B) + amount);
    shown[static_cast<std::size_t>(slot)] = amount;
}

// 효과 세트를 틱 둘마다 한 프레임 (0x00048706 등)
// 0x00048706 (34): 동료 하나의 체력을 구슬 레벨 x 128 채운다
void Battle::PSpellOrbHeal() {
    const int t = target_;
    SceneWithPanelParty();
    const int ty = PS(t, 0x932A);
    const int ex = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 0x1D;
    const int ey = FrameSize(t, 1) + ty - 0x0D;
    tick_ = 0;
    SetEffFrame(6, 0);
    Sfx(8);
    do {
        do {
            for (std::size_t k = 0; k < pc_.size(); ++k) {
                const int i = draw_order_[k];
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                if (PS(i, 0x932A) == ty) {
                    ShowEffect(ex, ey, 6);
                }
            }
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(6, EffFrame(6) + 1);
    } while (EffFrame(6) < EffCount(6));
    std::array<int, 5> shown{};
    HealShown(t, OrbLevel(pc_turn_) * 0x80, shown, 0);
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    if (shown[0] != 0) {
        ShowNumber(x, y, 0x48, shown[0]);
    }
}

// 0x00048A2A (35: 구슬 레벨 x 256 / 살아 있는 동료 수) / 0x00048D70 (36: 구슬 레벨 x (500 / 동료 수)): 동료 모두 회복.
// 원본은 쓰러진 동료의 체력도 올린다.
void Battle::PSpellOrbHealAll(bool big) {
    const int n = static_cast<int>(pc_.size());
    const int set = big ? 0x29 : 6;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) + (FrameSize(i, 0) >> 1) + (big ? 5 : -0x1D);
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + FrameSize(i, 1) + (big ? -0x28 : -0x0D);
    }
    SceneWithPanelParty();
    Sfx(8);
    tick_ = 0;
    SetEffFrame(set, 0);
    do {
        do {
            for (int k = 0; k < n; ++k) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], set);
            }
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(set, EffFrame(set) + 1);
    } while (EffFrame(set) < EffCount(set));
    const int level = OrbLevel(pc_turn_);
    std::array<int, 5> shown{};
    for (int i = 0; i < n; ++i) {
        const int amount = big ? level * (500 / n) : (level << 8) / std::max(1, pc_alive_n_);
        HealShown(i, amount, shown, i);
        SceneWithPanelParty();
        int x = 0, y = 0;
        PcNumberAt(i, x, y);
        if (shown[static_cast<std::size_t>(i)] != 0) {
            ShowNumber(x, y, 0x48, shown[static_cast<std::size_t>(i)]);
        }
    }
}

// 0x000490BA (37): 쓰러진 동료 하나를 되살려 체력을 다 채운다
void Battle::PSpellOrbRevive() {
    const int t = target_;
    if (P(t)[0x93E3] != 5) {
        return;
    }
    Sfx(8);
    const int ty = PS(t, 0x932A);
    const int ex = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) + 5;
    const int ey = FrameSize(t, 1) + ty - 0x28;
    SceneWithPanelParty();
    tick_ = 0;
    SetEffFrame(0x29, 0);
    do {
        do {
            for (std::size_t k = 0; k < pc_.size(); ++k) {
                const int i = draw_order_[k];
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                if (PS(i, 0x932A) == ty) {
                    ShowEffect(ex, ey, 0x29);
                }
            }
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(0x29, EffFrame(0x29) + 1);
    } while (EffFrame(0x29) < EffCount(0x29));
    ItemEffect(9, t, 0);
    int shown = PU(t, 0x936D);
    if (PU(t, 0x936B) == 0) {
        SetP16(t, 0x936B, PU(t, 0x936D));
    } else {
        shown = PU(t, 0x936D) - PU(t, 0x936B);
        SetP16(t, 0x936B, PU(t, 0x936D));
    }
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    if (shown != 0) {
        ShowNumber(x, y, 0x48, shown);
    }
}


// 공용: 효과 세트를 틱 둘마다 한 프레임 넘기며 rounds 바퀴 돈다
void Battle::RunTicksSlow(int set, int rounds, const std::function<void()>& draw) {
    tick_ = 0;
    SetEffFrame(set, 0);
    while (rounds != 0) {
        draw();
        Present();
        if (1 < tick_) {
            tick_ = 0;
            SetEffFrame(set, EffFrame(set) + 1);
            if (EffCount(set) <= EffFrame(set)) {
                SetEffFrame(set, 0);
                --rounds;
            }
        }
    }
}

// 0x00049410 (38 엘가임): 38.VIS, 화면이 하얘지고 동료와 몬스터 모두 체력을 가득 채운다
void Battle::PSpellElgaim() {
    SceneWithPanelParty();
    PlayVisOverlay("38.VIS");
    Tint(6);
    ResetDac();
    Sfx(8);
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const int heal = PU(i, 0x936D) - PU(i, 0x936B);
        SetP16(i, 0x936B, PU(i, 0x936B) + heal);
        if (heal != 0) {
            int x = 0, y = 0;
            PcNumberAt(i, x, y);
            ShowNumber(x, y, 0x48, heal);
        }
    }
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int heal = MI(m, 0x53) - MI(m, 0x4F);
        SetMI(m, 0x4F, MI(m, 0x4F) + heal);
        if (heal != 0) {
            int x = 0, y = 0;
            MonNumberAt(m, x, y);
            ShowNumber(x, y, 0x48, heal);
        }
    }
}

// 0x000496B3 (39 코룬푸): 몬스터만 남긴 화면에 39.VIS, 몬스터 모두에게 구슬 레벨 x 300 / 몬스터 수
void Battle::PSpellKorunpu() {
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        x[static_cast<std::size_t>(k)] = MX(m);
        y[static_cast<std::size_t>(k)] = MY(m);
    }
    ClearOffscreen();
    SceneWithPanel();
    DrawMonsters();
    Keep();
    Sfx(0x21);
    PlayVisOverlay("39.VIS");
    const int total = OrbLevel(pc_turn_) * 300;
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int nx = x[static_cast<std::size_t>(k)] + S16(M(m) + 0x89);
        const int ny = y[static_cast<std::size_t>(k)] + S16(M(m) + 0x8B);
        int dmg = Boost(static_cast<std::int16_t>(total / std::max(1, n)));
        if (MI(m, 0x4F) < dmg) {
            dmg = static_cast<std::int16_t>(MI(m, 0x4F));
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        }
        ShowNumber(nx, ny, 0x50, dmg);
    }
}

// 0x00049AFD (40 레이업): 화면이 푸르러지고 동료 하나의 공격력 + 구슬 레벨 x 16 (기본값 x 2 까지)
void Battle::PSpellLayupOne() {
    const int t = target_;
    Tint(2);
    ResetDac();
    SceneWithPanel();
    const int ty = PS(t, 0x932A);
    const int ex = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) - 5;
    const int ey = FrameSize(t, 1) + ty - 0x32;
    Sfx(0x13);
    RunTicksSlow(0x2E, 3, [&] {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (PS(i, 0x932A) == ty) {
                ShowEffect(ex, ey, 0x2E);
            }
        }
    });
    const int add = static_cast<std::int16_t>(OrbLevel(pc_turn_) * 0x10);
    SetP16(t, 0x9375, add + PU(t, 0x9375) < PI(t, 0x20) * 2 ? PU(t, 0x9375) + add : PI(t, 0x20) * 2);
}

// 0x00049DDB (41 마니레에업): 동료 모두의 공격력 + (구슬 번호 - 1) x 16 (원본 그대로 레벨이 아니라 번호)
void Battle::PSpellLayupAll() {
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) + (FrameSize(i, 0) >> 1) - 5;
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + FrameSize(i, 1) - 0x32;
    }
    Sfx(0x13);
    SceneWithPanelParty();
    RunTicksSlow(0x2E, 3, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x2E);
        }
    });
    const int add = (P(pc_turn_)[0x938E] - 1) * 0x10;
    for (int i = 0; i < n; ++i) {
        SetP16(i, 0x9375, add + PU(i, 0x9375) < PI(i, 0x20) * 2 ? PU(i, 0x9375) + add : PI(i, 0x20) * 2);
    }
}

// 0x0004A08C (42 하프): 42.VIS, 화면이 푸르고 붉어진 뒤 견디지 못한 몬스터의 공격력이 반으로
void Battle::PSpellHarp() {
    SceneWithPanel();
    Sfx(0x1F);
    PlayVisOverlay("42.VIS");
    Tint(3);
    ResetDac();
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int cut = 0;
        // 원본은 저항 레벨을 고른 대상 (target_) 으로 계산한다
        const int t = target_ >= 0 && target_ < static_cast<int>(mon_.size()) ? target_ : m;
        if (MonResist(t, 2) < Rand(10)) {
            cut = MI(m, 0x6B) >> 1;
        }
        SetMI(m, 0x6B, MI(m, 0x6B) - cut < 0 ? 0 : MI(m, 0x6B) - cut);
    }
}

// 0x0004A2DA (43 레시): 화면이 붉어진 뒤 43.VIS, 몬스터 모두에게 구슬 레벨 x 500 / 몬스터 수
void Battle::PSpellResii() {
    Tint(0);
    ResetDac();
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        x[static_cast<std::size_t>(k)] = MX(m) + S16(M(m) + 0x89);
        y[static_cast<std::size_t>(k)] = MY(m) + S16(M(m) + 0x8B);
    }
    SceneWithPanel();
    Sfx(0x20);
    PlayVisOverlay("43.VIS");
    const int total = OrbLevel(pc_turn_) * 500;
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int dmg = Boost(static_cast<std::int16_t>(total / std::max(1, n)));
        if (MI(m, 0x4F) - dmg < 0) {
            dmg = static_cast<std::int16_t>(MI(m, 0x4F));
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        }
        if (dmg != 0) {
            ShowNumber(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x50, dmg);
        }
    }
}


// 대상 몬스터가 흔들리는 동안 효과 set 을 한 바퀴, 끝나면 finish() 의 값을 숫자로 (0x0004A58C / 0x0004AA31)
void Battle::ShakeStrike(int set, const std::function<int()>& finish) {
    const int t = target_;
    SceneWithPanelParty();
    SceneDeath(static_cast<int>(mon_.size()));
    const int sx = MX(t);
    const int sy = MY(t);
    const int ex = sx + S16(M(t) + 0x89);
    const int ey = sy + S16(M(t) + 0x8B) - 0x14;
    SetEffFrame(set, 0);
    tick_ = 0;
    Sfx(0x22);
    for (int k = 0;; k = (k + 1) % 0x14) {
        for (std::size_t n = 0; n < mon_.size(); ++n) {
            const int o = static_cast<int>(n);
            if (MI(o, 0x10) == 0) {
                continue;
            }
            if (o == t) {
                if (kShake[k] == -2) {
                    video::DrawPlanarSpriteSolid(e_.Vga(), sx + kShake[k], sy, MSpr(t) + 4, 0x50, D());
                } else {
                    video::DrawPlanarSprite(e_.Vga(), sx + kShake[k], sy, MSpr(t) + 4, D());
                }
            } else {
                DrawMonsterPlain(o);
            }
        }
        ShowEffect(ex, ey, set);
        Present();
        if (tick_ != 0) {
            tick_ = 0;
            SetEffFrame(set, EffFrame(set) + 1);
            if (EffCount(set) <= EffFrame(set)) {
                const int shown = finish();
                SceneWithPanelParty();
                int x = 0, y = 0;
                MonNumberAt(t, x, y);
                ShowNumber(x, y, 0x50, shown);
                return;
            }
        }
    }
}

// 0x0004A58C (44 크로스 슬래쉬): 공격력을 두 배로 한 번 벤다
void Battle::PSpellCrossSlash() {
    ShakeStrike(0x2A, [&] {
        const int c = pc_turn_;
        const int atk = PU(c, 0x9375);
        SetP16(c, 0x9375, atk << 1);
        const int dmg = static_cast<std::int16_t>(MemberDamage(target_));
        SetP16(c, 0x9375, atk);
        return dmg;
    });
}

// 0x0004AA31 (46 스핑크 러쉬): 견디지 못한 몬스터는 남은 체력을 모두 잃는다
void Battle::PSpellSpinkRush() {
    ShakeStrike(0x18, [&] {
        const int t = target_;
        int dmg = 0;
        if (MonResist(t, 5) < Rand(10) && flag_ == 0) {
            dmg = static_cast<std::int16_t>(MI(t, 0x4F));
            SetMI(t, 0x4F, 0);
        }
        return dmg;
    });
}

// 0x0004A8E4 (45 검으로 막기, 화면이 한 번 번쩍) / 0x0004ADF4 (47 회피): 시전자 +0 에 막기 종류 (1 막기, 2 피해 되치기)
void Battle::GuardSelf(int value, bool flash) {
    const int c = pc_turn_;
    SceneWithPanelParty();
    if (flash) {
        FillRect(0x10, 0x10, 0x140, 200, 0x43);
        Present();
    }
    int x = 0, y = 0;
    PcNumberAt(c, x, y);
    x -= 5;
    SetEffFrame(7, 0);
    tick_ = 0;
    Sfx(0x10);
    do {
        do {
            ShowEffect(x, y, 7);
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(7, EffFrame(7) + 1);
    } while (EffFrame(7) < EffCount(7));
    SetPI(c, 0, value);
}

// 0x0004AF0C (48 투르): 48A.VIS, 화면이 푸르러진 뒤 48B.VIS 와 48C.VIS, 몬스터 모두에게 구슬 레벨 x 500 / 몬스터 수
void Battle::PSpellTur() {
    SceneWithPanel();
    Sfx(3);
    PlayVisOverlay("48A.VIS");
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        x[static_cast<std::size_t>(k)] = MX(m);
        y[static_cast<std::size_t>(k)] = MY(m);
    }
    Tint(2);
    ResetDac();
    ClearOffscreen();
    SceneWithPanel();
    video::DrawPlanarSprite(e_.Vga(), 0xF7, 0x66, EffectSprite(0x9A) + 4, D());
    DrawMonsters();
    Keep();
    PlayVisOverlay("48B.VIS");
    SceneWithPanel();
    PlayVisOverlay("48C.VIS");
    SceneWithPanelParty();
    const int total = OrbLevel(pc_turn_) * 500;
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int dmg = Boost(static_cast<std::int16_t>(total / std::max(1, n)));
        if (MI(m, 0x4F) < dmg) {
            dmg = static_cast<std::int16_t>(MI(m, 0x4F));
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        }
        ShowNumber(x[static_cast<std::size_t>(k)] + S16(M(m) + 0x89), y[static_cast<std::size_t>(k)] + S16(M(m) + 0x8B), 0x50, dmg);
    }
}

// 0x0004B3E8 (49 플라즈마): 화면이 하얘지고 번개 기둥이 몬스터를 감싼다. 피해 구슬 레벨 x 128
void Battle::PSpellPlasma() {
    const int t = target_;
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    SetEffFrame(0x31, 0);
    const int sx = MX(t);
    const int sy = MY(t);
    const int ex = sx - 0x0B + (MSpr(t)[0] >> 1);
    const int ey = sy - 0xB4 + MSpr(t)[2];
    Sfx(0x10);
    for (bool done = false; !done;) {
        video::DrawPlanarSpriteSolid(e_.Vga(), sx, sy + 1, MSpr(t) + 4, 7, D());
        ShowEffect(ex, ey, 0x31);
        Present();
        done = PlayEffect(ex, ey, 0x31);
        Present();
    }
    int dmg = Boost(static_cast<std::int16_t>(OrbLevel(pc_turn_) << 7));
    if (MI(t, 0x4F) < dmg) {
        dmg = static_cast<std::int16_t>(MI(t, 0x4F));
        SetMI(t, 0x4F, 0);
    } else {
        SetMI(t, 0x4F, MI(t, 0x4F) - dmg);
    }
    SceneWithPanelParty();
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    ShowNumber(x, y, 0x50, dmg);
}

// 0x0004B6D3 (50 플라즈마 올): 몬스터 모두에게 구슬 레벨 x 256 / 몬스터 수
void Battle::PSpellPlasmaAll() {
    Tint(6);
    ResetDac();
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = (MSpr(m)[0] >> 1) + MX(m) - 0x0B;
        ey[static_cast<std::size_t>(k)] = MSpr(m)[2] + MY(m) - 0xB4;
    }
    SceneWithPanelParty();
    SetEffFrame(0x31, 0);
    tick_ = 0;
    Sfx(0x10);
    do {
        do {
            for (int k = 0; k < n; ++k) {
                const int m = mon_alive_[static_cast<std::size_t>(k)];
                video::DrawPlanarSpriteSolid(e_.Vga(), MX(m), MY(m) + 1, MSpr(m) + 4, 7, D());
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x31);
            }
            Present();
            for (int k = 0; k < n; ++k) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x31);
            }
            Present();
        } while (tick_ == 0);
        tick_ = 0;
        SetEffFrame(0x31, EffFrame(0x31) + 1);
    } while (EffFrame(0x31) < EffCount(0x31));
    SceneWithPanelParty();
    const int total = OrbLevel(pc_turn_) << 8;
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int dmg = Boost(static_cast<std::int16_t>(total / std::max(1, n)));
        if (MI(m, 0x4F) < dmg) {
            dmg = static_cast<std::int16_t>(MI(m, 0x4F));
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        }
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        ShowNumber(x, y, 0x50, dmg);
    }
}


// 0x0004BACE (51 아그니 미라클): 다른 동료들의 공격력을 모아 대상에게 더한다 (5000 까지)
void Battle::PSpellAgniMiracle() {
    const int t = target_;
    if (P(t)[0x93E3] == 5) {
        return;
    }
    Sfx(0x10);
    SceneWithPanel();
    const int ty = PS(t, 0x932A);
    const int ex = PS(t, 0x9328) + (FrameSize(t, 0) >> 1) + 0x17;
    const int ey = FrameSize(t, 1) + ty - 0x19;
    SetEffFrame(0x0D, 0);
    RunTicks(0x0D, [&] {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (PS(i, 0x932A) == ty) {
                ShowEffect(ex, ey, 0x0D);
            }
        }
    });
    // 원본 그대로: 살아 있는 동료 수만큼 그리기 순서의 앞에서부터 센다
    int sum = 0;
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        if (i != t) {
            sum = static_cast<std::int16_t>(sum + PU(i, 0x9375));
        }
    }
    SetP16(t, 0x9375, sum + PU(t, 0x9375) < 5000 ? PU(t, 0x9375) + sum : 5000);
}

// 0x0004BDAC (52): 화면이 하얘진 뒤 52.VIS, 쓰러진 동료를 모두 되살려 체력 +500
void Battle::PSpellReviveAll() {
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    Sfx(8);
    PlayVisOverlay("52.VIS");
    SceneWithPanelParty();
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        int heal = 0;
        if (P(i)[0x93E3] == 5) {
            ItemEffect(9, i, 0);
            heal = 500;
            if (PU(i, 0x936D) < PU(i, 0x936B) + 500) {
                heal = PU(i, 0x936D) - PU(i, 0x936B);
                SetP16(i, 0x936B, PU(i, 0x936D));
            } else {
                SetP16(i, 0x936B, PU(i, 0x936B) + 500);
            }
        }
        if (heal != 0) {
            int x = 0, y = 0;
            PcNumberAt(i, x, y);
            ShowNumber(x, y, 0x50, heal);
        }
    }
}

// 0x0004BF89 (53 언큐리): 견디지 못한 몬스터의 마법력이 반으로
void Battle::PSpellUncurie() {
    const int t = target_;
    SceneWithPanelParty();
    SetEffFrame(0x30, 0);
    const int sx = MX(t);
    const int sy = MY(t);
    const int ex = sx + 0x1E + S16(M(t) + 0x89);
    const int ey = sy - 0x14 + S16(M(t) + 0x8B);
    for (bool done = false; !done;) {
        if (EffFrame(0x30) == 6) {
            Sfx(1);
            SceneShaded(2);
            video::DrawPlanarSpriteSolid(e_.Vga(), sx, sy, MSpr(t) + 4, 7, D());
            Present();
            SceneWithPanelParty();
        }
        done = PlayEffect(ex, ey, 0x30);
        Present();
    }
    const int cut = static_cast<std::int16_t>(MI(t, 0x73) >> 1);
    if (MonResist(t, 3) < Rand(10)) {
        SetMI(t, 0x73, MI(t, 0x73) - cut < 0 ? 0 : MI(t, 0x73) - cut);
    }
}

// 0x0004C225 (54 스피드업): 동료 하나의 민첩 + 구슬 레벨 x 16 (기본값 x 2 까지, 이미 빠르면 그대로)
void Battle::PSpellSpeedUpOne() {
    const int t = target_;
    if (P(t)[0x93E3] == 5) {
        return;
    }
    SceneWithPanelParty();
    const int ty = PS(t, 0x932A);
    int ex = 0, ey = 0;
    PcNumberAt(t, ex, ey);
    SetEffFrame(0x1E, 0);
    Sfx(0x15);
    RunTicks(0x1E, [&] {
        ShowEffect(ex, ey, 0x1E);
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            if (ty < PS(i, 0x932A)) {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
    });
    const int add = static_cast<std::int16_t>(OrbLevel(pc_turn_) * 0x10);
    if (PU(t, 0x937D) <= PI(t, 0x28)) {
        SetP16(t, 0x937D, PU(t, 0x937D) + add < PI(t, 0x28) * 2 ? PU(t, 0x937D) + add : PI(t, 0x28) * 2);
    }
}

// 0x0004C514 (55 스피드업 올): 살아 있는 동료 모두
void Battle::PSpellSpeedUpAll() {
    SceneWithPanel();
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        PcNumberAt(draw_order_[static_cast<std::size_t>(k)], ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x1E, 0);
    Sfx(0x15);
    RunTicks(0x1E, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (P(i)[0x93E3] != 5) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1E);
            }
        }
    });
    SceneWithPanelParty();
    const int add = OrbLevel(pc_turn_) * 0x10;
    for (int i = 0; i < n; ++i) {
        if (P(i)[0x93E3] != 5 && PU(i, 0x937D) <= PI(i, 0x28)) {
            SetP16(i, 0x937D, add + PU(i, 0x937D) < PI(i, 0x28) * 2 ? PU(i, 0x937D) + add : PI(i, 0x28) * 2);
        }
    }
}

// 0x0004C7D5 (56 메티스): 56A.VIS, 동료들에게 빛, 화면이 푸르고 붉어진 뒤 56B.VIS. 살아 있는 동료의 마법력 x 3 (기본값 x 2 까지)
void Battle::PSpellMetis() {
    SceneDeath(static_cast<int>(mon_.size()));
    Sfx(0x13);
    PlayVisOverlay("56A.VIS");
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) + 0x1B;
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + FrameSize(i, 1) - 10;
    }
    SceneDeath(static_cast<int>(mon_.size()));
    video::DrawPlanarSprite(e_.Vga(), 0x74, 0x5F, EffectSprite(0x138) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    SetEffFrame(0x21, 0);
    RunTicks(0x21, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (P(i)[0x93E3] == 1 || P(i)[0x93E3] == 3) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x21);
            }
        }
    });
    Tint(3);
    ResetDac();
    SceneDeath(static_cast<int>(mon_.size()));
    PlayVisOverlay("56B.VIS");
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const int add = PU(i, 0x9381) * 2;
        SetP16(i, 0x9381, add + PU(i, 0x9381) < PI(i, 0x2C) * 2 ? PU(i, 0x9381) + add : PI(i, 0x2C) * 2);
    }
}

// 0x0004CB24 (57 슬로우): 어두운 화면, 견디지 못한 몬스터의 민첩 - 구슬 레벨 x 16 (50 까지). 이미 느리면 0.
void Battle::PSpellSlow() {
    const int t = target_;
    SceneShaded(3);
    SetEffFrame(0x1D, 0);
    const int sx = MX(t);
    const int sy = MY(t);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    e_.SelectShade(3);
    Sfx(0x14);
    for (bool done = false; !done;) {
        if (EffFrame(0x1D) == 9) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), sx, sy, MSpr(t) + 4, e_.shade, D());
        }
        done = PlayEffect(x, y, 0x1D);
        Present();
    }
    e_.SelectShade(7);
    SceneDeath(static_cast<int>(mon_.size()));
    const int cut = static_cast<std::int16_t>(OrbLevel(pc_turn_) << 4);
    if (MI(t, 0x77) < MI(t, 0x18) || !(MonResist(t, 2) < Rand(10))) {
        SceneWithPanelParty();
        ShowNumber(x, y, 0x4C, 0);
        return;
    }
    SetMI(t, 0x77, MI(t, 0x77) - cut < 0x32 ? 0x32 : MI(t, 0x77) - cut);
}


// RunTicks 와 같되 두 틱마다 한 프레임
void Battle::RunTicksHalf(int set, const std::function<void()>& draw) {
    tick_ = 0;
    do {
        do {
            draw();
            Present();
        } while (tick_ < 2);
        tick_ = 0;
        SetEffFrame(set, EffFrame(set) + 1);
    } while (EffFrame(set) < EffCount(set));
}

// 0x0004CE5E (58 슬로우 올): 몬스터 모두에게 슬로우
void Battle::PSpellSlowAll() {
    SceneShaded(3);
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        MonNumberAt(mon_alive_[static_cast<std::size_t>(k)], x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)]);
    }
    e_.SelectShade(3);
    SetEffFrame(0x1D, 0);
    Sfx(0x14);
    RunTicks(0x1D, [&] {
        if (EffFrame(0x1D) == 9) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterShaded(mon_alive_[static_cast<std::size_t>(k)]);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x1D);
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    const int cut = static_cast<std::int16_t>(OrbLevel(pc_turn_) << 4);
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x77) < MI(m, 0x18) || !(MonResist(m, 2) < Rand(10))) {
            ShowNumber(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x4C, 0);
        } else {
            SetMI(m, 0x77, MI(m, 0x77) - cut < 0x32 ? 0x32 : MI(m, 0x77) - cut);
        }
    }
}

// 0x0004D26E (59 프로텍트): 동료 하나의 방어력 + 구슬 레벨 x 32 (기본값 x 2 까지)
void Battle::PSpellProtectOne() {
    const int t = target_;
    if (P(t)[0x93E3] == 5) {
        return;
    }
    Sfx(0x13);
    SceneWithPanel();
    const int ty = PS(t, 0x932A);
    int ex = 0, ey = 0;
    PcNumberAt(t, ex, ey);
    ex += 0x18;
    SetEffFrame(0x2F, 0);
    RunTicksHalf(0x2F, [&] {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (PS(i, 0x932A) == ty) {
                ShowEffect(ex, ey, 0x2F);
            }
        }
    });
    const int add = static_cast<std::int16_t>(OrbLevel(pc_turn_) * 0x20);
    SetP16(t, 0x9379, PU(t, 0x9379) + add < PI(t, 0x24) * 2 ? PU(t, 0x9379) + add : PI(t, 0x24) * 2);
}

// 0x0004D546 (60 프로텍트 올): 살아 있는 동료 모두
void Battle::PSpellProtectAll() {
    SceneWithPanel();
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        PcNumberAt(draw_order_[static_cast<std::size_t>(k)], ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)]);
        ex[static_cast<std::size_t>(k)] += 0x18;
    }
    SetEffFrame(0x2F, 0);
    Sfx(0x13);
    RunTicksHalf(0x2F, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (P(i)[0x93E3] != 5) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x2F);
            }
        }
    });
    SceneWithPanelParty();
    const int add = OrbLevel(pc_turn_) * 0x20;
    for (int i = 0; i < n; ++i) {
        if (P(i)[0x93E3] != 5) {
            SetP16(i, 0x9379, add + PU(i, 0x9379) < PI(i, 0x24) * 2 ? PU(i, 0x9379) + add : PI(i, 0x24) * 2);
        }
    }
}


// 0x0004D7F7 (61 노움): 61A.VIS, 몬스터마다 발밑에 구멍이 열리고 견디지 못하면 빠져 죽는다 (되살아나는 몬스터는 한 번 산다), 61B.VIS
void Battle::PSpellGnome() {
    const std::array<std::uint8_t, 5> victims = mon_alive_;
    const int n = mon_alive_n_;
    Tint(6);
    SceneWithPanel();
    ResetDac();
    PlayVisOverlay("61A.VIS");
    ShowBackground();
    ShadeBand();
    DrawPanelFixed();
    video::DrawPlanarSprite(e_.Vga(), 0xCB, 0x7D, EffectSprite(0xCD) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    SaveClip();
    for (int k = 0; k < n; ++k) {
        const int v = victims[static_cast<std::size_t>(k)];
        Sfx(0x12);
        const int half = MSpr(v)[0] >> 1;
        const int rmax = half + 5;
        const int cx = MX(v) + half;
        const int h = MSpr(v)[2];
        const int cy = MY(v) + h - 5;
        clip_[3] = cy;
        const auto monsters = [&] {
            for (int j = 0; j < mon_alive_n_; ++j) {
                DrawMonsterPlain(mon_alive_[static_cast<std::size_t>(j)]);
            }
        };
        for (int r = 10; r < rmax; ++r) {
            Ellipse(cx, cy, r, 0);
            monsters();
            Present();
        }
        if (MonResist(target_, 3) < Rand(10) && flag_ == 0) {
            for (int dy = 0; dy < h; dy += 2) {
                Ellipse(cx, cy, rmax, 0);
                for (int j = 0; j < mon_alive_n_; ++j) {
                    const int o = mon_alive_[static_cast<std::size_t>(j)];
                    if (o == v) {
                        DrawClipped(MX(o), MY(o) + dy, MSpr(o));
                    } else {
                        DrawMonsterPlain(o);
                    }
                }
                Present();
            }
            if (MI(v, 0) == 0) {
                SetMI(v, 0x4F, 0);
                SetMI(v, 0x10, 0);
                AliveMonsters();
            } else {
                SetMI(v, 0x4F, MI(v, 0x53));
                SetMI(v, 0x10, 1);
                SetMI(v, 0, 0);
            }
        }
        for (int r = rmax; 10 < r; --r) {
            Ellipse(cx, cy, r, 0);
            monsters();
            Present();
        }
    }
    RestoreClip();
    SceneWithPanel();
    PlayVisOverlay("61B.VIS");
}

// 0x0004DD2D (62 넵튠의 분노): 62A.VIS, 동료들에게 빛, 62B.VIS. 살아 있는 동료의 공격력을 두 배로 (기본값 x 2 까지)
void Battle::PSpellNeptune() {
    Tint(6);
    ResetDac();
    const int n = static_cast<int>(pc_.size());
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = PS(i, 0x9328) + 0x1B;
        ey[static_cast<std::size_t>(k)] = PS(i, 0x932A) + FrameSize(i, 1) - 10;
    }
    SceneDeath(static_cast<int>(mon_.size()));
    ResetDac();
    PlayVisOverlay("62A.VIS");
    SceneDeath(static_cast<int>(mon_.size()));
    video::DrawPlanarSprite(e_.Vga(), 0x76, 0x5D, EffectSprite(0x140) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    SetEffFrame(0x20, 0);
    Sfx(0x13);
    RunTicks(0x20, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (P(i)[0x93E3] == 1 || P(i)[0x93E3] == 3) {
                ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x20);
            }
        }
    });
    SceneDeath(static_cast<int>(mon_.size()));
    PlayVisOverlay("62B.VIS");
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const int add = PU(i, 0x9375);
        SetP16(i, 0x9375, add + PU(i, 0x9375) < PI(i, 0x20) * 2 ? PU(i, 0x9375) + add : PI(i, 0x20) * 2);
    }
}


// 0x0004E0AE (63 에어롤토스): 63A.VIS, 몬스터는 느려지고 동료는 빨라진다 (시전자 레벨 x 32, 400 까지 / 몬스터는 레벨 x 16, 50 까지), 63B.VIS
void Battle::PSpellAiroltoss() {
    SceneShaded(3);
    Present();
    PlayVisOverlay("63A.VIS");
    Tint(6);
    ResetDac();
    SceneShaded(3);
    video::DrawPlanarSprite(e_.Vga(), 0x53, 0x83, EffectSprite(0x3D) + 4, D());
    video::DrawPlanarSprite(e_.Vga(), 0x94, 0x74, EffectSprite(0x130) + 4, D());
    video::DrawPlanarSprite(e_.Vga(), 0xD7, 0x83, EffectSprite(0x131) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < mon_alive_n_; ++k) {
        MonNumberAt(mon_alive_[static_cast<std::size_t>(k)], x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x1D, 0);
    Sfx(0x14);
    RunTicks(0x1D, [&] {
        for (int k = 0; k < mon_alive_n_; ++k) {
            ShowEffect(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x1D);
        }
    });
    for (int k = 0; k < pc_alive_n_; ++k) {
        PcNumberAt(pc_alive_[static_cast<std::size_t>(k)], x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x1E, 0);
    Sfx(0x15);
    RunTicks(0x1E, [&] {
        for (int k = 0; k < pc_alive_n_; ++k) {
            ShowEffect(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x1E);
        }
    });
    SceneShaded(3);
    Present();
    PlayVisOverlay("63B.VIS");
    FillRect(0x10, 0x10, 0x140, 200, 0x50);
    Present();
    SceneWithPanelParty();
    const int level = P(pc_turn_)[0x938D];
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        const int add = level << 5;
        SetP16(i, 0x937D, add + PU(i, 0x937D) < 400 ? PU(i, 0x937D) + add : 400);
    }
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (MI(m, 0x18) <= MI(m, 0x77)) {
            const int cut = static_cast<std::int16_t>(level << 4);
            SetMI(m, 0x77, MI(m, 0x77) - cut < 0x32 ? 0x32 : MI(m, 0x77) - cut);
        }
    }
}


// 0x0004E69A (64 샤크라): 64A.VIS, 몬스터의 회피 -1, 동료의 일격값 +1 (10 까지), 64B.VIS
void Battle::PSpellShakra() {
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    PlayVisOverlay("64A.VIS");
    SceneWithPanelParty();
    DrawClipped(0x90, 0x57, EffectSprite(0x3E), true);
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < mon_alive_n_; ++k) {
        MonNumberAt(mon_alive_[static_cast<std::size_t>(k)], x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x1A, 0);
    Sfx(0x13);
    RunTicks(0x1A, [&] {
        for (int k = 0; k < mon_alive_n_; ++k) {
            ShowEffect(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x1A);
        }
    });
    SceneWithPanelParty();
    video::DrawPlanarSprite(e_.Vga(), 0x90, 0x57, EffectSprite(0x3E) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    const int n = static_cast<int>(pc_.size());
    for (int k = 0; k < n; ++k) {
        const int i = draw_order_[static_cast<std::size_t>(k)];
        x[static_cast<std::size_t>(k)] = PS(i, 0x9328) + 0x1B;
        y[static_cast<std::size_t>(k)] = PS(i, 0x932A) + FrameSize(i, 1) - 10;
    }
    SetEffFrame(0x2B, 0);
    RunTicks(0x2B, [&] {
        for (int k = 0; k < n; ++k) {
            const int i = draw_order_[static_cast<std::size_t>(k)];
            DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            if (P(i)[0x93E3] == 1 || P(i)[0x93E3] == 3) {
                ShowEffect(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x2B);
            }
        }
    });
    SceneWithPanelParty();
    PlayVisOverlay("64B.VIS");
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        if (M(m)[0x7C] != 0) {
            --M(m)[0x7C];
        }
    }
    SceneWithPanelParty();
    for (int k = 0; k < pc_alive_n_; ++k) {
        const int i = pc_alive_[static_cast<std::size_t>(k)];
        if (PU(i, 0x9389) < 10) {
            SetP16(i, 0x9389, PU(i, 0x9389) + 1);
        }
    }
}

// 0x0004EBB2 (65 코넬): 65.VIS, 보호막 5000 (몬스터의 공격을 대신 받는다)
void Battle::PSpellCornel() {
    Tint(6);
    ResetDac();
    Sfx(10);
    SceneWithPanel();
    video::DrawPlanarSprite(e_.Vga(), 0xEB, 0x55, EffectSprite(0x3C) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    SceneWithPanel();
    Sfx(10);
    PlayVisOverlay("65.VIS");
    shield_ = 5000;
}

// 0x0004EC8D (66 카엘): 66A·66C·66B.VIS, 몬스터마다 방어·마법·공격이 각각 견디지 못하면 반으로
void Battle::PSpellKael() {
    Tint(6);
    ResetDac();
    SceneWithPanel();
    PlayVisOverlay("66A.VIS");
    SceneWithPanel();
    video::DrawPlanarSprite(e_.Vga(), 0xEB, 0x55, EffectSprite(0x132) + 4, D());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0, 0x140, 0xE8, C(), D());
    Sfx(0x25);
    PlayVisOverlay("66C.VIS");
    SceneWithPanel();
    PlayVisOverlay("66B.VIS");
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        for (const int off : {0x6F, 0x73, 0x6B}) {
            if (MonResist(m, 4) < Rand(10)) {
                SetMI(m, off, static_cast<std::int16_t>(MI(m, off)) / 2);
            }
        }
    }
}


// 0x0004EFFD (67 타나토스): 어두운 화면에 67.VIS, 견디지 못한 몬스터는 남은 체력을 모두 잃는다
void Battle::PSpellThanatos() {
    Tint(6);
    ResetDac();
    SceneShaded(4);
    Sfx(0x12);
    PlayVisOverlay("67.VIS");
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        x[static_cast<std::size_t>(k)] = MX(mon_alive_[static_cast<std::size_t>(k)]);
        y[static_cast<std::size_t>(k)] = MY(mon_alive_[static_cast<std::size_t>(k)]);
    }
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int dmg = 0;
        if (MonResist(m, 3) < Rand(10) && flag_ == 0) {
            dmg = static_cast<std::int16_t>(MI(m, 0x4F));
            SetMI(m, 0x4F, 0);
        }
        ShowNumber(x[static_cast<std::size_t>(k)] + S16(M(m) + 0x89), y[static_cast<std::size_t>(k)] + S16(M(m) + 0x8B), 0x50, dmg);
    }
}

// 0x0004F231 (68 파이어스톰): 붉은 화면에 SSTAR5.VIS, 몬스터 모두에게 마법력 x 6 / 몬스터 수 (불 속성 +0x49: 1 이면 +1/5, 2 면 -1/5)
void Battle::PSpellFirestorm() {
    Tint(0);
    ResetDac();
    SceneShaded(2);
    Sfx(0x1B);
    PlayVisOverlay("SSTAR5.VIS");
    const int n = mon_alive_n_;
    const int base = PU(pc_turn_, 0x9381) * 6 / std::max(1, n);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int dmg = base;
        if (M(m)[0x49] == 1) {
            dmg = base + base / 5;
        } else if (M(m)[0x49] == 2) {
            dmg = base - base / 5;
        }
        dmg = Boost(dmg);
        if (dmg < MI(m, 0x4F)) {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        } else {
            dmg = MI(m, 0x4F);
            SetMI(m, 0x4F, 0);
        }
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        if (dmg != 0) {
            ShowNumber(x, y, 0x50, dmg);
        }
    }
}


// 0x0004F48E (69 바디 체크): 시전자가 몬스터에게 몸을 던지고, 몬스터가 흔들리며 체력의 반을 잃는다
void Battle::PSpellBodyCheck() {
    const int t = target_;
    const int c = pc_turn_;
    const int ly = MY(t) + S16(M(t) + 0x8B) - 10;
    Sfx(0x1A);
    SceneWithPanel();
    const auto party = [&](int cx, int cy) {
        for (std::size_t k = 0; k < pc_.size(); ++k) {
            const int i = draw_order_[k];
            if (i == c) {
                DrawPc(cx, cy < 0 ? PS(i, 0x932A) : cy, i);
            } else {
                DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
            }
        }
        Present();
    };
    party(0xAF, -1);
    e_.Delay(1);
    for (int x = 0xAF; 0 < x; x -= 0x14) {
        party(x, ly);
    }
    SceneWithPanelParty();
    int nx = 0, ny = 0;
    MonNumberAt(t, nx, ny);
    SetEffFrame(0, 0);
    Sfx(1);
    for (bool done = false; !done;) {
        done = PlayEffect(nx, ny, 0);
        Present();
    }
    SceneDeath(static_cast<int>(mon_.size()));
    const int sx = MX(t);
    for (int k = 0; k <= 0x14; ++k) {
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int o = mon_alive_[static_cast<std::size_t>(j)];
            if (o == t) {
                if (kShake[k] == -2) {
                    video::DrawPlanarSpriteSolid(e_.Vga(), sx + kShake[k], MY(o), MSpr(o) + 4, 0x50, D());
                } else {
                    video::DrawPlanarSprite(e_.Vga(), sx + kShake[k], MY(o), MSpr(o) + 4, D());
                }
            } else {
                DrawMonsterPlain(o);
            }
        }
        Present();
    }
    int dmg = MI(t, 0x4F) / 2;
    SceneWithPanelParty();
    if (dmg < 2) {
        dmg = MI(t, 0x4F);
        SetMI(t, 0x4F, 0);
    } else {
        SetMI(t, 0x4F, MI(t, 0x4F) - dmg);
    }
    if (dmg != 0) {
        ShowNumber(nx, ny, 0x50, dmg);
    }
}

// 0x0004F9EA (70 도발): 견디지 못한 몬스터의 방어·마법·공격이 반으로, 민첩은 50 으로
void Battle::PSpellProvoke() {
    const int t = target_;
    SceneWithPanelParty();
    const int ex = MSpr(t)[0] + MX(t);
    const int ey = (MSpr(t)[2] >> 1) + MY(t);
    Sfx(0x28);
    SetEffFrame(0x3B, 0);
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 0x3B);
        Present();
    }
    if (MonResist(t, 5) < Rand(10)) {
        SetMI(t, 0x6F, MI(t, 0x6F) / 2);
        SetMI(t, 0x73, MI(t, 0x73) / 2);
        SetMI(t, 0x6B, MI(t, 0x6B) / 2);
        if (MI(t, 0x18) <= MI(t, 0x77)) {
            SetMI(t, 0x77, 0x32);  // 원본은 민첩에서 민첩을 빼고 50 으로 맞춘다
        }
    }
}


// 땅이 흔들린다 (72 어스퀘이크): 51 장 동안 페이지를 넘기며 시작 주소를 0 과 0xB0 (두 줄) 사이로 번갈아 건다
void Battle::QuakeShake() {
    int shake = 0;
    for (int k = 0; k < 0x33; ++k) {
        shake ^= 0xB0;
        std::swap(e_.draw, e_.shown);
        e_.Vga().SetStartAddress(e_.ShownAt() + video::kVisibleOrigin + static_cast<std::uint32_t>(shake));
        e_.Clock().WaitRetrace();
        video::CopyRectWrapSource(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), C());
        e_.Delay(1);
    }
    e_.Vga().SetStartAddress(e_.ShownAt() + video::kVisibleOrigin);
}

// 0x0004FC43 (71 난도): 몬스터들이 왼쪽으로 밀려나며 베인다. 몬스터 모두에게 마법 피해
void Battle::PSpellNando() {
    SceneDeath(static_cast<int>(mon_.size()));
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = MX(m) + S16(M(m) + 0x89) + 100;
        ey[static_cast<std::size_t>(k)] = MY(m) + S16(M(m) + 0x8B);
    }
    SetEffFrame(0x38, 0);
    Sfx(0x18);
    RunTicks(0x38, [&] {
        const int f = EffFrame(0x38);  // 프레임 번호만큼 왼쪽으로
        for (int k = 0; k < n; ++k) {
            const int m = mon_alive_[static_cast<std::size_t>(k)];
            video::DrawPlanarSprite(e_.Vga(), MX(m) - f, MY(m), MSpr(m) + 4, D());
            ShowEffect(ex[static_cast<std::size_t>(k)] - f, ey[static_cast<std::size_t>(k)], 0x38);
        }
    });
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        const int dmg = static_cast<std::int16_t>(MemberMagicDamageAll(m));
        if (dmg != 0) {
            ShowNumber(x, y, 0x50, dmg);
        }
    }
}

// 0x0004FF5C (72 어스퀘이크): 어두운 화면이 흔들리고 몬스터 모두에게 마법력 x 4
void Battle::PSpellEarthquake() {
    ClearOffscreen();
    SceneShaded(4);
    Sfx(0x1B);
    QuakeShake();
    const int dmg0 = PU(pc_turn_, 0x9381) << 2;
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        int dmg = Boost(dmg0);
        if (MI(m, 0x4F) < dmg) {
            dmg = static_cast<std::uint16_t>(MI(m, 0x4F));
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - static_cast<std::int16_t>(dmg));
        }
        if (static_cast<std::int16_t>(dmg) != 0) {
            ShowNumber(x, y, 0x50, static_cast<std::int16_t>(dmg));
        }
    }
}


// 0x000501ED (73): 어두운 화면에 효과 0x32, 몬스터가 남은 체력의 반을 잃는다
void Battle::PSpellMist() {
    const int t = target_;
    SceneShaded(4);
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    SetEffFrame(0x32, 0);
    Sfx(0x0F);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 0x32);
        Present();
    }
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(4);
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    e_.SelectShade(7);
    const int dmg = static_cast<std::int16_t>(MI(t, 0x4F) >> 1);
    SetMI(t, 0x4F, MI(t, 0x4F) - dmg);
    SceneWithPanelParty();
    if (dmg != 0) {
        ShowNumber(x, y, 0x50, dmg);
    }
}

// 0x000504EF (74): 몬스터마다 할퀴는 효과 0x33, 몬스터 모두에게 마법 피해
void Battle::PSpellClaw() {
    SceneWithPanelParty();
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        MonNumberAt(mon_alive_[static_cast<std::size_t>(k)], x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x33, 0);
    e_.SelectShade(2);
    Sfx(0x16);
    RunTicks(0x33, [&] {
        if (EffFrame(0x33) == 2) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterShaded(mon_alive_[static_cast<std::size_t>(k)]);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(x[static_cast<std::size_t>(k)] + 10, y[static_cast<std::size_t>(k)] + 10, 0x33);
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ShowNumber(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x50,
                   static_cast<std::int16_t>(MemberMagicDamageAll(m)));
    }
}

// 0x00050829 (75): 어두운 화면에 거미줄, 몬스터의 민첩이 반으로 (50 까지)
void Battle::PSpellWeb() {
    const int t = target_;
    SceneShaded(4);
    const int ex = MX(t) + (MSpr(t)[0] >> 1) - 10;
    const int ey = (MSpr(t)[2] >> 1) + MY(t) - 0x14;
    SetEffFrame(0x34, 0);
    Sfx(0x11);
    for (bool done = false; !done;) {
        done = PlayEffect(ex, ey, 0x34);
        Present();
    }
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(4);
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterShaded(t); });
    e_.SelectShade(7);
    const int cut = static_cast<std::int16_t>(MI(t, 0x77) >> 1);
    SetMI(t, 0x77, MI(t, 0x77) - cut < 0x32 ? 0x32 : MI(t, 0x77) - cut);
}

// 0x00050B23 (76 열풍): 붉은 화면에 76.VIS, 몬스터 모두에게 마법력 x 5 / 몬스터 수
void Battle::PSpellHotWind() {
    SceneShaded(2);
    Sfx(0x1B);
    PlayVisOverlay("76.VIS");
    const int n = mon_alive_n_;
    const int each = PU(pc_turn_, 0x9381) * 5 / std::max(1, n);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        int dmg = Boost(each);
        if (MI(m, 0x4F) < dmg) {
            dmg = MI(m, 0x4F);
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        }
        if (dmg != 0) {
            ShowNumber(x, y, 0x50, dmg);
        }
    }
}

// 0x00050D11 (77 난타): 몬스터가 밀려나며 연달아 맞는다. 몬스터 하나에게 마법 피해
void Battle::PSpellBarrage() {
    const int t = target_;
    FillRectOn(0, 0, 0x160, 0xE8, 0, D());
    SceneDeath(static_cast<int>(mon_.size()));
    int x = 0, y = 0;
    MonNumberAt(t, x, y);
    SetEffFrame(0x39, 0);
    Sfx(0x18);
    RunTicks(0x39, [&] {
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int o = mon_alive_[static_cast<std::size_t>(j)];
            if (o == t) {
                video::DrawPlanarSprite(e_.Vga(), MX(o) - EffFrame(0x39) / 2, MY(o), MSpr(o) + 4, D());
            } else {
                DrawMonsterPlain(o);
            }
        }
        ShowEffect(x, y, 0x39);
    });
    SceneDeath(static_cast<int>(mon_.size()));
    BlinkMonster(t, 11, [&](int k) { k % 4 == 0 ? DrawMonsterPlain(t) : DrawMonsterSolid(t, 7); });
    const int dmg = static_cast<std::int16_t>(MemberMagicDamage(t));
    SceneWithPanelParty();
    if (dmg != 0) {
        ShowNumber(x, y, 0x50, dmg);
    }
}


// 몬스터 모두에게 마법력 x 4 / 몬스터 수 (바람 속성 +0x4B: 1 이면 +1/5, 2 면 -1/5) (0x00051117 / 0x00051390)
void Battle::WindDamageAll() {
    const int n = mon_alive_n_;
    const int base = (PU(pc_turn_, 0x9381) << 2) / std::max(1, n);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        int dmg = base;
        if (M(m)[0x4B] == 1) {
            dmg = base + base / 5;
        } else if (M(m)[0x4B] == 2) {
            dmg = base - base / 5;
        }
        dmg = Boost(dmg);
        if (dmg < MI(m, 0x4F)) {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        } else {
            dmg = MI(m, 0x4F);
            SetMI(m, 0x4F, 0);
        }
        int x = 0, y = 0;
        MonNumberAt(m, x, y);
        if (dmg != 0) {
            ShowNumber(x, y, 0x50, dmg);
        }
    }
}

// 0x00051117 (78): 화면이 하얘진 뒤 MAC-W04.VIS, 바람 피해
void Battle::PSpellMacW04() {
    Tint(6);
    ResetDac();
    SceneWithPanelParty();
    Sfx(0x1C);
    PlayVisOverlay("MAC-W04.VIS");
    WindDamageAll();
}

// 0x00051390 (80): 몬스터마다 그 자리에 NW-KKF3.VIS, 바람 피해
void Battle::PSpellLaughter() {
    SceneWithPanelParty();
    for (int k = 0; k < mon_alive_n_; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int vx = MX(m) - 0x24 + S16(M(m) + 0x89);
        const int vy = MY(m) - 0x74 + S16(M(m) + 0x8B);
        // 원본은 자르기 사각형 (0x000630BF) 밖이면 건너뛴다
        if (vy + 200 < clip_[1] || vx >= clip_[2] || vy >= clip_[3] || vx + 0x140 < clip_[0]) {
            continue;
        }
        Sfx(0x24);
        PlayVisOverlay("NW-KKF3.VIS", false, vx, vy);
    }
    WindDamageAll();
}

// 0x00051690 (81, 되살아남 표시 +0x18 = 1) / 0x000517A9 (82, 되치기 +0x1C = 마법력 x 4): 동료 하나에 효과 7
void Battle::AllyMark(int off, int value) {
    const int t = target_;
    SceneWithPanelParty();
    int x = 0, y = 0;
    PcNumberAt(t, x, y);
    SetEffFrame(7, 0);
    Sfx(0x10);
    RunTicks(7, [&] { ShowEffect(x - 5, y, 7); });
    SetPI(t, off, value);
}


// 0x000518DD (83 메가 포이즌): 몬스터 모두를 독 기운이 감싸고, 견디지 못하면 독 (공격·방어 반).
// 원본은 마법 피해를 계산해 체력을 깎지만 숫자는 보이지 않는다.
void Battle::PSpellMegaPoison() {
    SceneWithPanelParty();
    const int n = mon_alive_n_;
    std::array<int, 5> ex{}, ey{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        ex[static_cast<std::size_t>(k)] = MX(m) + (MSpr(m)[0] >> 1);
        ey[static_cast<std::size_t>(k)] = MY(m) - 10 + S16(M(m) + 0x8B);
    }
    e_.SelectShade(1);
    SetEffFrame(0x1C, 0);
    Sfx(0x11);
    RunTicks(0x1C, [&] {
        if (9 < EffFrame(0x1C)) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterShaded(mon_alive_[static_cast<std::size_t>(k)]);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(ex[static_cast<std::size_t>(k)], ey[static_cast<std::size_t>(k)], 0x1C);
        }
    });
    for (int f = 0; f <= 11; ++f) {
        for (int k = 0; k < n; ++k) {
            const int m = mon_alive_[static_cast<std::size_t>(k)];
            f % 4 == 0 ? DrawMonsterPlain(m) : DrawMonsterShaded(m);
        }
        Present();
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        MemberMagicDamage(m);
        if (MI(m, 0x10) == 1 && MI(m, 0x4F) != 0 && MonResist(m, 5) < Rand(10)) {
            SetMI(m, 0x10, 3);
            SetMI(m, 0x6B, MI(m, 0x6B) / 2);
            SetMI(m, 0x6F, MI(m, 0x6F) / 2);
        }
    }
}

// 0x00051D17 (84 불꽃 발톱): 몬스터마다 효과 0x35, 몬스터 모두에게 마법 피해
void Battle::PSpellFireClaw() {
    SceneWithPanelParty();
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        MonNumberAt(mon_alive_[static_cast<std::size_t>(k)], x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)]);
    }
    SetEffFrame(0x35, 0);
    e_.SelectShade(2);
    Sfx(0x22);
    RunTicks(0x35, [&] {
        if (EffFrame(0x35) == 2) {
            for (int k = 0; k < n; ++k) {
                DrawMonsterShaded(mon_alive_[static_cast<std::size_t>(k)]);
            }
        }
        for (int k = 0; k < n; ++k) {
            ShowEffect(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x35);
        }
    });
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int dmg = static_cast<std::int16_t>(MemberMagicDamageAll(mon_alive_[static_cast<std::size_t>(k)]));
        if (dmg != 0) {
            ShowNumber(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 0x50, dmg);
        }
    }
}

// 0x00052047 (85 블랙홀): 바닥에 검은 구멍 둘이 열리고 몬스터가 빠진다 (되살아나는 몬스터는 한 번 산다)
void Battle::PSpellBlackHole() {
    const std::array<std::uint8_t, 5> victims = mon_alive_;
    const int n = mon_alive_n_;
    const int rmax = 0x6E;
    SceneWithPanel();
    SceneDeath(static_cast<int>(mon_.size()));
    Sfx(0x12);
    const auto frame = [&](int r, int sinking, int dy) {
        Ellipse(0x5A, 0xBE, r, 0);
        Ellipse(0x3C, 0xA0, r, 0);
        for (int j = 0; j < mon_alive_n_; ++j) {
            const int o = mon_alive_[static_cast<std::size_t>(j)];
            if (o == sinking) {
                DrawClipped(MX(o), MY(o) + dy, MSpr(o));
            } else {
                DrawMonsterPlain(o);
            }
        }
        Present();
    };
    for (int r = 10; r < rmax; r += 4) {
        frame(r, -1, 0);
    }
    SceneDeath(static_cast<int>(mon_.size()));
    SaveClip();
    for (int k = 0; k < n; ++k) {
        const int v = victims[static_cast<std::size_t>(k)];
        const int h = MSpr(v)[2];
        clip_[3] = MY(v) + h - 5;
        // 원본 그대로: 난수가 저항 레벨 이하이거나 보스 전투면 빠진다
        if (!(MonResist(target_, 5) < Rand(10)) || flag_ != 0) {
            for (int dy = 0; dy < h; dy += 3) {
                frame(rmax, v, dy);
            }
            if (MI(v, 0) == 0) {
                SetMI(v, 0x4F, 0);
                SetMI(v, 0x10, 0);
                AliveMonsters();
            } else {
                SetMI(v, 0x4F, MI(v, 0x53));
                SetMI(v, 0x10, 1);
                SetMI(v, 0, 0);
            }
        }
    }
    RestoreClip();
    for (int r = rmax; 10 < r; r -= 4) {
        frame(r, -1, 0);
    }
}

// 0x000524D2 (86 아넬라이커): 좌우를 뒤집은 86.VIS 위로 몬스터 모양이 어둡게 깔리고, 몬스터의 체력이 모두 1 이 된다
void Battle::PSpellAnelaiker() {
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    std::array<const std::uint8_t*, 5> spr{};
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        x[static_cast<std::size_t>(k)] = MX(m);
        y[static_cast<std::size_t>(k)] = MY(m);
        spr[static_cast<std::size_t>(k)] = MSpr(m) + 4;
    }
    FillRectOn(0x10, 0, 0x140, 0x10, 0, e_.ShownAt());
    FillRectOn(0x10, 0xD8, 0x140, 0x10, 0, e_.ShownAt());
    FillRectOn(0x10, 0, 0x140, 0xE8, 0, D());
    video::CopyRectWrapDest(e_.Vga(), 0, 0, 0x15C, 0xE8, C(), D());
    SceneDeath(static_cast<int>(mon_.size()));
    e_.SelectShade(3);
    auto file = e_.Data().Read(".\\GRP\\86.VIS");
    auto vis = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
    Sfx(0x1D);
    if (vis) {
        std::vector<std::uint8_t> screen(formats::Vis::kScreenBytes, 0xFF);
        for (int k = 0; k < vis->FrameCount() - 1 && vis->NextFrame(screen.data()); ++k) {
            BlitMirrored(0, 0, screen.data());
            for (int j = 0; j < n; ++j) {
                video::ShadePlanarSprite(e_.Vga(), x[static_cast<std::size_t>(j)], y[static_cast<std::size_t>(j)],
                                         spr[static_cast<std::size_t>(j)], e_.shade, D());
            }
            Present();
            e_.Delay(1);
        }
    } else {
        SDL_Log("battle: 86.VIS missing or broken");
    }
    e_.SelectShade(7);
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        const int m = mon_alive_[static_cast<std::size_t>(k)];
        const int lost = static_cast<std::int16_t>(MI(m, 0x4F) - 1);
        SetMI(m, 0x4F, 1);
        if (lost != 0) {
            ShowNumber(x[static_cast<std::size_t>(k)] + S16(M(m) + 0x89), y[static_cast<std::size_t>(k)] + S16(M(m) + 0x8B), 0x50, lost);
        }
    }
}

}  // namespace protocoss::game

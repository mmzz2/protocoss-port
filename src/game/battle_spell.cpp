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

// 0x0002D858: VIS 를 전투 화면 위에 덧그린다 (0xFF 는 투명, 프레임마다 1틱)
void Battle::PlayVisOverlay(const char* name) {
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
        for (int y = 0; y < 200; ++y) {
            for (int x = 0; x < 320; ++x) {
                const std::uint8_t v = screen[static_cast<std::size_t>(y * 320 + x)];
                if (v != 0xFF) {
                    vga.At(D() + static_cast<std::uint32_t>((16 + y) * 88 + ((16 + x) >> 2)), (16 + x) & 3) = v;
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
    PlayVisOverlay("38.VIS");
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
    PlayVisOverlay("39.VIS");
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

// ---------------------------------------------------------------------------
// 동료 마법 (0x00071DF4)

void Battle::PartySpell(int n) {
    switch (n) {
        default: break;
    }
    SDL_Log("battle: party spell %d effect is not implemented yet", n);
}

}  // namespace protocoss::game

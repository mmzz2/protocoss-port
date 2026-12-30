// 전투 소환수 (PROTOCOS.EXE 0x0002D952 ~ 0x0002FB8F 부근). battle.h 참고.
//
// 마법 명령의 아래 키로 소환 목록을 연다. 고른 소환수가 기운 (레벨 x 10) 을 쓰고 나와 VIS 연출과 함께 몬스터를 친다.
// 소환수 기록은 저장 파일에 있는 원본 메모리 (0x00080AFC, 7 x 0x2E) 를 그대로 읽고 쓴다.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>

#include "core/video/vga.h"
#include "game/battle.h"
#include "game/engine.h"
#include "game/game_state.h"
#include "game/script_vm.h"

namespace protocoss::game {

std::uint8_t& Battle::SB(int k, int off) { return state_.Mem8(0x80AFC + static_cast<std::uint32_t>(k * 0x2E + off)); }
int Battle::SB16(int k, int off) const { return state_.Mem16(0x80AFC + static_cast<std::uint32_t>(k * 0x2E + off)); }
void Battle::SetSB16(int k, int off, int v) {
    state_.SetMem16(0x80AFC + static_cast<std::uint32_t>(k * 0x2E + off), static_cast<std::uint16_t>(v));
}

std::string Battle::SummonText(int k, int off) const {
    std::string s;
    for (int i = 0; i < 0x14; ++i) {
        const std::uint8_t c = state_.Mem8(0x80AFC + static_cast<std::uint32_t>(k * 0x2E + off + i));
        if (c == 0) {
            break;
        }
        s.push_back(static_cast<char>(c));
    }
    return s;
}

// 0x0002CB5F(16, 16, 320, 200, 깨끗한 <- 보이는) + 0x00064E1E: 연출의 마지막 장면을 바탕으로 남긴다
void Battle::KeepShown() {
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), e_.ShownAt());
    video::CopyRectWrapSource(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), C());
}

// 0x0002DAA3: 소환 목록. 가진 소환수 그림을 어둡게 늘어놓고 고른 것만 밝게 (기운이 모자라면 색표 6), 이름과 드는 기운.
void Battle::DrawSummons() {
    if (!extra_) {
        return;
    }
    e_.SelectShade(4);
    for (int k = 0; k < summon_count_; ++k) {
        const int s = summon_list_[static_cast<std::size_t>(k)];
        if (static_cast<std::size_t>(s) < extra_->Count()) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), (k % 7) * 0x19 + 0x80, 0x23, extra_->Item(static_cast<std::size_t>(s)), e_.shade,
                                            D());
        }
    }
    e_.SelectShade(6);
    const int s = summon_list_[static_cast<std::size_t>(summon_sel_)];
    const int x = (summon_sel_ % 7) * 0x19 + 0x80;
    const int cost = SB(s, 0x24) * 10;
    std::uint8_t color = 0xD3;
    if (static_cast<std::size_t>(s) < extra_->Count()) {
        const std::uint8_t* spr = extra_->Item(static_cast<std::size_t>(s));
        if (SB16(s, 0x26) < cost) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), x, 0x23, spr, e_.shade, D());
            color = 7;
        } else {
            video::DrawPlanarSprite(e_.Vga(), x, 0x23, spr, D());
        }
    }
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%3d", cost);
    e_.DrawTextShadow(0x10A, 0x4C, buf, color, D());
    e_.DrawTextShadow(0x80, 0x4C, SummonText(s, 1), color, D());
    e_.SelectShade(7);
}

// 0x0002F8A3: 소환 명령. 쓰면 true.
bool Battle::Summon() {
    int key = Key();
    BuildSummons();
    if (summon_count_ == 0) {
        MenuAniForward(0x1B, 0x0D);
        return false;
    }
    menu_mode_ = 4;
    summon_sel_ = 0;
    Sfx(0);
    if (key == 0) {
        MenuAniForward(0x1B, 0x0B);
    }
    // 0x0002D9B0: 소환수 그림을 읽는다 (0x30 바이트 오프셋 표 + 그림)
    auto file = e_.Data().Read(".\\GRP\\EXTRA.SPR");
    extra_ = file ? formats::ImageBank::FromSet(std::move(*file)) : std::nullopt;
    if (!extra_) {
        SDL_Log("battle: EXTRA.SPR missing or broken");
    }
    SceneList();
    DrawSummons();
    Present();
    while (true) {
        bool open = true;
        if (key == 0x01) {
            extra_.reset();
            Sfx(5);
            MenuAniBack(0x1B, 0x0C);
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            const int s = summon_list_[static_cast<std::size_t>(summon_sel_)];
            if (SB16(s, 0x26) < SB(s, 0x24) * 10) {
                Sfx(0x0E);
            } else if (!SummonTarget(s)) {
                menu_mode_ = 4;
                SceneList();
            } else {
                extra_.reset();
                SummonBanner(s);
                SummonEffect(s);
                SummonDamage(s);
                MonsterDeaths(2);
                SummonSpend(s);
                return true;
            }
        } else if (key == 0x4B) {
            if (summon_sel_ != 0) {
                Sfx(0);
                --summon_sel_;
            }
        } else if (key == 0x4D) {
            if (summon_sel_ < summon_count_ - 1) {
                Sfx(0);
                ++summon_sel_;
            }
        }
        if (open) {
            DrawGauges();
            DrawSummons();
            Present();
            mon_turn_ = ReadyMonster();
        }
        MonsterTurn();
        if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
            extra_.reset();
            PanelDown();
            return true;
        }
        UpdateBars();
        key = Key();
    }
}

// 0x0002DC9A: 대상 고르기. 모두에게 쓰는 소환수 (+0x25) 는 고르지 않는다. 쓰면 true.
bool Battle::SummonTarget(int k) {
    int key = Key();
    if (SB16(k, 0x26) < SB(k, 0x24) * 10) {
        Sfx(0x0E);
        return false;
    }
    Sfx(0);
    menu_mode_ = 9;
    CopyBackground();  // 0x0005DB90
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    if (SB(k, 0x25) != 0) {
        PanelDown();
        return true;
    }
    int sel = FirstTarget();
    SetI32(MenuAni(1) + 2, 0);
    while (true) {
        const int m = mon_alive_[static_cast<std::size_t>(sel)];
        const int x = S16(M(m) + 0x24) + S16(M(m) + 0x89);
        const int y = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
        e_.DrawTextShadow(x - 10, y - 0x11, RecordName(M(m) + 0x34), 0x50, D());
        PlayMenuAni(x, y, 1);
        DrawGauges();
        Present();
        if (key == 0x01) {
            Sfx(5);
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            target_ = m;
            Sfx(0);
            PanelDown();
            return true;
        }
        if (key == 0x48 || key == 0x4B) {
            Sfx(0);
            if (--sel < 0) {
                sel = mon_alive_n_ - 1;
            }
        } else if (key == 0x4D || key == 0x50) {
            Sfx(0);
            if (++sel >= mon_alive_n_) {
                sel = 0;
            }
        }
        mon_turn_ = ReadyMonster();
        MonsterTurn();
        if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
            PanelDown();
            return true;
        }
        UpdateBars();
        if (sel >= mon_alive_n_) {
            sel = 0;  // 몬스터가 쓰러져 목록이 줄었다
        }
        key = Key();
    }
}

// 0x0002EC30: 소환수의 기술 이름 (+0x16) 을 판에 띄운다
void Battle::SummonBanner(int k) {
    SceneWithPanel();
    video::DrawPlanarSprite(e_.Vga(), 100, 0x3C, MenuSprite(0x4E) + 4, D());
    const std::string name = SummonText(k, 0x16);
    e_.DrawTextShadow(0xAE - static_cast<int>(name.size() >> 1) * 8, 0x44, name, 0x50, D());
    Present();
    e_.Delay(2);
}

// 0x0002E77B: 대상 몬스터마다 그 자리에 VIS (소환수마다 위치와 효과음이 다르다. 6 은 한 번만)
void Battle::SummonVisAt(const std::string& name, int k) {
    const int n = SB(k, 0x25) != 0 ? mon_alive_n_ : 1;
    // 원본: 대상 수가 살아 있는 수와 같으면 살아 있는 목록, 아니면 고른 대상. 예전 포트는 "한 마리면 고른
    // 대상"으로 옮겨, 모두 대상 소환에서 적이 하나 남으면 고르지 않은 대상(엉뚱한 번호)에 연출을 그렸다.
    std::array<std::uint8_t, 5> list = mon_alive_;
    if (n != mon_alive_n_) {
        list[0] = static_cast<std::uint8_t>(target_);
    }
    for (int t = 0; t < n; ++t) {
        const int m = list[static_cast<std::size_t>(t)];
        const std::uint8_t* spr = mon_[static_cast<std::size_t>(m)].sprite;
        const int mx = S16(M(m) + 0x24);
        const int my = S16(M(m) + 0x26);
        int x = 0, y = 0;
        switch (k) {
            case 0:
                x = mx - 0x51 + (spr[0] >> 1);
                y = my - 0x77 + spr[2];
                Sfx(0x2A);
                break;
            case 2:
                x = mx - 0x24 + S16(M(m) + 0x89);
                y = my - 0x42 + S16(M(m) + 0x8B);
                break;
            case 3:
                x = mx - 0x24 + S16(M(m) + 0x89);
                y = my - 0x74 + S16(M(m) + 0x8B);
                Sfx(0x24);
                break;
            case 4:
                x = mx - 0x51 + (spr[0] >> 1);
                y = my - 0x79 + spr[2];
                Sfx(0x1B);
                break;
            case 5:
                y = my + S16(M(m) + 0x8B) - 10;
                Sfx(0x1C);
                break;
            case 6:
                t = n;  // 한 번만
                Sfx(0x30);
                break;
            default:
                break;
        }
        // 원본은 자르기 사각형 (0x000630BF) 밖이면 건너뛴다
        if (y + 200 < clip_[1] || x >= clip_[2] || y >= clip_[3] || x + 0x140 < clip_[0]) {
            continue;
        }
        PlayVisOverlay(name.c_str(), false, x, y);
    }
}

// 0x0002EB4B: 소환수 1 의 그림 (효과 그림 0x12F) 이 (x, y) 에서 (dx, dy) 씩 화면 밖까지 날아간다
void Battle::SummonFly(int x, int y, int dx, int dy) {
    const std::uint8_t* spr = EffectSprite(0x12F);
    SceneWithPanel();
    DrawClipped(x, y, spr, true);
    Present();
    while (true) {
        x += dx;
        y += dy;
        if (x < 0 || 0x140 < x || y < 0 || 200 < y) {
            break;
        }
        DrawClipped(x, y, spr, true);
        Present();
    }
    SceneWithPanel();
    Present();
    e_.Delay(2);
}

// 0x0002ECFA: 대상 몬스터마다 효과 (레벨별 세트 0x33·0x37·0x36·0x33·0x37, 레벨 1 은 (10, 10) 어긋나게)
void Battle::SummonStrike(int k) {
    static constexpr int kSet[5] = {0x33, 0x37, 0x36, 0x33, 0x37};
    static constexpr int kShift[5][2] = {{10, 10}, {0, 0}, {0, 0}, {0, 0}, {0, 0}};
    const int level = std::clamp(static_cast<int>(SB(k, 0x24)), 1, 5) - 1;
    const int set = kSet[level];
    const int n = SB(k, 0x25) != 0 ? mon_alive_n_ : 1;
    std::array<int, 5> x{}, y{};
    for (int t = 0; t < n; ++t) {
        const int m = n == mon_alive_n_ ? mon_alive_[static_cast<std::size_t>(t)] : target_;  // 원본 0x0002ECFA
        x[static_cast<std::size_t>(t)] = S16(M(m) + 0x24) + S16(M(m) + 0x89) + kShift[level][0];
        y[static_cast<std::size_t>(t)] = S16(M(m) + 0x26) + S16(M(m) + 0x8B) + kShift[level][1];
    }
    SceneWithPanel();
    e_.SelectShade(2);
    SetEffFrame(set, 0);
    Sfx(0x22);
    RunTicks(set, [&] {
        for (int t = 0; t < n; ++t) {
            ShowEffect(x[static_cast<std::size_t>(t)], y[static_cast<std::size_t>(t)], set);
        }
    });
    e_.SelectShade(7);
}

// 0x00071C7B 표: 소환수마다 연출
void Battle::SummonEffect(int k) {
    const int level = SB(k, 0x24);
    char name[32];
    const auto open = [&](const char* vis, int sfx) {
        SceneWithPanel();
        Sfx(sfx);
        PlayVisOverlay(vis);
        KeepShown();
    };
    switch (k) {
        case 0:  // 0x0002F117 메딜
            open(level < 4 ? "SB0-1.VIS" : "SB0-2.VIS", 0x29);
            std::snprintf(name, sizeof(name), "MEDIL%02d.VIS", level);
            SummonVisAt(name, 0);
            break;
        case 1:  // 0x0002F1F0: 날아가며 벤다 (레벨마다 길이 다르다)
            Sfx(0x1A);
            if (level == 2 || level == 3 || level == 5) {
                SummonFly(0xDC, 100, 0, -0x32);
                Sfx(0x1A);
                if (level == 3) {
                    SummonFly(0xFA, 0, -0x3C, 0x28);
                } else {
                    SummonFly(0x32, 0, 0, 0x32);
                }
            } else {
                SummonFly(0xDC, 100, -0x3C, 0);
            }
            SummonStrike(1);
            MonsterHit(1);
            break;
        case 2:  // 0x0002F3ED 아키라
            std::snprintf(name, sizeof(name), "AKIRA%d.VIS", level);
            open(name, 0x2B);
            Sfx(0x18);
            std::snprintf(name, sizeof(name), "AKIRAF%d.VIS", level);
            SummonVisAt(name, 2);
            MonsterHit(2);
            break;
        case 3: {  // 0x0002F4C6
            std::snprintf(name, sizeof(name), "NW-KK%d.VIS", level);
            open(name, 0x2D);
            const std::uint8_t all = SB(3, 0x25);
            if (3 < level) {
                SB(3, 0x25) = 0;  // 레벨 4 부터는 먼저 대상 하나에 NW-KKF6
                SummonVisAt("NW-KKF6.VIS", 3);
            }
            SB(3, 0x25) = all;
            std::snprintf(name, sizeof(name), "NW-KKF%d.VIS", level);
            SummonVisAt(name, 3);
            MonsterHit(3);
            break;
        }
        case 4:  // 0x0002F5C1
            open("SB4.VIS", 0x2F);
            std::snprintf(name, sizeof(name), "SSTAR%d.VIS", level);
            if (level < 4) {
                SummonVisAt(name, 4);
            } else {
                Sfx(0x1B);
                SceneWithPanel();
                PlayVisOverlay(name);
            }
            break;
        case 5:  // 0x0002F6B7
            open("SB5.VIS", 0x2C);
            std::snprintf(name, sizeof(name), "MAC-W%02d.VIS", level);
            if (level < 4) {
                Tint(6);
                ResetDac();
                SummonVisAt(name, 5);
            } else {
                Sfx(0x1C);
                Tint(1);
                ResetDac();
                SceneWithPanel();
                PlayVisOverlay(name);
            }
            MonsterHit(5);
            break;
        case 6:  // 0x0002F7DC
            open("SB6.VIS", 0x2E);
            std::snprintf(name, sizeof(name), "CALEETO%d.VIS", level);
            SummonVisAt(name, 6);
            MonsterHit(6);
            break;
        default:
            break;
    }
}

// 0x0002E538: 힘 (+0x2C) x 레벨별 배수 (1: 2, 2: 3, 3: 4, 4: 8 / 몬스터 수, 5: 10 / 몬스터 수).
// 0x0002E102: 소환수 속성 (+0x23) 이 몬스터의 약점이면 +1/5, 내성이면 1/5.
void Battle::SummonDamage(int k) {
    const int power = SB16(k, 0x2C);
    const int alive = std::max(1, mon_alive_n_);
    int base = 0;
    switch (SB(k, 0x24)) {
        case 1: base = power * 2; break;
        case 2: base = power * 3; break;
        case 3: base = power << 2; break;
        case 4: base = (power << 3) / alive; break;
        case 5: base = power * 10 / alive; break;
        default: break;
    }
    const int n = SB(k, 0x25) != 0 ? mon_alive_n_ : 1;
    // 원본(0x0002E538): 모두 대상(+0x25)이 아닐 때만 고른 대상. 예전 포트는 "한 마리면 고른 대상"으로 옮겨,
    // 모두 대상 소환(화룡 레벨 4·5 등)에서 적이 하나 남으면 고르지 않은 대상(엉뚱한 번호)에 피해를 줘
    // 피해가 0 이 되고 빗나감 표시도 화면 밖에 그렸다.
    std::array<std::uint8_t, 5> list = mon_alive_;
    if (SB(k, 0x25) == 0) {
        list[0] = static_cast<std::uint8_t>(target_);
    }
    SceneWithPanelParty();
    for (int t = 0; t < n; ++t) {
        const int m = list[static_cast<std::size_t>(t)];
        int dmg = base;
        const int element = SB(k, 0x23);
        if (element != 0) {
            const int r = M(m)[0x48 + element];
            if (r == 1) {
                dmg += dmg / 5;
            } else if (r == 2) {
                dmg /= 5;
            }
        }
        dmg = Boost(dmg);
        if (MI(m, 0x4F) < dmg) {
            dmg = MI(m, 0x4F);
            SetMI(m, 0x4F, 0);
        } else {
            SetMI(m, 0x4F, MI(m, 0x4F) - dmg);
        }
        ShowNumber(S16(M(m) + 0x24) + S16(M(m) + 0x89), S16(M(m) + 0x26) + S16(M(m) + 0x8B), 0x50, dmg);
    }
}

// 0x0002E030: 기운을 레벨 x 10 만큼 쓰고, 다음 레벨까지 남은 값 (+0x2A) 이 다 되면 레벨이 오른다 (5 까지, 기운은 그대로)
void Battle::SummonSpend(int k) {
    const int cost = SB(k, 0x24) * 10;
    if (!e_.CheatOn(Cheat::kInfiniteMp)) {  // 치트: 마력 무한이면 소환수 기운도 줄지 않는다
        SetSB16(k, 0x26, cost < SB16(k, 0x26) ? SB16(k, 0x26) - cost : 0);
    }
    const int grow = cost * (e_.CheatOn(Cheat::kOrbExp) ? 16 : 1);  // 치트: 소환수 경험치 16배
    if (grow < SB16(k, 0x2A)) {
        SetSB16(k, 0x2A, SB16(k, 0x2A) - grow);
        return;
    }
    const int level = std::min(SB(k, 0x24) + 1, 5);
    const int energy = SB16(k, 0x26);
    GainSummon(e_, state_, k, level);
    SetSB16(k, 0x26, energy);
}

}  // namespace protocoss::game

// 전투 차례: 게이지, 몬스터 행동, 동료 명령과 공격 (PROTOCOS.EXE 0x00058C00 ~ 0x000649BA 부근). battle.h 참고.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "core/video/vga.h"
#include "game/battle.h"
#include "game/engine.h"
#include "game/game_state.h"

namespace protocoss::game {

namespace {

// 게이지 속도 보정 (0x000721C1): 살아 있는 몬스터 + 동료 수마다. [10] 은 원본이 표 다음 값(0x000721E9 의 앞 4바이트)을 읽는다.
constexpr int kSpeedAdjust[11] = {0, 45, 38, 29, 17, 9, 0, -9, -19, -29, 0x00100014};

}  // namespace

// 막대 길이 (0x000642EB): trunc(값 / (최대 / 17.0f) + 0.5)
int Battle::BarLength(int value, int max) {
    const float unit = static_cast<float>(max) / 17.0f;
    if (std::fabs(unit) == 0.0f) {
        return 0;
    }
    return static_cast<int>(static_cast<double>(value) / static_cast<double>(unit) + 0.5);
}

namespace {
}  // namespace

// 0x0005E7B3: 부를 때마다 BIOS 틱 + 횟수로 다시 씨를 뿌린다
int Battle::Rand(int n) {
    if (n < 1) {
        return 0;
    }
    e_.Srand(e_.Clock().BiosTicks() + rand_count_++);
    return e_.Rand() % n;
}

// 0x0005A1EA
void Battle::AliveMonsters() {
    mon_alive_n_ = 0;
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        const int st = MI(static_cast<int>(n), 0x10);
        if (st != 0 && st != 5) {
            mon_alive_[static_cast<std::size_t>(mon_alive_n_++)] = static_cast<std::uint8_t>(n);
        }
    }
}

// 0x0005A26B
void Battle::AliveParty() {
    pc_alive_n_ = 0;
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int st = P(static_cast<int>(n))[0x93E3];
        if (st != 0 && st != 2 && st != 5) {
            pc_alive_[static_cast<std::size_t>(pc_alive_n_++)] = static_cast<std::uint8_t>(n);
        }
    }
}

// 0x000647DE: 게이지가 0x1C 에 닿은 첫 몬스터 (없으면 -1)
int Battle::ReadyMonster() {
    const int adjust = kSpeedAdjust[mon_alive_n_ + pc_alive_n_];
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        const int i = static_cast<int>(n);
        const int st = MI(i, 0x10);
        const int speed = MI(i, 0x77);
        if (st == 5 || st == 2 || st == 0 || speed == 0) {
            continue;
        }
        if (static_cast<std::uint32_t>((0x194 - speed) / (adjust + 0x28) + 1) < mon_tick_[n]) {
            mon_tick_[n] = 0;
            SetMI(i, 0x14, MI(i, 0x14) + 1);
            if (MI(i, 0x14) > 0x1B) {
                SetMI(i, 0x14, 0x1C);
                return i;
            }
        }
    }
    return -1;
}

// 0x000648D7: 같은 계산으로 게이지만 채운다
void Battle::FillMonsterGauges() {
    const int adjust = kSpeedAdjust[mon_alive_n_ + pc_alive_n_];
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        const int i = static_cast<int>(n);
        const int st = MI(i, 0x10);
        const int speed = MI(i, 0x77);
        if (st == 5 || st == 2 || st == 0 || speed == 0) {
            continue;
        }
        if (static_cast<std::uint32_t>((0x194 - speed) / (adjust + 0x28) + 1) < mon_tick_[n]) {
            mon_tick_[n] = 0;
            SetMI(i, 0x14, MI(i, 0x14) + 1);
            if (MI(i, 0x14) > 0x1B) {
                SetMI(i, 0x14, 0x1C);
            }
        }
    }
}

// 0x000642EB: 체력·마력 막대, 동료 게이지. 다 찬 동료는 차례 줄 (0x00072213) 에 넣는다.
void Battle::UpdateBars() {
    const double adjust = static_cast<float>(kSpeedAdjust[mon_alive_n_ + pc_alive_n_] + 0x28);
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        SetPI(i, 0x9344, BarLength(PU(i, 0x936B), PU(i, 0x936D)));
        SetPI(i, 0x9348, BarLength(PU(i, 0x936F), PU(i, 0x9371)));
        const int st = P(i)[0x93E3];
        if (st == 2 || st == 5 || st == 0 || PI(i, 0x9340) >= 0x1C || PU(i, 0x937D) == 0) {
            continue;
        }
        const double need = static_cast<float>(0x195 - static_cast<int>(PU(i, 0x937D))) / adjust + 1.0;
        if (need < static_cast<float>(pc_tick_[n])) {
            pc_tick_[n] = 0;
            if (busy_[n] == 0) {
                SetPI(i, 0x9340, PI(i, 0x9340) + 1);
            }
            if (PI(i, 0x9340) > 0x1B) {
                queue_[static_cast<std::size_t>(queue_in_++)] = static_cast<std::uint8_t>(i);
                if (queue_in_ > 5) {
                    queue_in_ = 0;
                }
                SetPI(i, 0x9340, 0x1C);
            }
        }
    }
}

// 0x0006450C: 차례가 온 동료. 줄에 있으면 줄에서, 없으면 게이지를 채우며 찾는다.
int Battle::ReadyMember() {
    if (queue_in_ != queue_out_) {
        while (true) {
            if (queue_in_ == queue_out_) {
                break;
            }
            const int at = queue_out_++;
            const int u = queue_[static_cast<std::size_t>(at)];
            if (queue_out_ > 5) {
                queue_out_ = 0;
            }
            if (queue_out_ == queue_in_) {
                break;  // 원본은 줄의 마지막 동료를 여기서 버리고 아래에서 다시 찾는다
            }
            const int st = P(u)[0x93E3];
            if (st != 5 && st != 2) {
                return u;
            }
        }
    }
    queue_in_ = queue_out_ = 0;
    const double adjust = static_cast<float>(kSpeedAdjust[pc_alive_n_ + mon_alive_n_] + 0x28);
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        SetPI(i, 0x9344, BarLength(PU(i, 0x936B), PU(i, 0x936D)));
        SetPI(i, 0x9348, BarLength(PU(i, 0x936F), PU(i, 0x9371)));
        const int st = P(i)[0x93E3];
        if (st == 2 || st == 5 || st == 0) {
            continue;
        }
        if (PI(i, 0x9340) == 0x1C) {
            return i;
        }
        if (PU(i, 0x937D) == 0) {
            continue;
        }
        const double need = static_cast<float>(0x195 - static_cast<int>(PU(i, 0x937D))) / adjust + 1.0;
        if (need < static_cast<float>(pc_tick_[n])) {
            pc_tick_[n] = 0;
            if (busy_[n] == 0) {
                SetPI(i, 0x9340, PI(i, 0x9340) + 1);
            }
            if (PI(i, 0x9340) > 0x1B) {
                SetPI(i, 0x9340, 0x1C);
                return i;
            }
        }
    }
    return -1;
}

// 0x00064AA9: 틱이 지난 동료의 애니를 한 프레임 넘긴다. 끝나면 처음으로.
void Battle::AdvanceAni() {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        if (ani_tick_[n] == 0) {
            continue;
        }
        ani_tick_[n] = 0;
        std::uint8_t* set = PAni(static_cast<int>(n));
        SetI32(set + 2, I32(set + 2) + 1);
        if (U16(set) <= I32(set + 2)) {
            busy_[n] = 0;
            SetI32(set + 2, 0);
        }
    }
}

// 0x000649BA: 동료 하나. 끝나면 마지막 프레임에 멈춘다.
void Battle::AdvanceAniOf(int i) {
    if (ani_tick_[static_cast<std::size_t>(i)] == 0) {
        return;
    }
    ani_tick_[static_cast<std::size_t>(i)] = 0;
    std::uint8_t* set = PAni(i);
    SetI32(set + 2, I32(set + 2) + 1);
    if (U16(set) <= I32(set + 2)) {
        busy_[static_cast<std::size_t>(i)] = 0;
        SetI32(set + 2, U16(set) - 1);
    }
}

// 0x00064BE9: 지금 프레임 첫 그림의 폭(0) 또는 높이(1)
int Battle::FrameSize(int i, int which) {
    const std::uint8_t* set = PAni(i);
    const std::uint8_t* f = set + 6 + I32(set + 2) * 0x43;
    const std::uint8_t* spr = PcFrame(i, U16(f + 1));
    return which == 0 ? spr[0] : spr[2];
}

// ---------------------------------------------------------------------------
// 몬스터

// 0x0005D254
void Battle::MonsterTurn() {
    if (mon_turn_ == -1) {
        return;
    }
    AliveParty();
    if (pc_alive_n_ == 0) {
        party_dead_ = true;
        mon_turn_ = -1;
        return;
    }
    if (menu_mode_ == 0) {
        MonsterAct();
    } else {
        MonsterActDuringMenu();
    }
    UpdateBars();
    if (menu_mode_ == 0) {
        PanelMode(0, 1);
        DrawParty();
    } else {
        PanelMode(menu_mode_, 3);
    }
    Present();
    AliveParty();
    if (pc_alive_n_ == 0) {
        party_dead_ = true;
    }
    SetMI(mon_turn_, 0x14, 0);
    mon_turn_ = -1;
}

// 0x0005C5B5: 물리 공격 또는 마법 (기록 +0x7F 의 마법 10칸)
void Battle::MonsterAct() {
    const int m = mon_turn_;
    AliveParty();
    const auto physical = [&] {
        MonsterFlash(1, 0x1A);
        target_ = pc_alive_[static_cast<std::size_t>(Rand(pc_alive_n_))];
        MonsterHitsMember();
    };
    if (MI(m, 0x10) == 4) {
        physical();
        return;
    }
    if (forced_spell_ >= 0) {
        const std::uint8_t* rec = e_.MagicRecord(forced_spell_);
        const int kind = rec ? rec[0x1B] : 0;
        MonsterFlash(kind == 1 || kind == 2 ? 1 : 0, 0x0D);
        target_ = kind == 3 ? m : pc_alive_[static_cast<std::size_t>(Rand(pc_alive_n_))];
        monster_spell_ = forced_spell_;
        MonsterMagic();
        mon_tick_[static_cast<std::size_t>(m)] = 0;
        return;
    }
    // rand%10 이 +0x7E 보다 크면 물리 공격
    const int roll = Rand(10);
    if (M(m)[0x7E] < roll) {
        physical();
        return;
    }
    std::array<int, 10> spells{};
    int count = 0;
    for (int k = 0; k < 10; ++k) {
        if (M(m)[0x7F + k] < 0x57) {
            spells[static_cast<std::size_t>(count++)] = M(m)[0x7F + k];
        }
    }
    if (count == 0) {
        physical();
        return;
    }
    const int spell = spells[static_cast<std::size_t>(Rand(count))];
    const std::uint8_t* rec = e_.MagicRecord(spell);
    if (!rec || MI(m, 0x57) < rec[0x19]) {
        physical();
        mon_tick_[static_cast<std::size_t>(m)] = 0;
        return;
    }
    switch (rec[0x1B]) {
        case 1:
            MonsterFlash(1, 0x0D);
            target_ = pc_alive_[static_cast<std::size_t>(Rand(pc_alive_n_))];
            SetPI(target_, 0, 0);
            break;
        case 2:
            MonsterFlash(1, 0x0D);
            for (int n = 0; n < pc_alive_n_; ++n) {
                SetPI(pc_alive_[static_cast<std::size_t>(n)], 0, 0);
            }
            break;
        case 3:
            MonsterFlash(0, 0x0D);
            if (MI(m, 0x4F) < MI(m, 0x53)) {
                target_ = m;
            } else {
                target_ = mon_alive_[static_cast<std::size_t>(Rand(mon_alive_n_))];
            }
            break;
        default:
            MonsterFlash(0, 0x0D);
            break;
    }
    monster_spell_ = spell;
    MonsterMagic();
    mon_tick_[static_cast<std::size_t>(m)] = 0;
}

// 0x0005D19C: 명령 판을 연 동안 몬스터가 움직이면 판을 잠시 내린다
void Battle::MonsterActDuringMenu() {
    const int mode = menu_mode_;
    const int member = pc_turn_;
    const int panel = panel_y_;
    menu_mode_ = 0;
    PanelDown();
    MonsterAct();
    menu_mode_ = mode;
    if (P(member)[0x93E3] != 5) {
        PanelUp();
        pc_turn_ = member;
        panel_y_ = panel;
    }
    AliveParty();
    mon_tick_[static_cast<std::size_t>(mon_turn_)] = 1;
}

// 0x0005B35C: 행동하는 몬스터가 번쩍인다 (4프레임마다 한 색 0x50). shift 면 8픽셀 오른쪽.
void Battle::MonsterFlash(int shift, int sfx) {
    PanelMode(menu_mode_, 0);
    Sfx(sfx);
    const int dx = shift != 0 ? 8 : 0;
    auto& vga = e_.Vga();
    for (int k = 0x14; k > 1; --k) {
        DrawGauges();
        for (int n = 0; n < mon_alive_n_; ++n) {
            const int m = mon_alive_[static_cast<std::size_t>(n)];
            const std::uint8_t* spr = mon_[static_cast<std::size_t>(m)].sprite + 4;
            if (m == mon_turn_) {
                WaitShown();
                if (k % 4 == 0) {
                    video::DrawPlanarSpriteSolid(vga, S16(M(m) + 0x24) + dx, S16(M(m) + 0x26), spr, 0x50, D());
                } else {
                    video::DrawPlanarSprite(vga, S16(M(m) + 0x24) + dx, S16(M(m) + 0x26), spr, D());
                }
            } else {
                video::DrawPlanarSprite(vga, S16(M(m) + 0x24), S16(M(m) + 0x26), spr, D());
            }
        }
        Present();
        FillMonsterGauges();
        UpdateBars();
    }
}

// 0x0005AF89: 몬스터 물리 공격의 피해
int Battle::MonsterDamage(int t) {
    const int m = mon_turn_;
    int atk = MI(m, 4) == 0 ? MI(m, 0x6B) : MI(m, 4);
    const int crit = Rand(10);
    if (crit < M(m)[0x7D]) {
        atk += atk / 10 * crit;
    }
    int dmg = (atk - PU(t, 0x9379)) / 3;
    if (dmg < 1) {
        return 0;
    }
    if (PI(t, 0) == 1 || PI(t, 0) == 3) {
        dmg /= 5;  // 막기
    }
    if (Rand(10) < PU(t, 0x9385)) {
        return 0;  // 피했다
    }
    if (dmg < PU(t, 0x936B)) {
        SetP16(t, 0x936B, PU(t, 0x936B) - dmg);
    } else {
        dmg = PU(t, 0x936B);
        SetP16(t, 0x936B, 0);
    }
    return dmg < 1 ? 0 : dmg;
}

// 0x0005B16B: 보호막에 들어가는 몬스터 공격 힘
int Battle::MonsterPower() {
    const int m = mon_turn_;
    int atk = MI(m, 4) == 0 ? MI(m, 0x6B) : MI(m, 0x73) + MI(m, 4);
    const int crit = Rand(10);
    if (crit < M(m)[0x7D]) {
        atk += atk / 10 * crit;
    }
    return atk < 1 ? 0 : atk;
}

// 0x0005B249: 쓰러진 자리 (마지막 프레임의 어긋남만큼)
void Battle::Fallen(int i) {
    const std::uint8_t* set = PAni(i);
    const std::uint8_t* f = set + 6 + (U16(set) - 1) * 0x43;
    SetP16(i, 0x9328, PS(i, 0x9328) + S16(f + 0x17));
    SetP16(i, 0x932A, PS(i, 0x932A) + S16(f + 0x2D));
}

// 0x0005B58A: 몬스터 물리 공격이 동료 target_ 에게
void Battle::MonsterHitsMember() {
    const int t = target_;
    int x = PS(t, 0x9328) - 5;
    int y = PcFrame(t, U16(P(t) + PI(t, 0x0C) * kAniSet + 0x3F))[2] + PS(t, 0x932A) - 0x2D;
    int dmg = 0;
    if (P(t)[0x93E3] == 2) {
        const int w = FrameSize(t, 0);
        PanelMode(menu_mode_, 2);
        ShowNumber(PS(t, 0x9328) + (w >> 1), y, 0, 0);
        return;
    }
    if (shield_ == 0) {
        if (PI(t, 0x34) == 0) {
            SetPI(t, 8, PI(t, 0x0C));
            dmg = MonsterDamage(t);
            if (dmg != 0) {
                if (PI(t, 0) % 2 == 0) {
                    SetPI(t, 0x0C, 4);
                } else {
                    x = PS(t, 0x9328) - 0x19;
                    SetPI(t, 0x0C, 3);
                }
                if (PU(t, 0x936B) == 0) {
                    SetPI(t, 0x0C, 5);
                }
                SetI32(PAni(t) + 2, 1);
                PanelMode(menu_mode_, 2);
                SetI32(EffectAni(0) + 2, 0);
                Sfx(1);
                bool done = false;
                while (!done) {
                    DrawGauges();
                    done = PlayEffectFlip(x, y, 0);
                    Present();
                }
                PanelMode(menu_mode_, 1);
                SetPI(t, 0x38 + kAniSet + 2, 0);  // 원본은 루프가 남긴 1 로 세트 1 의 프레임을 지운다
                busy_[static_cast<std::size_t>(t)] = 1;
                while (busy_[static_cast<std::size_t>(t)] != 0) {
                    DrawParty();
                    DrawGauges();
                    Present();
                    AdvanceAniOf(t);
                }
                if (PU(t, 0x936B) == 0) {
                    Fallen(t);
                    SetPI(t, 0x0C, 10);
                    P(t)[0x93E3] = 5;
                } else {
                    SetPI(t, 0x0C, PI(t, 8));
                }
            }
            x = PS(t, 0x9328) + (FrameSize(t, 0) >> 1);
            if (PI(t, 0) == 1) {
                SetPI(t, 0, 0);
            } else if (PI(t, 0) == 3) {
                SetPI(t, 0, 2);
            }
        } else {
            // 소환수가 막는다 (+0x34 = 소환수 체력)
            x = PS(t, 0x9328) - 0x0F;
            const int sy = PS(t, 0x932A);
            PanelMode(menu_mode_, 1);
            SetI32(EffectAni(0) + 2, 0);
            Sfx(1);
            bool done = false;
            while (!done) {
                DrawGauges();
                for (std::size_t n = 0; n < pc_.size(); ++n) {
                    const int i = draw_order_[n];
                    DrawPc(PS(i, 0x9328), PS(i, 0x932A), i);
                    if (PS(i, 0x932A) == sy) {
                        ShowEffect(x, sy, 0x27);
                    }
                }
                done = PlayEffectFlip(x, sy + 0x0F, 0);
                Present();
            }
            y = FrameSize(t, 1) + sy - 0x2D;
            dmg = MonsterPower();
            if (PI(t, 0x34) - dmg < 1) {
                dmg = PI(t, 0x34);
                SetPI(t, 0x34, 0);
            } else {
                SetPI(t, 0x34, PI(t, 0x34) - dmg);
            }
        }
    } else {
        // 보호막 (0x00071F68)
        PanelMode(menu_mode_, 1);
        SetI32(EffectAni(0) + 2, 0);
        Sfx(1);
        bool done = false;
        while (!done) {
            DrawGauges();
            AdvanceAni();
            DrawParty();
            ShowEffect(0xAA, 0x10, 0x2D);
            done = PlayEffectFlip(0xAA, 0x42, 0);
            Present();
        }
        x = 0xB4;
        y = 100;
        dmg = MonsterPower();
        if (shield_ - dmg < 1) {
            dmg = 0;
            shield_ = 0;
        } else {
            shield_ -= dmg;
        }
    }
    PanelMode(menu_mode_, 2);
    ShowNumber(x, y, 0x50, dmg);
    const int member = pc_turn_;
    const int panel = panel_y_;
    if (P(t)[0x93E3] == 5) {
        // 쓰러지면 되살아남 표시 (+0x18, 마법 81) 나 장신구 0x94 (일격값 확률) 로 11 리바이브
        const auto revive = [&] {
            const int saved = panel_y_;
            panel_y_ = 0x21;
            target_ = t;
            PartySpell(11);
            AliveParty();
            panel_y_ = saved;
        };
        if (PI(t, 0x18) == 0) {
            if ((P(t)[0x93E8] == 0x94 || P(t)[0x93E9] == 0x94) && Rand(10) < PU(t, 0x9389)) {
                revive();
            } else {
                SetPI(t, 8, PI(t, 0x0C));
            }
        } else {
            revive();
            SetPI(t, 0x18, 0);
        }
    } else if (PI(t, 0x1C) == 0) {
        if (PI(t, 0) > 1) {
            // 반격
            target_ = mon_turn_;
            pc_turn_ = t;
            panel_y_ = 0x21;
            Hit();
            SetPI(t, 0x0C, PI(t, 8));
            SetP16(t, 0x9328, PS(t, 0x932C));
            SetP16(t, 0x932A, PS(t, 0x932E));
            SetPI(t, 0, PI(t, 0) - 2);
            pc_turn_ = member;
            AliveMonsters();
            panel_y_ = panel;
        }
    } else {
        target_ = mon_turn_;
        pc_turn_ = t;
        panel_y_ = 0x21;
        Hit();
        SetPI(t, 0x0C, PI(t, 8));
        SetP16(t, 0x9328, PS(t, 0x932C));
        SetP16(t, 0x932A, PS(t, 0x932E));
        pc_turn_ = member;
        AliveMonsters();
        panel_y_ = panel;
    }
}

// ---------------------------------------------------------------------------
// 동료

// 0x0005F0BD
void Battle::MemberTurn() {
    if (pc_turn_ == -1) {
        return;
    }
    AliveMonsters();
    CommandLoop();
    AliveMonsters();
    SetPI(pc_turn_, 0x9340, 0);
    SceneWithPanel();  // 0x0005EECB
    DrawGauges();
    DrawParty();
    Present();
    menu_mode_ = 0;
    pc_turn_ = -1;
}

// 0x0005EF04: 방향키 십자 명령. 고르는 동안에도 몬스터가 움직인다.
void Battle::CommandLoop() {
    PanelUp();
    panel_y_ = 0xBA;
    OpenCommand();
    menu_mode_ = 1;
    SceneCommand();
    if (forced_party_spell_ >= 0) {  // 검사용: 첫 명령 차례에 정한 마법을 쓴다
        chosen_spell_ = forced_party_spell_;
        forced_party_spell_ = -1;
        if (CastChosen(true)) {
            return;
        }
        SceneCommand();
    }
    if (forced_summon_ >= 0 && mon_alive_n_ > 0) {  // 검사용: 명령 차례마다 정한 소환수를 부른다
        // 소환 목록을 보는 동안처럼 몬스터 차례를 돌린다 (forced_summon_wait_ 귀선)
        for (int w = 0; w < forced_summon_wait_; ++w) {
            DrawGauges();
            Present();
            mon_turn_ = ReadyMonster();
            MonsterTurn();
            if (pc_alive_n_ == 0 || mon_alive_n_ == 0) {
                return;
            }
            UpdateBars();
        }
        const int s = forced_summon_;
        if (SB(s, 0x25) == 0) {
            target_ = mon_alive_[0];  // 실제 흐름처럼 하나만 노리는 소환만 대상을 고른다
        }
        PanelDown();
        SummonBanner(s);
        SummonEffect(s);
        SummonDamage(s);
        MonsterDeaths(2);
        SummonSpend(s);
        return;
    }
    int key = Key();
    while (true) {
        DrawGauges();
        Present();
        bool done = false;
        if (key == 0x01) {
            Sfx(5);
            SceneStatus();
            SceneCommand();
        } else if (key == 0x48) {
            done = Attack();
        } else if (key == 0x4B) {
            done = Items();
        } else if (key == 0x4D) {
            done = Magic();
        } else if (key == 0x50) {
            done = Guard();
        }
        if (done) {
            return;
        }
        if (key == 0x48 || key == 0x4B || key == 0x4D || key == 0x50) {
            SceneCommand();
            menu_mode_ = 1;
        }
        key = Key();
        if (key == 0) {
            mon_turn_ = ReadyMonster();
            MonsterTurn();
            if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
                menu_mode_ = 0;
                PanelDown();
                return;
            }
            UpdateBars();
        }
    }
}

// 0x0005A9E6: 오른손, 없으면 왼손 무기 (0x53 이상은 무기가 아니다)
void Battle::PickWeapon() {
    weapon_ = 0xFF;
    if (P(pc_turn_)[0x93E6] < 0x53) {
        weapon_ = P(pc_turn_)[0x93E6];
    } else if (P(pc_turn_)[0x93E7] < 0x53) {
        weapon_ = P(pc_turn_)[0x93E7];
    }
}

// 0x0005AA86: 공격
bool Battle::Attack() {
    Sfx(0);
    MenuAniForward(0x1B, 4);
    PickWeapon();
    AliveMonsters();
    bool all = false;
    if (weapon_ < 0x53) {
        const std::uint8_t* w = e_.WeaponRecord(weapon_);
        all = w && (w[0x34] == 3 || w[0x34] == 4);
    }
    bool ok;
    if (all) {
        ok = PickAllTargets();
    } else {
        ok = PickTarget();
    }
    if (!ok) {
        MenuAniBack(0x1B, 4);
        return false;
    }
    Strike();
    if (P(pc_turn_)[0x93E3] != 5) {
        SetP16(pc_turn_, 0x9328, PS(pc_turn_, 0x932C));
        SetP16(pc_turn_, 0x932A, PS(pc_turn_, 0x932E));
    }
    AliveMonsters();
    menu_mode_ = 0;
    if (mon_alive_n_ == 0) {
        return true;
    }
    SceneWithPanelParty();
    PickWeapon();
    const int panel = panel_y_;
    // 맞은 몬스터의 반격 (+0x04 가 0 이면 +0x08 이 2 이상일 때만, 그때마다 2 씩 준다)
    const auto counter = [&](int m, bool spend) {
        mon_turn_ = m;
        target_ = pc_turn_;
        panel_y_ = panel;
        MonsterFlash(1, 0x1A);
        MonsterHitsMember();
        if (spend) {
            SetMI(mon_turn_, 8, MI(mon_turn_, 8) - 2);
        }
        mon_turn_ = -1;
        AliveParty();
    };
    if (all) {
        // 몬스터 모두를 친 무기: 살아 있는 몬스터마다 반격
        const std::array<std::uint8_t, 5> list = mon_alive_;
        const int n = mon_alive_n_;
        for (int k = 0; k < n; ++k) {
            const int o = list[static_cast<std::size_t>(k)];
            if (MI(o, 4) == 0) {
                if (MI(o, 8) > 1) {
                    counter(o, true);
                }
            } else {
                counter(o, false);
            }
        }
        target_ = panel;
        return true;
    }
    const int m = target_;
    if (MI(m, 0x10) != 0) {
        // 원본은 무기가 없을 때 살아 있는 목록을 몬스터 번호로 읽는다
        const int probe = weapon_ < 0x53 ? m : mon_alive_[static_cast<std::size_t>(m) % 5];
        if (MI(probe, 4) == 0) {
            if (MI(m, 8) > 1) {
                counter(m, true);
            }
        } else {
            counter(weapon_ < 0x53 ? m : mon_alive_[static_cast<std::size_t>(m) % 5], false);
        }
    }
    target_ = panel;
    panel_y_ = panel;
    return true;
}

// 0x0005A30A: 처음 가리킬 몬스터 (원본의 비교 그대로)
int Battle::FirstTarget() {
    int best = 0;
    for (int a = 0; a < mon_alive_n_; ++a) {
        int j = a;
        while (true) {
            const int k = j;
            const int next = k + 1;
            if (next >= mon_alive_n_) {
                break;
            }
            j = next;
            const int xa = S16(M(mon_alive_[static_cast<std::size_t>(a)]) + 0x24);
            const int xn = S16(M(mon_alive_[static_cast<std::size_t>(k + 1)]) + 0x24);
            const int xb = S16(M(mon_alive_[static_cast<std::size_t>(best)]) + 0x24);
            if (xa < xn && xb < xn) {
                best = next;
            }
        }
    }
    return best;
}

// 0x0005A3F7: 몬스터 고르기 (이름과 손가락). 고르면 바로 친다 (0x00058F8E).
bool Battle::PickTarget() {
    bool choosing = true;
    int key = Key();
    menu_mode_ = 8;
    // 0x0005DB90
    CopyBackground();
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    int sel = FirstTarget();
    const auto aim = [&](int& x, int& y) {
        const int m = mon_alive_[static_cast<std::size_t>(sel)];
        x = S16(M(m) + 0x24) + S16(M(m) + 0x89);
        y = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    };
    int x = 0, y = 0;
    aim(x, y);
    SetI32(MenuAni(1) + 2, 0);
    while (true) {
        if (!choosing) {
            target_ = mon_alive_[static_cast<std::size_t>(sel)];
            PanelDown();
            Hit();
            return true;
        }
        const int m = mon_alive_[static_cast<std::size_t>(sel)];
        e_.DrawTextShadow(x - 10, y - 0x11, RecordName(M(m) + 0x34), 0x50, D());
        PlayMenuAni(x, y, 1);
        DrawGauges();
        Present();
        if (key == 0x01) {
            Sfx(5);
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            choosing = false;
        } else if (key == 0x48 || key == 0x4B) {
            Sfx(0);
            if (--sel < 0) {
                sel = mon_alive_n_ - 1;
            }
            aim(x, y);
        } else if (key == 0x4D || key == 0x50) {
            Sfx(0);
            if (++sel >= mon_alive_n_) {
                sel = 0;
            }
            aim(x, y);
        }
        key = Key();
        if (key != 0) {
            continue;
        }
        if (choosing) {
            mon_turn_ = ReadyMonster();
        }
        MonsterTurn();
        if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
            PanelDown();
            return true;
        }
        UpdateBars();
        if (sel >= mon_alive_n_) {
            sel = 0;  // 몬스터가 쓰러져 목록이 줄었다 (원본은 줄어든 목록 밖을 가리킨다)
            aim(x, y);
        }
    }
}

// 0x0005A77B: 몬스터 모두를 치는 무기 (+0x34 가 3·4). 모든 몬스터의 이름과 표시를 함께 보이고 Enter 로 친다.
bool Battle::PickAllTargets() {
    int key = Key();
    menu_mode_ = 8;
    CopyBackground();
    const std::array<std::uint8_t, 5> list = mon_alive_;
    const int n = mon_alive_n_;
    std::array<int, 5> x{}, y{};
    for (int k = 0; k < n; ++k) {
        const int m = list[static_cast<std::size_t>(k)];
        x[static_cast<std::size_t>(k)] = S16(M(m) + 0x89) + S16(M(m) + 0x24);
        y[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    }
    SetI32(MenuAni(1) + 2, 0);
    bool choosing = true;
    while (true) {
        if (!choosing) {
            PanelDown();
            AttackAll();
            return true;
        }
        DrawGauges();
        for (int k = 0; k < n; ++k) {
            const int m = list[static_cast<std::size_t>(k)];
            e_.DrawTextShadow(x[static_cast<std::size_t>(k)] - 10, y[static_cast<std::size_t>(k)] - 0x11, RecordName(M(m) + 0x34), 0x50,
                              D());
            PlayMenuAni(x[static_cast<std::size_t>(k)], y[static_cast<std::size_t>(k)], 1);
        }
        Present();
        if (key == 0x01) {
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            choosing = false;
            continue;
        }
        key = Key();
        if (key != 0) {
            continue;
        }
        mon_turn_ = ReadyMonster();
        MonsterTurn();
        if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
            PanelDown();
            return true;
        }
        UpdateBars();
    }
}

// 0x00059A0E: 몬스터 모두를 친다 (활이면 몬스터마다 화살). 맞은 몬스터는 하나씩 흔들리고, 피해는 끝에 한꺼번에 보인다.
void Battle::AttackAll() {
    const int i = pc_turn_;
    if (PI(i, 4) != 2) {
        StepForward();
    }
    SetPI(i, 8, PI(i, 0x0C));
    const int level = P(i)[0x938D] - 1;
    const std::uint8_t* lv = lev_.data() + static_cast<std::size_t>(PI(i, 4) * 0x1A + level) * 0x14;
    SetPI(i, 0x0C, lv[0x0C]);
    SceneWithPanel();
    DrawParty();
    DrawGauges();
    Present();
    SetI32(PAni(i) + 2, 0);
    Sfx(2);
    busy_[static_cast<std::size_t>(i)] = 1;
    while (busy_[static_cast<std::size_t>(i)] != 0) {
        AdvanceAniOf(i);
        DrawParty();
        DrawGauges();
        Present();
    }
    const std::array<std::uint8_t, 5> list = mon_alive_;
    const int n = mon_alive_n_;
    std::array<int, 5> hx{}, hy{};
    for (int k = 0; k < n; ++k) {
        const int m = list[static_cast<std::size_t>(k)];
        hx[static_cast<std::size_t>(k)] = S16(M(m) + 0x24) + static_cast<std::int8_t>(lv[0x10]) + S16(M(m) + 0x89);
        hy[static_cast<std::size_t>(k)] = S16(M(m) + 0x26) + static_cast<std::int8_t>(lv[0x11]) + S16(M(m) + 0x8B);
    }
    const auto play = [&](int x, int y, int set) {
        SetI32(EffectAni(set) + 2, 0);
        for (bool done = false; !done;) {
            DrawGauges();
            done = PlayEffect(x, y, set);
            Present();
        }
    };
    for (int k = 0; k < n; ++k) {
        const int m = list[static_cast<std::size_t>(k)];
        if (PI(i, 4) == 2) {
            SceneWithPanelParty();
            const int set = PI(i, 0x0C);
            const int kind = set == 6 ? 1 : set == 0x0B ? 2 : set == 0x0C ? 3 : set == 0x0D ? 4 : 0;
            static constexpr int kArrow[5] = {0x14, 0x14, 0x15, 0x16, 0x17};
            // 원본은 화살 종류를 몬스터 수로 나눈 값으로 고른다
            play(S16(M(m) + 0x24) + S16(M(m) + 0x89) + 0x17, S16(M(m) + 0x26) + S16(M(m) + 0x8B) + 0x0C,
                 kArrow[std::clamp(kind / std::max(1, n), 0, 4)]);
        }
        SceneWithPanelParty();
        Sfx(1);
        play(hx[static_cast<std::size_t>(k)], hy[static_cast<std::size_t>(k)], lv[0x0E]);
        SceneDeath(static_cast<int>(mon_.size()));
        for (int f = 0; f <= 0x0B; ++f) {
            DrawGauges();
            for (int j = 0; j < mon_alive_n_; ++j) {
                const int o = mon_alive_[static_cast<std::size_t>(j)];
                const std::uint8_t* spr = mon_[static_cast<std::size_t>(o)].sprite + 4;
                // 원본은 몬스터 번호를 목록 순번과 비교한다
                if (list[static_cast<std::size_t>(k)] == j) {
                    const int sx = S16(M(o) + 0x24) + kShake[f];
                    if (kShake[f] == -2) {
                        video::DrawPlanarSpriteSolid(e_.Vga(), sx, S16(M(o) + 0x26), spr, 0x50, D());
                    } else {
                        video::DrawPlanarSprite(e_.Vga(), sx, S16(M(o) + 0x26), spr, D());
                    }
                } else {
                    video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), spr, D());
                }
            }
            Present();
        }
    }
    std::array<int, 5> dmg{};
    for (int k = 0; k < n; ++k) {
        dmg[static_cast<std::size_t>(k)] = MemberDamage(list[static_cast<std::size_t>(k)]);
    }
    SceneWithPanelParty();
    for (int k = 0; k < n; ++k) {
        ShowNumber(hx[static_cast<std::size_t>(k)], hy[static_cast<std::size_t>(k)], 0x50, dmg[static_cast<std::size_t>(k)]);
    }
    MonsterDeaths(2);
    AliveMonsters();
    target_ = n > 0 ? list[0] : target_;  // 원본은 대상 자리에 목록을 덮어쓴다
    SetPI(i, 0x0C, PI(i, 8));
}

std::string Battle::RecordName(const std::uint8_t* rec) const {
    std::string s;
    for (int k = 0; k < 0x15 && rec[k] != 0; ++k) {
        s.push_back(static_cast<char>(rec[k]));
    }
    return s;
}

// 0x00058C00: 친 뒤 손에 든 무기에 걸린 마법 (+0x35) 을 일격값 확률로 쓴다 (마력 소모).
// 그 뒤 방패 (손, 0x53~0x65) 나 갑옷 (몸, 0x66~0x7B) 이 있으면 0x00058B20.
void Battle::Strike() {
    const int saved = target_;
    for (int hand = 0; hand < 2; ++hand) {
        const int w = P(pc_turn_)[0x93E6 + hand];
        if (w >= 0x53) {
            continue;
        }
        weapon_ = w;
        if (MI(target_, 0x10) == 0) {
            AliveMonsters();
            if (mon_alive_n_ == 0) {
                return;
            }
            target_ = mon_alive_[0];
        }
        const int roll = Rand(10);
        const int cp = PU(pc_turn_, 0x9389);
        const std::uint8_t* rec = e_.WeaponRecord(w);
        const int spell = rec ? rec[0x35] : 0xFF;
        const bool hit = hand == 0 ? roll < cp : roll <= cp;
        if (!hit || spell >= 0x57) {
            continue;
        }
        const std::uint8_t* magic = e_.MagicRecord(spell);
        const int cost = magic ? magic[0x19] : 0;
        const int mp = PU(pc_turn_, 0x936F);
        if (hand == 0 ? cost <= mp : cost < mp) {  // 원본은 두 손의 비교가 다르다
            PartySpell(spell);
            MonsterDeaths(2);
            if (!e_.CheatOn(Cheat::kInfiniteMp)) {
                SetP16(pc_turn_, 0x936F, PU(pc_turn_, 0x936F) - cost);
            }
        }
    }
    weapon_ = 0xFF;
    const auto shield = [&](int slot) { return slot >= 0x53 && slot <= 0x65; };
    if (shield(P(pc_turn_)[0x93E6])) {
        ArmorSpell(2);
    } else if (shield(P(pc_turn_)[0x93E7])) {
        ArmorSpell(3);
    } else if (P(pc_turn_)[0x93E5] > 0x65 && P(pc_turn_)[0x93E5] < 0x7C) {
        ArmorSpell(1);
    }
    target_ = saved;
}

// 0x00058B20: 장비 (+0x93E4 + slot) 에 마법이 걸려 있으면 일격값 확률로 자신에게 9 비오스 (마력 소모)
void Battle::ArmorSpell(int slot) {
    const std::uint8_t* bios = e_.MagicRecord(9);
    const int cost = bios ? bios[0x19] : 0;
    if (PU(pc_turn_, 0x936F) < cost) {
        return;
    }
    if (!(Rand(10) < PU(pc_turn_, 0x9389))) {
        return;
    }
    target_ = pc_turn_;
    const std::uint8_t* rec = e_.WeaponRecord(P(pc_turn_)[0x93E4 + slot]);
    if (rec && rec[0x35] != 0xFF) {
        PartySpell(9);
        if (!e_.CheatOn(Cheat::kInfiniteMp)) {
            SetP16(pc_turn_, 0x936F, PU(pc_turn_, 0x936F) - cost);
        }
    }
}

// 0x0005E812: 앞으로 나선다 (x = 0xAF)
void Battle::StepForward() {
    SetP16(pc_turn_, 0x932C, PS(pc_turn_, 0x9328));
    SetI32(PAni(pc_turn_) + 2, 0);
    SetP16(pc_turn_, 0x9328, 0xAF);
}

// 0x000587C2: 동료 물리 공격의 피해
int Battle::MemberDamage(int m) {
    const int i = pc_turn_;
    if (PU(i, 0x9389) > 10) {
        SetP16(i, 0x9389, 10);
    }
    int atk = PI(i, 0x1C) == 0 ? PU(i, 0x9375) * 2 : PI(i, 0x1C) + PU(i, 0x9381);
    if (Rand(10) < M(m)[0x7C]) {
        return 0;  // 피했다
    }
    if (Rand(10) < PU(i, 0x9389)) {
        atk <<= 1;  // 일격
    } else {
        atk += PU(i, 0x9389) * (atk / 10);
    }
    // 무기의 속성 (+0x33) 과 몬스터의 약점·내성 (+0x48 + 속성): 1 이면 두 배, 2 면 1/5
    for (int hand = 0; hand < 2; ++hand) {
        const int w = P(i)[0x93E6 + hand];
        if (w >= 0x53) {
            continue;
        }
        const std::uint8_t* rec = e_.WeaponRecord(w);
        const int kind = rec ? rec[0x33] : 0;
        if (kind == 0) {
            continue;
        }
        const int resist = M(m)[0x48 + kind];
        if (resist == 1) {
            atk <<= 1;
        } else if (resist == 2) {
            atk /= 5;
        }
    }
    if (atk < MI(m, 0x6F)) {
        return 0;
    }
    atk = Boost(atk - MI(m, 0x6F));
    if (MI(m, 0x4F) < atk) {
        atk = MI(m, 0x4F);
        SetMI(m, 0x4F, 0);
    } else {
        SetMI(m, 0x4F, MI(m, 0x4F) - atk);
    }
    return atk < 1 ? 0 : atk;
}

// 0x00058F8E: 동료 pc_turn_ 이 몬스터 target_ 를 친다
void Battle::Hit() {
    const int i = pc_turn_;
    const int m = target_;
    if (PI(i, 4) != 2) {
        StepForward();
    }
    const int row = PI(i, 4) * 0x1A;
    const int level = P(i)[0x938D] - 1;
    const std::uint8_t* lv = lev_.data() + static_cast<std::size_t>(row + level) * 0x14;
    SetPI(i, 8, PI(i, 0x0C));
    SetPI(i, 0x0C, lv[0x0C]);
    SceneWithPanel();
    DrawParty();
    DrawGauges();
    Present();
    SetI32(PAni(i) + 2, 0);
    busy_[static_cast<std::size_t>(i)] = 1;
    if (PI(i, 4) != 2) {
        Sfx(2);
    }
    while (busy_[static_cast<std::size_t>(i)] != 0) {
        DrawParty();
        DrawGauges();
        Present();
        AdvanceAniOf(i);
    }
    int dmg = 0;
    bool barrier = false;  // 몬스터 +0x20 (막이 남아 있다)
    if (boss_ == 0) {
        if (MI(m, 0x20) == 0) {
            if (MI(m, 8) % 2 == 0) {
                dmg = MemberDamage(m);
            } else {
                SetMI(m, 8, MI(m, 8) - 1);
            }
        } else {
            barrier = true;
        }
    } else {
        dmg = 1;
    }
    int nx = 0, ny = 0;
    if (dmg > 0 || barrier) {
        if (PI(i, 4) == 2) {
            // 활 (동료 2): 화살 효과
            SceneWithPanelParty();
            int sx = S16(M(m) + 0x24), sy = S16(M(m) + 0x26), ex = 0, ey = 0;
            if (boss_ == 0) {
                if (!barrier) {
                    ex = sx + S16(M(m) + 0x89) + 0x17;
                    ey = sy + S16(M(m) + 0x8B) + 0x0C;
                } else {
                    sx += mon_[static_cast<std::size_t>(m)].sprite[0] + 5;
                    sy += (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1) - 0x14;
                    ex = sx + 0x17;
                    ey = sy + 0x14;
                }
            } else {
                sx = 0x8C;
                sy = 0x10;
                ex = 0xA5;
                ey = S16(M(m) + 0x26) + 0x10 + (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1);
            }
            const int set = PI(i, 0x0C);
            const int arrow = set == 6 ? 0x14 : set == 0x0B ? 0x15 : set == 0x0C ? 0x16 : set == 0x0D ? 0x17 : 0x14;
            SetI32(EffectAni(arrow) + 2, 0);
            Sfx(2);
            for (bool done = false; !done;) {
                if (boss_ == 0) {
                    if (barrier) ShowEffectFlip(sx, sy, 0x27);
                } else {
                    ShowEffectFlip(sx, sy, 0x2D);
                }
                done = PlayEffect(ex, ey, arrow);
                Present();
            }
        }
        SceneWithPanelParty();
        int hx = 0, hy = 0, bx = 0, by = 0;
        if (boss_ == 0) {
            bx = S16(M(m) + 0x24);
            by = S16(M(m) + 0x26);
            if (!barrier) {
                bx += static_cast<std::int8_t>(lv[0x10]);
                by += static_cast<std::int8_t>(lv[0x11]);
                hx = bx + S16(M(m) + 0x89);
                hy = by + S16(M(m) + 0x8B);
            } else {
                bx += mon_[static_cast<std::size_t>(m)].sprite[0] + 5;
                by += (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1) - 0x14;
                hx = bx + static_cast<std::int8_t>(lv[0x10]);
                hy = static_cast<std::int8_t>(lv[0x11]) + by + 10;
            }
        } else {
            bx = 0x8C;
            by = 0x10;
            hx = 0xA5;
            hy = S16(M(m) + 0x26) + 0x10;
        }
        const int effect = lv[0x0E];
        SetI32(EffectAni(effect) + 2, 0);
        Sfx(1);
        for (bool done = false; !done;) {
            if (boss_ == 0) {
                if (barrier) ShowEffectFlip(bx, by, 0x27);
            } else {
                ShowEffectFlip(bx, by, 0x2D);
            }
            done = PlayEffect(hx, hy, effect);
            Present();
        }
        if (boss_ == 0) {
            if (!barrier) {
                MonsterHit(-1);  // 맞은 몬스터만 (battle_draw.cpp MonsterHit 설명)
            } else {
                int power = PU(i, 0x9375);
                if (Rand(10) < PU(i, 0x9389)) {
                    power <<= 1;
                }
                if (1 < power) {  // 원본의 비교 그대로
                    dmg = MI(m, 0x20);
                    SetMI(m, 0x20, 0);
                } else {
                    SetMI(m, 0x20, MI(m, 0x20) - power);
                    dmg = power;
                }
            }
        } else {
            int power = PU(i, 0x9375);
            if (Rand(10) < PU(i, 0x9389)) {
                power <<= 1;
            }
            if (boss_ < power) {
                power = boss_;
                boss_ = 0;
            } else {
                boss_ -= power;
            }
            dmg = power;
        }
        nx = hx;
        ny = hy;
    }
    SceneWithPanelParty();
    Present();
    if (boss_ == 0) {
        if (!barrier) {
            nx = S16(M(m) + 0x24) + S16(M(m) + 0x89);
            ny = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
        } else {
            nx = mon_[static_cast<std::size_t>(m)].sprite[0] + S16(M(m) + 0x24) + 5;
            ny = (mon_[static_cast<std::size_t>(m)].sprite[2] >> 1) + S16(M(m) + 0x26);
        }
    } else {
        nx = 0xAA;
        ny = 0x10 + S16(M(m) + 0x26);
    }
    ShowNumber(nx, ny, 0x50, dmg);
    MonsterDeaths(2);
    SetPI(i, 0x0C, PI(i, 8));
}

}  // namespace protocoss::game

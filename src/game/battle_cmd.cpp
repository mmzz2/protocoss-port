// 전투 명령: 아이템 (왼쪽, 0x0005839D), 마법 (오른쪽, 0x000551EE), 막기·도망 (아래, 0x000559F8),
// 몬스터 마법 (0x0005C006). battle.h 참고.
//
// 아이템·마법 목록은 같은 모양이다: 아이콘 7개 x 2줄, 위아래로 쪽을 넘긴다. 칸, 줄, 쪽, 고른 번호는
// 원본에서 전역 변수라 다음 차례에도 남는다 (목록이 짧아져 넘치면 처음으로).
#include <SDL3/SDL.h>

#include <cstdio>
#include <string>

#include "core/video/vga.h"
#include "game/battle.h"
#include "game/engine.h"
#include "game/game_state.h"

namespace protocoss::game {

namespace {

// BAT-MENU.SPR 그림
constexpr int kInfoPanel = 0x47;   // 목록 판 (0x70, 0x12)
constexpr int kPageUp = 0x48;      // (0xCE, 0x15)
constexpr int kPageDown = 0x49;    // (0xCE, 0x61)
constexpr int kSlot = 0x62;        // 아이콘 칸

// 구슬마다 첫 마법 번호와 마법 수 (0x00052D55, 0x00052D61)
constexpr int kOrbFirstSpell[12] = {34, 39, 44, 49, 53, 57, 62, 63, 64, 65, 66, 67};
constexpr int kOrbSpellCount[12] = {5, 5, 5, 4, 4, 5, 1, 1, 1, 1, 1, 1};
// 구슬 레벨마다 다음 레벨까지 경험치 (0x00052D6D)
constexpr int kOrbExp[11] = {0, 150, 500, 1500, 4000, 10000, 15000, 25000, 40000, 60000, 100000};
// 동료 칸 x 구슬마다 경험치 배율 (0x00071F6C). 원본은 동료 번호가 아니라 전투 칸 번호로 읽는다.
constexpr std::uint8_t kOrbRate[11][12] = {
    {5, 5, 10, 5, 5, 5, 5, 5, 5, 5, 5, 5}, {10, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 0},
    {8, 10, 3, 5, 5, 5, 5, 5, 5, 5, 10, 5}, {8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8},
    {0, 8, 0, 10, 0, 8, 8, 0, 0, 0, 0, 8},  {0, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 10},
    {2, 5, 5, 5, 2, 8, 5, 5, 5, 8, 5, 5},   {8, 8, 0, 8, 10, 8, 8, 8, 8, 8, 8, 8},
    {5, 5, 5, 0, 5, 5, 5, 5, 10, 5, 5, 5},  {5, 5, 8, 5, 8, 5, 5, 5, 8, 5, 5, 5},
    {8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8},
};

}  // namespace

// ---------------------------------------------------------------------------
// 목록 내용

void Battle::SetupLists() {
    const auto magic_icon = [this](int spell) {
        const std::uint8_t* r = e_.MagicRecord(spell);
        return r ? static_cast<int>(U16(r + 0x15)) : 0;
    };
    const auto magic_cost = [this](int spell) {
        const std::uint8_t* r = e_.MagicRecord(spell);
        return r ? static_cast<int>(r[0x19]) : 0;
    };
    items_.spell = [this](int k) { return static_cast<int>(item_list_[static_cast<std::size_t>(k)]); };
    items_.icon = [this](int k) {
        const std::uint8_t* r = e_.ItemRecord(item_list_[static_cast<std::size_t>(k)]);
        return r ? static_cast<int>(U16(r + 0x15)) : 0;
    };
    items_.name = [this](int k) { return RecordName(e_.ItemRecord(item_list_[static_cast<std::size_t>(k)])); };
    items_.cost = [this](int k) {
        return static_cast<int>(state_.Mem8(0x7EA38 + item_list_[static_cast<std::size_t>(k)]));
    };
    items_.affordable = [](int) { return true; };
    orb_list_.spell = [this](int k) { return static_cast<int>(orb_spells_[static_cast<std::size_t>(k)]); };
    orb_list_.icon = [this, magic_icon](int k) { return magic_icon(orb_spells_[static_cast<std::size_t>(k)]); };
    orb_list_.name = [this](int k) { return RecordName(e_.MagicRecord(orb_spells_[static_cast<std::size_t>(k)])); };
    orb_list_.cost = [this, magic_cost](int k) { return magic_cost(orb_spells_[static_cast<std::size_t>(k)]); };
    orb_list_.affordable = [this, magic_cost](int k) {
        return magic_cost(orb_spells_[static_cast<std::size_t>(k)]) <= P(pc_turn_)[0x93CB + orb_];
    };
    learned_list_.spell = [this](int k) { return static_cast<int>(learned_spells_[static_cast<std::size_t>(k)]); };
    learned_list_.icon = [this, magic_icon](int k) { return magic_icon(learned_spells_[static_cast<std::size_t>(k)]); };
    learned_list_.name = [this](int k) {
        return RecordName(e_.MagicRecord(learned_spells_[static_cast<std::size_t>(k)]));
    };
    learned_list_.cost = [this, magic_cost](int k) { return magic_cost(learned_spells_[static_cast<std::size_t>(k)]); };
    learned_list_.affordable = [this, magic_cost](int k) {
        return magic_cost(learned_spells_[static_cast<std::size_t>(k)]) <= PU(pc_turn_, 0x936F);
    };
}

// ---------------------------------------------------------------------------
// 공용

// 0x0005DC30: 목록 판
void Battle::SceneList() {
    CopyBackground();
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    video::DrawPlanarSprite(e_.Vga(), 0x1B, 0x1D, e_.Portrait(pc_[static_cast<std::size_t>(pc_turn_)].portrait), D());
    video::DrawPlanarSprite(e_.Vga(), 0x70, 0x12, MenuSprite(kInfoPanel) + 4, D());
    Keep();
}

// 0x0005DFD0: 아래·오른쪽 명령의 십자판 (판 그림 frame)
void Battle::SceneCross(int frame) { PanelMode(frame == 0x4B ? 2 : 7, 2); }

// 목록 그리기 (0x00055C9A / 0x00052D99 / 0x00052ED7): 쪽의 14칸. 다 차지 않으면 마지막 칸 번호 % 7 을 돌려준다.
int Battle::DrawGrid(const GridList& g, int table) {
    e_.SelectShade(table);
    int more = 0;
    for (int k = g.page * 7; k < g.page * 7 + 14; ++k) {
        if (k >= g.count) {
            more = k % 7;
            break;
        }
        const int x = (k % 7) * 0x19;
        const int y = ((k - g.page * 7) / 7) * 0x13;
        video::DrawPlanarSprite(e_.Vga(), x + 0x7E, y + 0x22, MenuSprite(kSlot) + 4, D());
        video::DrawPlanarSpriteRemapped(e_.Vga(), x + 0x80, y + 0x23, e_.Portrait(g.icon(k)), e_.shade, D());
    }
    e_.SelectShade(7);
    return more;
}

// 목록 한 장 (0x000582D8+0x000581A5 / 0x00054354+0x00054192 / 0x00054AF0+0x000549A0)
void Battle::DrawList(GridList& g, int table, bool arrows) {
    g.cx = g.col * 0x19 + 0x80;
    g.cy = g.row * 0x13 + 0x23;
    g.index = g.col + (g.page + g.row) * 7;
    g.more = DrawGrid(g, table);
    const bool short_of = !g.affordable(g.index);
    if (short_of) {
        e_.SelectShade(6);
        video::DrawPlanarSpriteRemapped(e_.Vga(), g.cx, g.cy, e_.Portrait(g.icon(g.index)), e_.shade, D());
        e_.SelectShade(7);
        number_color_ = 7;
    } else {
        video::DrawPlanarSprite(e_.Vga(), g.cx, g.cy, e_.Portrait(g.icon(g.index)), D());
        number_color_ = 0xD3;
    }
    char cost[16];
    std::snprintf(cost, sizeof(cost), "%3d", g.cost(g.index));
    e_.DrawTextShadow(0x80, 0x4C, g.name(g.index), static_cast<std::uint8_t>(number_color_), D());
    e_.DrawTextShadow(0x10A, 0x4C, cost, static_cast<std::uint8_t>(number_color_), D());
    if (arrows) {
        if (g.page != 0) {
            video::DrawPlanarSprite(e_.Vga(), 0xCE, 0x15, MenuSprite(kPageUp) + 4, D());
        }
        if (0 < g.count - (g.page * 7 + 14)) {
            video::DrawPlanarSprite(e_.Vga(), 0xCE, 0x61, MenuSprite(kPageDown) + 4, D());
        }
    }
}

// 목록의 방향키. rows 면 위아래로 줄과 쪽을 넘긴다 (구슬 마법은 한 줄뿐이라 좌우만).
void Battle::MoveList(GridList& g, int key, bool rows) {
    if (key == 0x48 && rows) {
        if (g.row == 0) {
            if (g.page != 0) {
                Sfx(0);
                --g.page;
            }
        } else {
            Sfx(0);
            --g.row;
        }
    } else if (key == 0x4B) {
        if (g.col != 0) {
            Sfx(0);
            --g.col;
        }
    } else if (key == 0x4D) {
        if (g.index < g.count - 1 && g.col < 6) {
            Sfx(0);
            ++g.col;
        }
    } else if (key == 0x50 && rows) {
        if (g.row == 0 && g.index + 7 < g.count) {
            Sfx(0);
            ++g.row;
        } else if (g.more == 0 && g.count - (g.page * 7 + 14) != 0) {
            Sfx(0);
            ++g.page;
            if (g.count <= g.index + 7) {
                g.row = 0;
            }
        }
    }
}

// 0x0005323A: 시전 몸짓 (애니 세트 set)
void Battle::CastPose(int set) {
    SetPI(pc_turn_, 8, PI(pc_turn_, 0x0C));
    SetPI(pc_turn_, 0x0C, set);
    Sfx(9);
    SceneWithPanel();
    DrawParty();
    DrawGauges();
    Present();
    SetI32(PAni(pc_turn_) + 2, 0);
    busy_[static_cast<std::size_t>(pc_turn_)] = 1;
    while (busy_[static_cast<std::size_t>(pc_turn_)] != 0) {
        AdvanceAniOf(pc_turn_);
        DrawParty();
        DrawGauges();
        Present();
    }
}

int Battle::CastSet() const {
    const int i = pc_turn_;
    const std::size_t at = static_cast<std::size_t>(I32(pc_[static_cast<std::size_t>(i)].b.data() + 4) * 0x1A +
                                                    pc_[static_cast<std::size_t>(i)].b[0x938D] - 1) * 0x14;
    return at + 0x0D < lev_.size() ? lev_[at + 0x0D] : 9;
}

// 명령을 고르는 동안 몬스터가 움직인다 (목록 루프들의 공통 끝부분). 끝내야 하면 true.
bool Battle::IdleWhileChoosing(bool choosing) {
    if (choosing) {
        mon_turn_ = ReadyMonster();
    }
    MonsterTurn();
    if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
        PanelDown();
        return true;
    }
    UpdateBars();
    return false;
}

// ---------------------------------------------------------------------------
// 아래: 막기·도망

// 0x000559F8: 십자판 0x0F. 위·오른쪽은 설명 판, 왼쪽은 도망, 아래는 막기.
bool Battle::Guard() {
    int key = Key();
    menu_mode_ = 7;
    Sfx(0);
    MenuAniForward(0x1B, 7);
    SceneCross(0x4C);
    bool on = true;
    while (true) {
        if (!on) {
            SetPI(pc_turn_, 0x0C, PI(pc_turn_, 8));
            return true;
        }
        DrawGauges();
        Present();
        if (key == 0x01) {
            Sfx(5);
            MenuAniBack(0x1B, 7);
            return false;
        }
        if (key == 0x48 || key == 0x4D) {
            Sfx(5);
            MenuAniForward(0x1B, 0x0F);
            SceneCross(0x4C);
        } else if (key == 0x4B) {
            if (Flee()) {
                fled_ = true;
            }
            SetPI(pc_turn_, 0x0C, PI(pc_turn_, 8));
            return true;
        } else if (key == 0x50) {
            Defend();
            on = false;
        }
        key = Key();
        if (key == 0) {
            if (IdleWhileChoosing(on)) {
                SetPI(pc_turn_, 0x0C, PI(pc_turn_, 8));
                return true;
            }
        }
    }
}

// 0x00055955: 막기 (0 → 1, 반격 중 2 → 3)
void Battle::Defend() {
    Sfx(0);
    MenuAniForward(0x1B, 8);
    PanelDown();
    if (PI(pc_turn_, 0) == 2) {
        SetPI(pc_turn_, 0, 3);
    } else if (PI(pc_turn_, 0) == 0) {
        SetPI(pc_turn_, 0, 1);
    }
}

// 0x00055507: 도망. 화면이 어두워지는 동안 고른 동료가 뒤로 물러난다. 회피값이 0~9 난수보다 작으면 실패하고,
// 스크립트 전투(깃발이 0 이 아님)에서는 언제나 실패한다.
bool Battle::Flee() {
    Sfx(0);
    MenuAniForward(0x1B, 9);
    PanelDown();
    fled_ = false;
    SceneWithPanel();
    const auto draw = [&](int shift, bool move) {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            const std::uint8_t* set = PAni(i);
            const std::uint8_t* f = set + 6 + I32(set + 2) * 0x43;
            WaitShown();
            for (int k = 0; k < f[0]; ++k) {
                const int x = PS(i, 0x9328) + S16(f + 0x17 + k * 2);
                const int y = PS(i, 0x932A) + S16(f + 0x2D + k * 2);
                const std::uint8_t* spr = PcFrame(i, U16(f + 1 + k * 2));
                if (i == pc_turn_) {
                    DrawClipped(x + shift, y, spr, true);  // 0x00063A58: 돌아서서 (좌우를 뒤집어) 달아난다
                    if (move) {
                        SetP16(i, 0x9328, PS(i, 0x9328) + 0x20);
                        SetP16(i, 0x932C, PS(i, 0x932C) + 0x20);
                    }
                } else {
                    video::DrawPlanarSprite(e_.Vga(), x, y, spr + 4, D());
                }
            }
        }
        DrawGauges();
        Present();
    };
    int k = 0x20;
    for (; k > 0x10; --k) {
        e_.SetDacFraction(k, 0x20);
        draw(0x10, false);
    }
    const int roll = Rand(10);
    if ((PU(pc_turn_, 0x9385) < roll && !e_.CheatOn(Cheat::kSureFlee)) || flag_ != 0) {
        Sfx(0x19);
        e_.SetDacFraction(0x20, 0x20);
        return false;
    }
    e_.SetDacFraction(k, 0x20);
    draw(0x20, true);
    return true;
}

// ---------------------------------------------------------------------------
// 왼쪽: 아이템

// 0x00055C21: 전투에서 쓸 수 있는 아이템 (종류 +0x17 이 0 또는 1)
void Battle::BuildItemList() {
    items_.count = 0;
    for (int i = 0; i < 0x27; ++i) {
        const std::uint8_t* rec = e_.ItemRecord(i);
        if (state_.Mem8(0x7EA38 + static_cast<std::uint32_t>(i)) != 0 && rec && rec[0x17] < 2) {
            item_list_[static_cast<std::size_t>(items_.count++)] = static_cast<std::uint8_t>(i);
        }
    }
}

// 0x0005839D
bool Battle::Items() {
    int key = Key();
    BuildItemList();
    if (items_.count == 0) {
        SceneStatus();
        return false;
    }
    menu_mode_ = 6;
    Sfx(0);
    if (key == 0) {
        MenuAniForward(0x1B, 6);
    }
    SceneList();
    if (items_.count <= items_.index) {
        items_.page = items_.row = items_.col = 0;
    }
    const auto show = [&] {
        DrawGauges();
        DrawList(items_, 6, true);
        PlayMenuAni(items_.cx - 2, items_.cy - 1, 0x10);
        Present();
    };
    show();
    bool open = true;
    while (open) {
        if (key == 0x01) {
            Sfx(5);
            MenuAniBack(0x1B, 6);
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            Sfx(0);
            const bool done = item_list_[static_cast<std::size_t>(items_.index)] == 0x1B ? ScanTarget() : ItemTarget();
            if (done) {
                open = false;
            } else {
                menu_mode_ = 6;
                SceneList();
            }
        } else {
            MoveList(items_, key, true);
        }
        key = Key();
        if (key == 0) {
            if (open) {
                show();
            }
            if (IdleWhileChoosing(open)) {
                return true;
            }
        }
    }
    SetPI(pc_turn_, 0x0C, PI(pc_turn_, 8));
    return true;
}

// 0x00057DB9: 쓸 동료 고르기 (손가락 MENU.ANI 2)
bool Battle::ItemTarget() {
    bool choosing = true;
    int idle = 0;
    int key = Key();
    CopyBackground();  // 0x0005DB90
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    menu_mode_ = 8;
    int sel = 0;
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        if (draw_order_[n] == pc_turn_) {
            sel = static_cast<int>(n);
            break;
        }
    }
    const auto aim = [&](int& x, int& y) {
        const int i = draw_order_[static_cast<std::size_t>(sel)];
        x = PS(i, 0x9328) + FrameSize(i, 0) / 2 - 5;
        y = PS(i, 0x932E) - 5;
    };
    int x = 0, y = 0;
    aim(x, y);
    while (true) {
        if (!choosing) {
            UseItemOn(draw_order_[static_cast<std::size_t>(sel)]);
            --state_.Mem8(0x7EA38 + item_list_[static_cast<std::size_t>(items_.index)]);
            return true;
        }
        PlayMenuAni(x, y, 2);
        DrawGauges();
        Present();
        if (key == 0x01) {
            Sfx(5);
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            Sfx(0);
            choosing = false;
        } else if (key == 0x48 || key == 0x4B) {
            Sfx(0);
            idle = 0;
            if (--sel < 0) {
                sel = static_cast<int>(pc_.size()) - 1;
            }
        } else if (key == 0x4D || key == 0x50) {
            Sfx(0);
            idle = 0;
            if (++sel >= static_cast<int>(pc_.size())) {
                sel = 0;
            }
        } else if (++idle > 100 && pc_.size() < 2) {
            choosing = false;
        }
        if (IdleWhileChoosing(choosing)) {
            return true;
        }
        key = Key();
        aim(x, y);
    }
}

// 0x00057187: 아이템을 쓰는 몸짓, 효과 (0x00055DD8), 효과 애니와 숫자
void Battle::UseItemOn(int t) {
    PanelDown();
    SetPI(pc_turn_, 8, PI(pc_turn_, 0x0C));
    SetPI(pc_turn_, 0x0C, 8);
    SceneWithPanel();
    DrawParty();
    DrawGauges();
    Present();
    SetI32(PAni(pc_turn_) + 2, 0);
    Sfx(0x10);
    busy_[static_cast<std::size_t>(pc_turn_)] = 1;
    while (busy_[static_cast<std::size_t>(pc_turn_)] != 0) {
        AdvanceAniOf(pc_turn_);
        DrawParty();
        DrawGauges();
        Present();
    }
    const int item = item_list_[static_cast<std::size_t>(items_.index)];
    const std::uint8_t* rec = e_.ItemRecord(item);
    const int value = ItemEffect(rec ? rec[0x18] : 0, t, item);
    // 원본은 효과 애니 번호를 목록의 칸 번호로 읽는다 (아이템 번호가 아니라)
    const std::uint8_t* anim_rec = e_.ItemRecord(items_.index);
    const int anim = anim_rec ? anim_rec[0x1B] : 0xFF;
    int x = 0, y = 0;
    if (anim == 0xFF) {
        x = (FrameSize(t, 0) >> 1) + PS(t, 0x9328) - 5;
        y = (FrameSize(t, 1) >> 1) + PS(t, 0x932A) - 7;
        SceneWithPanelParty();
        Unimplemented("item effect animation 0xFF (the original plays memory past EFFECT.ANI)");
    } else {
        SetI32(EffectAni(anim) + 2, 0);
        bool done = false;
        if (anim == 7) {
            x = (FrameSize(t, 0) >> 1) - 5;
            y = FrameSize(t, 1) - 0x2D;
        } else {
            x = (FrameSize(t, 0) >> 1) - 5;
            y = (FrameSize(t, 1) >> 1) - 7;
            done = value == 0;
        }
        x += PS(t, 0x9328);
        y += PS(t, 0x932A);
        SceneWithPanelParty();
        while (!done) {
            DrawGauges();
            done = PlayEffect(x, y, anim);
            Present();
        }
    }
    if (value != 0) {
        SceneWithPanelParty();
        ShowNumber(x, y, number_color_, value);
    }
}

// 0x00055DD8: 아이템 효과 (+0x18). 보이는 숫자 (회복량) 를 돌려준다.
int Battle::ItemEffect(int kind, int t, int item) {
    const std::uint8_t* rec = e_.ItemRecord(item);
    const int amount = rec ? S16(rec + 0x19) : 0;
    const auto hp_bar = [&] { SetPI(t, 0x9344, BarLength(PU(t, 0x936B), PU(t, 0x936D))); };
    const auto mp_bar = [&] { SetPI(t, 0x9348, BarLength(PU(t, 0x936F), PU(t, 0x9371))); };
    const auto boost = [&](int base, int total, int cap) {
        const int b = PU(t, base);
        int v = PU(t, total) + b + b / 2;
        SetP16(t, total, v);
        if (PU(t, total) > cap) {
            SetP16(t, total, cap);
        }
    };
    int shown = 0;
    switch (kind) {
        case 1:  // 체력 회복
            shown = amount;
            if (PU(t, 0x936D) < shown + PU(t, 0x936B)) {
                shown = PU(t, 0x936D) - PU(t, 0x936B);
                SetP16(t, 0x936B, PU(t, 0x936D));
            } else {
                SetP16(t, 0x936B, PU(t, 0x936B) + amount);
            }
            hp_bar();
            number_color_ = 0x48;
            break;
        case 2:  // 마력 회복
            shown = amount;
            if (PU(t, 0x9371) < shown + PU(t, 0x936F)) {
                shown = PU(t, 0x9371) - PU(t, 0x936F);
                SetP16(t, 0x936F, PU(t, 0x9371));
            } else {
                SetP16(t, 0x936F, PU(t, 0x936F) + amount);
            }
            mp_bar();
            number_color_ = 0x87;
            break;
        case 3:  // 체력 모두
            shown = PU(t, 0x936D) - PU(t, 0x936B);
            SetP16(t, 0x936B, PU(t, 0x936D));
            hp_bar();
            number_color_ = 0x48;
            break;
        case 4:  // 체력·마력 모두
            shown = PU(t, 0x936D) - PU(t, 0x936B);
            SetP16(t, 0x936B, PU(t, 0x936D));
            hp_bar();
            number_color_ = 0x48;
            if (shown == 0) {
                shown = PU(t, 0x9371) - PU(t, 0x936F);
            }
            SetP16(t, 0x936F, PU(t, 0x9371));
            mp_bar();
            break;
        case 5:  // 돌 풀기
            if (P(t)[0x93E3] == 2) {
                target_ = t;
                PartySpell(13);
            }
            break;
        case 6:  // 독 풀기
            if (P(t)[0x93E3] == 3) {
                target_ = t;
                PartySpell(14);
            }
            break;
        case 7:  // 상태 4 풀기
            if (P(t)[0x93E3] == 4) {
                P(t)[0x93E3] = 1;
                SetPI(t, 8, 0);
                SetPI(t, 0x0C, 0);
            }
            break;
        case 8:  // 모든 상태 풀기
            if (P(t)[0x93E3] == 2) {
                target_ = t;
                PartySpell(13);
            } else if (P(t)[0x93E3] == 3) {
                target_ = t;
                PartySpell(14);
            } else if (P(t)[0x93E3] == 4) {
                P(t)[0x93E3] = 1;
                SetPI(t, 8, 0);
                SetPI(t, 0x0C, 0);
                hp_bar();
                mp_bar();
            }
            break;
        case 9:  // 되살리기 (최대 체력의 1/4)
            if (P(t)[0x93E3] == 5) {
                SetPI(t, 0, 0);
                P(t)[0x93E3] = 1;
                SetPI(t, 8, 0);
                SetPI(t, 0x0C, 0);
                SetP16(t, 0x936B, PU(t, 0x936D) >> 2);
                SetP16(t, 0x9328, PS(t, 0x932C));
                SetP16(t, 0x932A, PS(t, 0x932E));
                shown = PU(t, 0x936B);
                hp_bar();
                mp_bar();
                number_color_ = 0x48;
            }
            break;
        case 10:  // 체력 100, 독도 푼다
            shown = 100;
            if (PU(t, 0x936D) < PU(t, 0x936B) + 100) {
                shown = PU(t, 0x936D) - PU(t, 0x936B);
                SetP16(t, 0x936B, PU(t, 0x936D));
            } else {
                SetP16(t, 0x936B, PU(t, 0x936B) + 100);
            }
            hp_bar();
            if (P(t)[0x93E3] == 3) {
                target_ = t;
                PartySpell(14);
            }
            number_color_ = 0x48;
            break;
        case 0x0B: boost(0x9373, 0x9375, 5000); break;  // 공격력
        case 0x0C: boost(0x9377, 0x9379, 5000); break;  // 방어력
        case 0x0D: boost(0x937F, 0x9381, 5000); break;  // 마법력
        case 0x0E: boost(0x937B, 0x937D, 400); break;   // 민첩성
        case 0x0F:
            boost(0x9373, 0x9375, 5000);
            boost(0x9377, 0x9379, 5000);
            break;
        case 0x10:
            boost(0x9373, 0x9375, 5000);
            boost(0x9377, 0x9379, 5000);
            boost(0x937F, 0x9381, 5000);
            boost(0x937B, 0x937D, 400);
            break;
        case 0x11:  // 경험치
            if (0 < PI(t, 0x9367)) {
                SetPI(t, 0x9367, PI(t, 0x9367) - amount);
            }
            break;
        case 0x12:
            SetP16(t, 0x938B, PU(t, 0x938B) + amount);
            if (PU(t, 0x938B) > 5000) {
                SetP16(t, 0x938B, 5000);
            }
            break;
        case 0x13:  // 일격값
            if (PU(t, 0x9387) < 10) {
                const int diff = PS(t, 0x9389) - PS(t, 0x9387);
                SetP16(t, 0x9387, PU(t, 0x9387) + 1);
                SetP16(t, 0x9389, PS(t, 0x9387) + diff);
            }
            break;
        case 0x14:  // 회피값
            if (PU(t, 0x9383) < 10) {
                const int diff = PS(t, 0x9385) - PS(t, 0x9383);
                SetP16(t, 0x9383, PU(t, 0x9383) + 1);
                SetP16(t, 0x9385, PS(t, 0x9383) + diff);
            }
            break;
        default:
            break;
    }
    return shown;
}

// 0x000579EE: 몬스터를 살피는 아이템 (0x1B). 100 틱 가만히 있으면 (몬스터가 하나일 때) 저절로 고른다.
bool Battle::ScanTarget() {
    bool choosing = true;
    int idle = 0;
    int key = Key();
    menu_mode_ = 9;
    CopyBackground();  // 0x0005DB90
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    AliveMonsters();
    int sel = FirstTarget();
    int x = 0, y = 0;
    const auto aim = [&] {
        const int m = mon_alive_[static_cast<std::size_t>(sel)];
        x = S16(M(m) + 0x24) + S16(M(m) + 0x89);
        y = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    };
    aim();
    while (true) {
        if (!choosing) {
            Scan(mon_alive_[static_cast<std::size_t>(sel)]);
            --state_.Mem8(0x7EA38 + item_list_[static_cast<std::size_t>(items_.index)]);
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
            Sfx(0);
            choosing = false;
        } else if (key == 0x48 || key == 0x4B) {
            Sfx(0);
            idle = 0;
            if (--sel < 0) {
                sel = mon_alive_n_ - 1;
            }
            aim();
        } else if (key == 0x4D || key == 0x50) {
            Sfx(0);
            idle = 0;
            if (++sel >= mon_alive_n_) {
                sel = 0;
            }
            aim();
        } else if (++idle > 100 && mon_alive_n_ < 2) {
            choosing = false;
        }
        key = Key();
        if (key == 0) {
            if (IdleWhileChoosing(choosing)) {
                return true;
            }
            if (sel >= mon_alive_n_) {
                sel = 0;
                aim();
            }
        }
    }
}

// 0x000578C1: 아이템 몸짓 뒤 0x000574CC
void Battle::Scan(int m) {
    PanelDown();
    SetPI(pc_turn_, 8, PI(pc_turn_, 0x0C));
    SetPI(pc_turn_, 0x0C, 8);
    Sfx(0x10);
    SceneWithPanel();
    DrawParty();
    DrawGauges();
    Present();
    SetI32(PAni(pc_turn_) + 2, 0);
    busy_[static_cast<std::size_t>(pc_turn_)] = 1;
    while (busy_[static_cast<std::size_t>(pc_turn_)] != 0) {
        AdvanceAniOf(pc_turn_);
        DrawParty();
        DrawGauges();
        Present();
    }
    target_ = m;
    ScanEffect();
}

// 0x000574CC (마법 31 스캔과 같다): 효과 7, 대상 몬스터의 체력·마력·레벨
void Battle::ScanEffect() {
    const int m = target_;
    SceneWithPanelParty();
    int x = S16(M(m) + 0x24) + S16(M(m) + 0x89);
    int y = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    SetI32(EffectAni(7) + 2, 0);
    Sfx(0x11);
    for (bool done = false; !done;) {
        done = PlayEffect(x, y, 7);
        Present();
    }
    x = S16(M(m) + 0x24) - 3 + S16(M(m) + 0x89);
    y = S16(M(m) + 0x26) - 0x0C + S16(M(m) + 0x8B);
    char hp[24], mp[24], lv[24];
    std::snprintf(hp, sizeof(hp), "HP:%d", MI(m, 0x4F));
    std::snprintf(mp, sizeof(mp), "MP:%d", MI(m, 0x57));
    std::snprintf(lv, sizeof(lv), "LEVEL:%d", M(m)[0x7B]);
    SceneDeath(static_cast<int>(mon_.size()));
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        const int o = static_cast<int>(n);
        if (MI(o, 0x10) == 0) {
            continue;
        }
        const std::uint8_t* spr = mon_[n].sprite + 4;
        if (o == m) {
            video::DrawPlanarSpriteRemapped(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), spr, e_.shade, D());
        } else {
            video::DrawPlanarSprite(e_.Vga(), S16(M(o) + 0x24), S16(M(o) + 0x26), spr, D());
        }
    }
    e_.DrawTextShadow(x, y, hp, 0xD3, D());
    e_.DrawTextShadow(x, y + 0x10, mp, 0xD3, D());
    e_.DrawTextShadow(x, y + 0x20, lv, 0xD3, D());
    Present();
    e_.Delay(3);
}

// ---------------------------------------------------------------------------
// 오른쪽: 마법

// 0x0005310D: 장착한 구슬의 마법 중 구슬 레벨로 쓸 수 있는 것 (+0x1C 가 레벨 이하)
void Battle::BuildOrbSpells() {
    orb_list_.count = 0;
    const int i = pc_turn_;
    orb_ = P(i)[0x938E];
    if (orb_ == 0 || orb_ >= 0x0D) {
        return;
    }
    --orb_;
    if (P(i)[0x93CB + orb_] == 0) {
        return;
    }
    const int level = P(i)[0x938F + orb_];
    for (int k = 0; k < kOrbSpellCount[orb_]; ++k) {
        const int spell = kOrbFirstSpell[orb_] + k;
        const std::uint8_t* rec = e_.MagicRecord(spell);
        if (rec && rec[0x1C] <= level) {
            orb_spells_[static_cast<std::size_t>(orb_list_.count++)] = static_cast<std::uint8_t>(spell);
        }
    }
}

// 0x00053015: 배운 마법 (+0x93EA 비트, 구슬 마법 0x22~0x43 은 빼고). 마력이 0 이면 없다.
void Battle::BuildLearnedSpells() {
    learned_list_.count = 0;
    const int i = pc_turn_;
    if (PU(i, 0x936F) == 0) {
        return;
    }
    for (int byte = 0; byte < 0x0B; ++byte) {
        int bits = P(i)[0x93EA + byte];
        for (int bit = 0; bit < 8; ++bit, bits >>= 1) {
            const int spell = byte * 8 + bit;
            if (spell >= 0x22 && spell <= 0x43) {
                continue;
            }
            if (spell > 0x56) {
                break;
            }
            if (bits & 1) {
                learned_spells_[static_cast<std::size_t>(learned_list_.count++)] = static_cast<std::uint8_t>(spell);
            }
        }
    }
}

// 0x000551EE: 십자판 0x05. 왼쪽 구슬 마법, 오른쪽 배운 마법, 아래 소환수.
bool Battle::Magic() {
    BuildSummons();
    BuildOrbSpells();
    BuildLearnedSpells();
    if (learned_list_.count == 0 && summon_count_ == 0 && orb_list_.count == 0) {
        Sfx(5);
        SceneStatus();
        return false;
    }
    menu_mode_ = 2;
    Sfx(0);
    MenuAniForward(0x1B, 5);
    int key = Key();
    SceneCross(0x4B);
    const int guard = P(pc_turn_)[0];
    SetPI(pc_turn_, 0, 0);
    bool open = true;
    while (open) {
        DrawGauges();
        Present();
        if (key == 0x01) {
            SetPI(pc_turn_, 0, guard);
            Sfx(5);
            MenuAniBack(0x1B, 5);
            return false;
        }
        if (key == 0x48) {
            MenuAniForward(0x1B, 0x0D);
            SceneCross(0x4B);
        } else if (key == 0x4B || key == 0x4D) {
            if (P(pc_turn_)[0x93E3] == 4) {
                MenuAniForward(0x1B, 0x0D);  // 상태 4 는 마법을 쓸 수 없다
                SceneCross(0x4B);
            } else if (key == 0x4B ? OrbMagic() : LearnedMagic()) {
                open = false;
            } else {
                SceneCross(0x4B);
                menu_mode_ = 2;
            }
        } else if (key == 0x50) {
            if (Summon()) {
                open = false;
            } else {
                menu_mode_ = 2;
                SceneCross(0x4B);
            }
        }
        if (open) {
            mon_turn_ = ReadyMonster();
        }
        MonsterTurn();
        if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
            PanelDown();
            break;
        }
        UpdateBars();
        key = Key();
    }
    chosen_spell_ = 0xFF;
    SetPI(pc_turn_, 0x0C, PI(pc_turn_, 8));
    return true;
}

// 마법 목록 공통 (0x00054BB7 / 0x0005441B). 고른 마법을 대상 고르기와 함께 쓰면 true.
bool Battle::SpellList(bool orb) {
    GridList& g = orb ? orb_list_ : learned_list_;
    int key = Key();
    if (orb) {
        BuildOrbSpells();
    } else {
        BuildLearnedSpells();
    }
    if (g.count == 0) {
        MenuAniForward(0x1B, 0x0D);
        return false;
    }
    menu_mode_ = orb ? 3 : 5;
    Sfx(0);
    if (key == 0) {
        MenuAniForward(0x1B, orb ? 10 : 0x0C);
    }
    SceneList();
    if (g.count <= g.index) {
        g.page = g.row = g.col = 0;
    }
    const auto show = [&] {
        DrawGauges();
        DrawList(g, 4, !orb);
        PlayMenuAni(g.cx - 2, g.cy - 1, 0x10);
        Present();
    };
    show();
    bool open = true;
    while (open) {
        if (key == 0x01) {
            Sfx(5);
            MenuAniBack(0x1B, orb ? 0x0B : 0x0C);
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            const int spell = g.spell(g.index);
            if (!g.affordable(g.index)) {
                Sfx(0x0E);
            } else {
                Sfx(0);
                chosen_spell_ = spell;
                if (CastChosen(orb)) {
                    open = false;
                } else {
                    menu_mode_ = 5;
                    SceneList();
                }
            }
        } else {
            MoveList(g, key, !orb);
        }
        if (open) {
            show();
            mon_turn_ = ReadyMonster();
        }
        MonsterTurn();
        if (pc_alive_n_ == 0 || P(pc_turn_)[0x93E3] == 5 || mon_alive_n_ == 0) {
            PanelDown();
            // 원본은 여기서 고른 마법을 지워, 마지막 몬스터를 쓰러뜨린 마법은 기운·마력을 쓰지 않고 구슬
            // 경험치와 마법 사용 횟수도 쌓지 않는다(원본 버그). 포트는 마법을 이미 썼으면(open == false)
            // 그대로 값을 치른다. 고르는 동안 전투가 끝났으면 원본처럼 아무것도 하지 않는다.
            if (open) {
                chosen_spell_ = 0xFF;
            }
            break;
        }
        UpdateBars();
        key = Key();
    }
    if (chosen_spell_ == 0xFF) {
        return true;
    }
    const std::uint8_t* rec = e_.MagicRecord(chosen_spell_);
    const int cost = rec ? rec[0x19] : 0;
    const int i = pc_turn_;
    if (orb) {
        // 구슬 기운을 쓰고 구슬 경험치를 쌓는다. 다 차면 구슬 레벨이 오르고 최대 기운이 레벨 x 20 이 된다.
        std::uint8_t& energy = P(i)[0x93CB + orb_];
        if (!e_.CheatOn(Cheat::kInfiniteMp)) {
            energy = static_cast<std::uint8_t>(energy < cost ? 0 : energy - cost);
        }
        const int rate = (pc_turn_ < 11 ? kOrbRate[pc_turn_][orb_] : 0) * (e_.CheatOn(Cheat::kOrbExp) ? 16 : 1);
        const int need = PI(i, 0x939B + orb_ * 4);
        if (need < rate * cost) {
            std::uint8_t& level = P(i)[0x938F + orb_];
            if (level < 10) {
                ++level;
            }
            SetPI(i, 0x939B + orb_ * 4, kOrbExp[level]);
            P(i)[0x93D7 + orb_] = static_cast<std::uint8_t>(level * 0x14);
        } else {
            SetPI(i, 0x939B + orb_ * 4, need - cost * rate);
        }
    } else {
        if (!e_.CheatOn(Cheat::kInfiniteMp)) {
            SetP16(i, 0x936F, PU(i, 0x936F) < cost ? 0 : PU(i, 0x936F) - cost);
        }
        SetP16(i, 0x938B, PU(i, 0x938B) + cost);
    }
    return true;
}

// 고른 마법(chosen_spell_)을 대상 종류(+0x1B)에 맞게 쓴다. 대상 고르기를 물리면 false.
bool Battle::CastChosen(bool orb) {
    const std::uint8_t* rec = e_.MagicRecord(chosen_spell_);
    switch (rec ? rec[0x1B] : 0) {
        case 0: CastOnSelf(); return true;
        case 1: return CastOnEnemy();
        case 2: return CastOnAllEnemies();
        case 3: return CastOnAlly();
        case 4: return CastOnAllAllies();
        case 5:
            if (orb) {
                CastNoTarget();
                return true;
            }
            return false;  // 배운 마법 목록에는 5 가 없다
        default: return true;
    }
}

bool Battle::OrbMagic() { return SpellList(true); }
bool Battle::LearnedMagic() { return SpellList(false); }

// 0x00053977: 자신에게
void Battle::CastOnSelf() {
    PanelDown();
    CastPose(9);
    PartySpell(chosen_spell_);
    MonsterDeaths(2);
    AliveMonsters();
}

// 0x000539C4: 동료 모두에게
bool Battle::CastOnAllAllies() {
    PanelDown();
    CastPose(9);
    PartySpell(chosen_spell_);
    return true;
}

// 0x00053353: 대상 없이
void Battle::CastNoTarget() {
    PanelDown();
    CastPose(CastSet());
    PartySpell(chosen_spell_);
    MonsterDeaths(2);
    AliveMonsters();
}

// 0x00053A04: 몬스터 하나
bool Battle::CastOnEnemy() {
    bool choosing = true;
    int key = Key();
    menu_mode_ = 9;
    CopyBackground();  // 0x0005DB90
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    AliveMonsters();
    int sel = FirstTarget();
    int x = 0, y = 0;
    const auto aim = [&] {
        const int m = mon_alive_[static_cast<std::size_t>(sel)];
        x = S16(M(m) + 0x24) + S16(M(m) + 0x89);
        y = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
    };
    aim();
    while (true) {
        if (!choosing) {
            PanelDown();
            target_ = mon_alive_[static_cast<std::size_t>(sel)];
            if (chosen_spell_ != 0x2C) {
                CastPose(CastSet());
            }
            PartySpell(chosen_spell_);
            MonsterDeaths(2);
            AliveMonsters();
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
            aim();
        } else if (key == 0x4D || key == 0x50) {
            Sfx(0);
            if (++sel >= mon_alive_n_) {
                sel = 0;
            }
            aim();
        }
        if (IdleWhileChoosing(choosing)) {
            return true;
        }
        if (sel >= mon_alive_n_) {
            sel = 0;
            aim();
        }
        key = Key();
    }
}

// 0x00053E28: 몬스터 모두 (손가락이 모두에게). 50 틱 가만히 있으면 저절로 쓴다.
bool Battle::CastOnAllEnemies() {
    bool choosing = true;
    int idle = 0;
    int key = Key();
    menu_mode_ = 9;
    CopyBackground();  // 0x0005DB90
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    AliveMonsters();
    while (true) {
        if (!choosing) {
            PanelDown();
            CastPose(CastSet());
            PartySpell(chosen_spell_);
            MonsterDeaths(2);
            AliveMonsters();
            return true;
        }
        for (int n = 0; n < mon_alive_n_; ++n) {
            const int m = mon_alive_[static_cast<std::size_t>(n)];
            const int x = S16(M(m) + 0x89) + S16(M(m) + 0x24);
            const int y = S16(M(m) + 0x26) + S16(M(m) + 0x8B);
            e_.DrawTextShadow(x - 10, y - 0x11, RecordName(M(m) + 0x34), 0x50, D());
            PlayMenuAni(x, y, 1);
        }
        DrawGauges();
        Present();
        if (key == 0x01) {
            return false;
        }
        if (key == 0x1C || key == 0x39) {
            choosing = false;
        } else if (idle++ > 0x32) {
            choosing = false;
        }
        if (IdleWhileChoosing(choosing)) {
            return true;
        }
        key = Key();
    }
}

// 0x000533EE: 동료 하나 (마법 0x20 은 동료 6 만 쓴다)
bool Battle::CastOnAlly() {
    if (chosen_spell_ == 0x20 && PI(pc_turn_, 4) != 6) {
        Sfx(5);
        return false;
    }
    bool choosing = true;
    int key = Key();
    menu_mode_ = 8;
    CopyBackground();  // 0x0005DB90
    DrawMonsters();
    DrawParty();
    DrawPanel(8);
    DrawGauges();
    Keep();
    WaitShown();
    int sel = 0;
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        if (draw_order_[n] == pc_turn_) {
            sel = static_cast<int>(n);
            break;
        }
    }
    int x = 0, y = 0;
    const auto aim = [&] {
        const int i = draw_order_[static_cast<std::size_t>(sel)];
        x = PS(i, 0x9328) + FrameSize(i, 0) / 2 - 5;
        y = PS(i, 0x932A) + FrameSize(i, 1) - 0x2D;
    };
    aim();
    while (choosing) {
        PlayMenuAni(x, y, 2);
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
                sel = static_cast<int>(pc_.size()) - 1;
            }
            aim();
        } else if (key == 0x4D || key == 0x50) {
            Sfx(0);
            if (++sel >= static_cast<int>(pc_.size())) {
                sel = 0;
            }
            aim();
        }
        if (IdleWhileChoosing(choosing)) {
            return true;
        }
        key = Key();
    }
    PanelDown();
    target_ = draw_order_[static_cast<std::size_t>(sel)];
    CastPose(chosen_spell_ == 0x20 && PI(pc_turn_, 4) == 6 ? 0x0F : 9);
    PartySpell(chosen_spell_);
    return true;
}

// 0x0002D952: 가진 소환수 목록 (명령은 battle_summon.cpp)
void Battle::BuildSummons() {
    summon_count_ = 0;
    for (int k = 0; k < 7; ++k) {
        if (state_.Mem8(0x80AFC + static_cast<std::uint32_t>(k) * 0x2E) != 0) {
            summon_list_[static_cast<std::size_t>(summon_count_++)] = static_cast<std::uint8_t>(k);
        }
    }
}

// ---------------------------------------------------------------------------
// 몬스터 마법

// 0x0005C006: 마법 이름 판, 효과 (0x00071C98 표), 마력 소모, 쓰러진 동료
void Battle::MonsterMagic() {
    const int spell = monster_spell_;
    const std::uint8_t* rec = e_.MagicRecord(spell);
    SceneWithPanelParty();
    video::DrawPlanarSprite(e_.Vga(), 100, 0x3C, MenuSprite(0x4E) + 4, D());
    const std::string name = RecordName(rec);
    e_.DrawTextShadow(static_cast<int>(name.size() >> 1) * -8 + 0xAE, 0x44, name, 0x50, D());
    e_.Flip();
    e_.Delay(2);
    SceneDeath(static_cast<int>(mon_.size()));
    const int t = target_;
    // 원본은 대상이 동료가 아니어도 (회복 마법은 몬스터를 고른다) 동료 표의 그 칸을 읽는다. 표 밖이라
    // 원본에서는 쓰레기 값을 읽고 지나가지만 포트에서는 정의되지 않은 동작이므로 동료일 때만 본다.
    if (t >= 0 && t < static_cast<int>(pc_.size()) && P(t)[0x93E3] == 2) {
        const int h = FrameSize(t, 1);
        ShowNumber(PS(t, 0x9328) + (FrameSize(t, 0) >> 1), h + PS(t, 0x932A) - 0x2D, 0, 0);
        return;
    }
    MonsterSpell(spell);
    const int cost = rec ? rec[0x19] : 0;
    const int m = mon_turn_;
    const int field = (spell < 0x22 || spell > 0x4D) ? 0x57 : 0x5F;
    SetMI(m, field, MI(m, field) < cost ? 0 : MI(m, field) - cost);
    for (int n = 0; n < pc_alive_n_; ++n) {
        const int i = pc_alive_[static_cast<std::size_t>(n)];
        if (PU(i, 0x936B) != 0) {
            continue;
        }
        SetPI(i, 0x0C, 5);
        SceneWithPanel();
        SetI32(PAni(i) + 2, 0);
        busy_[static_cast<std::size_t>(i)] = 1;
        while (busy_[static_cast<std::size_t>(i)] != 0) {
            DrawParty();
            DrawGauges();
            Present();
            AdvanceAniOf(i);
        }
        Fallen(i);
        SetPI(i, 0x0C, 10);
        P(i)[0x93E3] = 5;
        if (PI(i, 0x18) == 0) {
            if ((P(i)[0x93E8] == 0x94 || P(i)[0x93E9] == 0x94) && Rand(10) < PU(i, 0x9389)) {
                const int panel = panel_y_;
                target_ = i;
                panel_y_ = 0x21;
                PartySpell(11);
                AliveParty();
                panel_y_ = panel;
            } else {
                SetPI(i, 8, 10);
            }
        } else {
            const int panel = panel_y_;
            target_ = i;
            panel_y_ = 0x21;
            PartySpell(11);
            AliveParty();
            SetPI(i, 0x18, 0);
            panel_y_ = panel;
        }
    }
}

}  // namespace protocoss::game

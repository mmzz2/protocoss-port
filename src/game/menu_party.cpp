// 필드 메뉴: 동료 고르기, 상태, 장비, 마법 (PROTOCOS.EXE 0x00014DA8 ~ 0x0001B2F8 부근). menu.h 참고.
//
// 동료 기록 (0x0007EB10 + n x 0x99) 에서 쓰는 칸:
//   +0x00 이름 (10바이트)  +0x0A 함께 다님  +0x0B 다음 레벨까지 경험치 (u32)
//   +0x0F 체력 +0x11 최대 체력 +0x13 마력 +0x15 최대 마력 (u16)
//   +0x17 / +0x19, +0x1B / +0x1D, +0x1F / +0x21, +0x23 / +0x25, +0x27 / +0x29, +0x2B / +0x2D
//         능력치 6개의 기본값 / 장비를 더한 값 (u16)
//   +0x2F (u16)  +0x31 레벨  +0x32 장착한 구슬 번호 (1~12, 0 = 없음)
//   +0x6F 구슬 12개의 현재 기운, +0x7B 최대 기운  +0x87 상태 (1 보통, 2~5 이상)
//   +0x88 장비 6칸 (무기 번호, 0xFF = 없음: 머리, 몸, 오른손, 왼손, 장신구 둘)  +0x8E 아는 마법 비트 (11바이트)
// 무기 기록 (WEAPON.LST, 84바이트): +0x00 이름, +0x15 아이콘(COMMON.IMG), +0x17+n 동료 n 이 쓸 수 있음,
//   +0x22 종류 (0 머리, 1 몸, 2 오른손, 3 왼손, 4 장신구, 5 양손), +0x23 능력치 보정 (s16 x 8).
//   번호 0xA3 이상은 구슬이다.
#include <cstdint>
#include <cstdio>
#include <string>

#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/menu.h"

namespace protocoss::game {

namespace {

constexpr int kBackground = 0x60;
constexpr int kStatusPanel = 0xE5;
constexpr int kSlash = 0xE6;
constexpr int kEquipPanel = 0xE8;
constexpr int kEquipColumn = 0xE9;   // + 칸 (0~2)
constexpr int kEquipCursor = 0xEC;   // + 깜빡임 (0~2)
constexpr int kMagicPanel = 0x104;
constexpr int kMagicTarget = 0x105;
constexpr int kCastEffect = 0x106;   // + 프레임 (0~12)
constexpr int kCardFrame = 0x6A;
constexpr int kCardLit = 0x6B;
constexpr int kCardShadow = 0x6C;
constexpr int kOrbGauge = 0x6D;      // + (구슬 - 1) x 10 + 칸 (0~9)
constexpr int kMoneyMark = 0x35;

constexpr std::uint8_t kWalkFrame[12] = {0, 1, 0, 2, 3, 4, 3, 5, 6, 7, 6, 8};  // 0x00071588

// 장비 아이콘 자리 (0x00014DA8): [장비 화면, 상태 화면] x 6칸
constexpr int kIconPos[2][6][2] = {
    {{0x3C, 0x38}, {0x3C, 0x5C}, {0x1E, 0x69}, {0x5B, 0x69}, {0x22, 0x88}, {0x56, 0x88}},
    {{0xD1, 0x7E}, {0xD1, 0xA0}, {0xB3, 0xAF}, {0xEF, 0xAF}, {0x11A, 0x83}, {0x11A, 0xAB}},
};

// 능력치 6개의 "장비를 더한 값" 칸
constexpr std::uint32_t kStat[6] = {0x19, 0x1D, 0x21, 0x25, 0x29, 0x2D};

// 구슬 기운 칸 (0~9): 현재 / 최대 x 100 을 버림하고 10 으로 나눈다
int GaugeCell(int now, int max) {
    if (max == 0) {
        return 0;  // 원본은 0 으로 나눠 FPU 의 부정값이 된다 (나오지 않는 경우)
    }
    const int percent = static_cast<int>(static_cast<double>(now) / static_cast<double>(max) * 100.0);
    return percent / 10 > 9 ? 9 : percent / 10;
}

int Trunc(double v) { return static_cast<int>(v); }  // __CHP (0x00067C7E): 0 쪽으로 버림

}  // namespace

// ---------------------------------------------------------------------------
// 동료 고르기 (0x0001AE4C 상태, 0x00016B48 장비, 0x00018BD0 마법) 와 그리드 (0x0001A034)

int Menu::PickMember(int mode) {
    if (mode == 0) {
        e_.ClearKeys();
    }
    int row = 0, col = 0;
    int key = 0;
    while (true) {
        int sel = col + row * 3;
        if (sel > count_ - 1) {
            sel = count_ - 1;
            col = sel % 3;
            row = sel / 3;
        }
        DrawPartyGrid(sel, mode == 0);
        key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        const bool enter = key == 0x1C || (mode == 0 && key == 0x39);
        if (enter) {
            int next = sel;
            if (mode == 0) {
                Sfx(8);
                next = Status(sel);
            } else if (mode == 1) {
                Sfx(8);
                next = Equip(sel);
            } else if (M8(PartyId(sel), 0x87) == 5) {
                Sfx(0x0D);
                continue;
            } else {
                Sfx(8);
                next = Magic(sel);
            }
            col = next % 3;
            row = next / 3;
        } else if (key == 0x48) {
            Sfx(0x0C);
            if (--row < 0) {
                row = 0;
            }
        } else if (key == 0x4B) {
            Sfx(0x0C);
            if (--col < 0) {
                col = 0;
            }
        } else if (key == 0x4D) {
            Sfx(0x0C);
            if (++col > 2) {
                col = 2;
            }
        } else if (key == 0x50) {
            Sfx(0x0C);
            if (++row > 1) {
                row = 1;
            }
        }
    }
    return key;
}

void Menu::DrawPartyGrid(int sel, bool info) {
    int x = 0x22, y = 0x31;
    for (int i = 0; i < count_; ++i) {
        DrawMemberCard(x, y, i, i == sel);
        if (i == 2) {
            x = 0x22;
            y += 0x58;
        } else {
            x += 100;
        }
    }
    if (info) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d", static_cast<int>(state_.Mem32(0x7B86C)));
        e_.DrawDigits(0xFC, 0x9B, buf, D());
        std::snprintf(buf, sizeof(buf), "%02d", static_cast<int>(state_.Mem32(0x7B874)));
        e_.DrawDigits(0x111, 0x9B, buf, D());
        const std::string money = std::to_string(state_.Mem32(0x7EA34));
        e_.DrawDigits(0xFC, 0xB9, money, D());
        Image((static_cast<int>(money.size()) + 1) * 8 + 0xF5, 0xB8, kMoneyMark);
    }
    Present();
}

const std::uint8_t* Menu::MemberFrame(int slot, int status) {
    int frame = anim_;
    switch (status) {
        case 2: e_.SelectShade(7); frame = 8; break;
        case 3: e_.SelectShade(3); break;
        case 4: e_.SelectShade(6); break;
        case 5: e_.SelectShade(2); frame = 8; break;
        default: break;
    }
    return sets_[static_cast<std::size_t>(slot)].Item(kWalkFrame[frame]);
}

// 0x00019A6C
void Menu::DrawMemberCard(int x, int y, int slot, bool selected) {
    if (selected) {
        e_.ShadeImage(x - 1, y - 3, kCardShadow, D());
        Image(x - 6, y - 9, kCardLit);
    }
    if (AnimTick()) {
        if (++anim_ > 0x0B) {
            anim_ = 8;
        }
    }
    const int id = PartyId(slot);
    const int status = M8(id, 0x87);
    const std::uint8_t* frame = MemberFrame(slot, status);
    if (status == 1) {
        video::DrawPlanarSprite(e_.Vga(), x, y + 0x0D, frame, D());
    } else {
        video::DrawPlanarSpriteRemapped(e_.Vga(), x, y + 0x0D, frame, e_.shade, D());
        e_.SelectShade(4);
    }
    Image(x + 0x1A, y, kCardFrame);
    const int values[5] = {M8(id, 0x31), M16(id, 0x0F), M16(id, 0x11), M16(id, 0x13), M16(id, 0x15)};
    const int dy[5] = {1, 0x0D, 0x1B, 0x27, 0x35};
    for (int i = 0; i < 5; ++i) {
        const std::string s = std::to_string(values[i]);
        e_.DrawDigits(x + 0x3D - static_cast<int>(s.size()) * 4, y + dy[i], s, D());
    }
    const int orb = M8(id, 0x32);
    if (orb != 0) {
        const int cell = GaugeCell(M8(id, 0x6F + orb - 1), M8(id, 0x7B + orb - 1));
        Image(x + 6, y, kOrbGauge + cell + (orb - 1) * 10);
    }
}

// ---------------------------------------------------------------------------
// 상태 (0x0001B028, 그리기 0x0001A640)

int Menu::Status(int slot) {
    e_.ClearKeys();
    Panel(kStatusPanel);
    int page = 0;  // 0 STATUS, 1 구슬, 2 소환수 (1·2 는 포트가 더한 화면, menu_info.cpp)
    int scroll = 0;
    while (true) {
        if (page == 0) {
            DrawStatus(PartyId(slot));
        } else if (page == 1) {
            DrawOrbInfo(PartyId(slot), scroll);
        } else {
            DrawSummonInfo();
        }
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x39 || key == 0x1C) {
            Sfx(0x0C);
            page = (page + 1) % 3;
            scroll = 0;
            if (page == 0) {
                Panel(kStatusPanel);
            } else {
                InfoPanel(page == 1 ? "ORB" : "SUMMON");
            }
            continue;
        }
        if (key == 0x4B) {
            Sfx(0x0C);
            if (--slot < 0) {
                slot = count_ - 1;
            }
            scroll = 0;
        } else if (key == 0x4D) {
            Sfx(0x0C);
            if (++slot > count_ - 1) {
                slot = 0;
            }
            scroll = 0;
        } else if (page == 1 && (key == 0x48 || key == 0x50)) {
            scroll += key == 0x48 ? -1 : 1;  // 구슬 화면 넘기기 (DrawOrbInfo 가 범위를 맞춘다)
        }
    }
    Panel(0x64);
    return slot;
}

void Menu::DrawStatus(int id) {
    e_.DrawPortrait(0x23, 0x2A, id, D());
    e_.DrawDigits(0x8C, 0x2B, std::to_string(M8(id, 0x31)), D());
    const auto pair = [&](int y, std::uint32_t now, std::uint32_t max) {
        const std::string a = std::to_string(M16(id, now));
        e_.DrawDigits(0x8C, y, a, D());
        const int w = static_cast<int>(a.size()) * 8;
        Image(w + 0x8C, y + 1, kSlash);
        e_.DrawDigits(w + 0x94, y, std::to_string(M16(id, max)), D());
    };
    pair(0x3D, 0x0F, 0x11);
    pair(0x4E, 0x13, 0x15);
    e_.DrawDigits(0xFE, 0x2B, std::to_string(state_.Mem32(Member(id, 0x0B))), D());
    const int orb = M8(id, 0x32);
    if (orb != 0) {
        const int cell = GaugeCell(M8(id, 0x6F + orb - 1), M8(id, 0x7B + orb - 1));
        Image(0x104, 0x3D, kOrbGauge + cell + (orb - 1) * 10);
    }
    e_.DrawDigits(0xFE, 0x4E, std::to_string(M16(id, 0x2F)), D());
    const std::uint32_t shown[6] = {0x19, 0x1D, 0x21, 0x25, 0x2D, 0x29};
    for (int i = 0; i < 6; ++i) {
        e_.DrawDigits(0x66, 0x7B + i * 0x0E, std::to_string(M16(id, shown[i])), D());
    }
    std::string name;
    for (std::uint32_t i = 0; i < 10 && M8(id, i) != 0; ++i) {
        name += static_cast<char>(M8(id, i));
    }
    e_.DrawTextShadow(0x78, 0x60, name, 0xD3, D());
    static constexpr std::uint32_t kStatusText[4] = {0x7058C, 0x70598, 0x705A4, 0x705B0};  // 상태 이상 2~5
    const int status = M8(id, 0x87);
    if (status >= 2 && status <= 5) {
        e_.DrawTextShadow(0xC3, 0x60, e_.OriginalString(kStatusText[status - 2]), 0xD3, D());
    }
    DrawEquipIcons(id, true);
    Present();
}

// 0x00014DA8
void Menu::DrawEquipIcons(int id, bool status_screen) {
    for (int k = 0; k < 6; ++k) {
        int x = kIconPos[status_screen ? 1 : 0][k][0];
        int y = kIconPos[status_screen ? 1 : 0][k][1];
        const int w = M8(id, 0x88 + static_cast<std::uint32_t>(k));
        if (w == 0xFF) {
            continue;
        }
        if (w >= 0xA3) {
            x += 4;
            y += 4;
        }
        e_.DrawPortrait(x, y, WeaponWord(w, 0x15) & 0xFFFF, D());
    }
}

// 0x0001A204: 장비를 더한 능력치를 다시 센다
void Menu::RecalcStats(int id) {
    for (int i = 0; i < 6; ++i) {
        SetM16(id, kStat[i], M16(id, kStat[i] - 2));
    }
    for (int k = 0; k < 4; ++k) {
        const int w = M8(id, 0x88 + static_cast<std::uint32_t>(k));
        if (w == 0xFF) {
            continue;
        }
        for (int i = 0; i < 6; ++i) {
            SetM16(id, kStat[i], static_cast<std::uint16_t>(M16(id, kStat[i]) + WeaponWord(w, 0x23 + 2 * i)));
        }
    }
    // 장신구 두 칸: 보정이 있는 능력치마다 앞 넷은 20%, 다섯째는 +1 (값이 4) 또는 +2, 여섯째는 +1
    for (int k = 4; k < 6; ++k) {
        const int w = M8(id, 0x88 + static_cast<std::uint32_t>(k));
        if (w == 0xFF || w >= 0xA3) {
            continue;
        }
        for (int i = 0; i < 8; ++i) {
            const int v = WeaponWord(w, 0x23 + 2 * i);
            if (v == 0) {
                continue;
            }
            if (i < 4) {
                const std::uint16_t now = M16(id, kStat[i]);
                SetM16(id, kStat[i], static_cast<std::uint16_t>(now + Trunc(now * 0.2)));
            } else if (i == 4) {
                SetM16(id, 0x29, static_cast<std::uint16_t>(M16(id, 0x29) + (v == 4 ? 1 : 2)));
            } else if (i == 5) {
                SetM16(id, 0x2D, static_cast<std::uint16_t>(M16(id, 0x2D) + 1));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 장비 (0x00016890)

int Menu::Equip(int slot) {
    Panel(kEquipPanel);
    int col = 0;
    int id = PartyId(slot);
    while (true) {
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C || key == 0x39) {
            Sfx(8);
            if (col == 0) {
                EquipSlots(slot);
            } else if (col == 1) {
                AutoEquip(id);
            } else {
                UnequipAll(id);
            }
        } else if (key == 0x48) {
            Sfx(0x0C);
            if (--slot < 0) {
                slot = count_ - 1;
            }
        } else if (key == 0x4B) {
            Sfx(0x0C);
            if (col > 0) {
                --col;
            }
        } else if (key == 0x4D) {
            Sfx(0x0C);
            if (col < 2) {
                ++col;
            }
        } else if (key == 0x50) {
            Sfx(0x0C);
            if (++slot >= count_) {
                slot = 0;
            }
        }
        id = PartyId(slot);
        DrawEquipColumn(col, slot);
    }
    Panel(0x66);
    return slot;
}

// 0x00014F84
void Menu::DrawEquipStats(int slot) {
    video::DrawPlanarSprite(e_.Vga(), 0x11, 0x34, sets_[static_cast<std::size_t>(slot)].Item(6), D());
    const int id = PartyId(slot);
    DrawEquipIcons(id, false);
    const int pos[6][2] = {{0x79, 0xAD}, {0x79, 0xBB}, {0x79, 0xC9}, {0x11E, 0xAD}, {0x11E, 0xBB}, {0x11E, 0xC9}};
    const std::uint32_t field[6] = {0x19, 0x1D, 0x21, 0x25, 0x2D, 0x29};
    for (int i = 0; i < 6; ++i) {
        e_.DrawDigitsRight(pos[i][0], pos[i][1], std::to_string(M16(id, field[i])), D());
    }
}

// 0x000151B8
void Menu::DrawEquipColumn(int col, int slot) {
    DrawEquipStats(slot);
    static constexpr int kPos[3][2] = {{0x3E, 0x23}, {0x94, 0x23}, {0xFA, 0x22}};
    Image(kPos[col][0], kPos[col][1], kEquipColumn + col);
    Present();
}

// 0x00016388: 장비 칸 고르기
void Menu::EquipSlots(int slot) {
    static constexpr int kUp[6] = {5, 0, 1, 1, 2, 3};
    static constexpr int kLeft[6] = {4, 2, 5, 2, 0, 4};
    static constexpr int kRight[6] = {1, 3, 3, 4, 5, 0};
    static constexpr int kDown[6] = {1, 2, 4, 5, 0, 0};
    int cur = 0;
    while (true) {
        DrawEquipSlotCursor(slot, cur);
        Present();
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C) {
            Sfx(8);
            ChooseEquipment(cur, slot);
        } else if (key == 0x48) {
            Sfx(0x0C);
            cur = kUp[cur];
        } else if (key == 0x4B) {
            Sfx(0x0C);
            cur = kLeft[cur];
        } else if (key == 0x4D) {
            Sfx(0x0C);
            cur = kRight[cur];
        } else if (key == 0x50) {
            Sfx(0x0C);
            cur = kDown[cur];
        }
    }
    anim_ = 8;
}

// 0x000156F8
void Menu::DrawEquipSlotCursor(int slot, int cur) {
    if (AnimTick()) {
        if (++anim_ > 2) {
            anim_ = 0;
        }
    }
    DrawEquipStats(slot);
    static constexpr int kPos[6][2] = {{0x3B, 0x37}, {0x3B, 0x5B}, {0x1D, 0x68}, {0x5A, 0x68}, {0x21, 0x86}, {0x55, 0x86}};
    Image(kPos[cur][0], kPos[cur][1], kEquipCursor + anim_);
}

// 0x000160D8: 한 칸의 장비를 빼고 목록에서 고른다
void Menu::ChooseEquipment(int cur, int slot) {
    const int id = PartyId(slot);
    const auto f = 0x88 + static_cast<std::uint32_t>(cur);
    const int worn = M8(id, f);
    if (worn != 0xFF) {
        if (worn == 0x9D) {
            field_.SetSpeed(1);  // 걸음이 빨라지는 장비 (0x0007E510)
        }
        ++WeaponCount(worn);
        if (worn > 0xA2) {
            SetM8(id, 0x32, 0);
        }
        SetM8(id, f, 0xFF);
    }
    RecalcStats(id);
    BuildEquipList(cur, id);
    anim_ = 0;
    int top = 0, row = 0;
    while (true) {
        DrawEquipSlotCursor(slot, cur);
        if (list_count_ != 0) {
            DrawEquipPreview(id, cur, list_[static_cast<std::size_t>(top + row)]);
        }
        DrawEquipList(top, row);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return;
        }
        if (key == 0x1C || key == 0x39) {
            if (list_count_ < 1) {
                Sfx(0x0D);
                return;
            }
            Sfx(8);
            if (TryEquip(id, cur, list_[static_cast<std::size_t>(top + row)])) {
                BuildEquipList(cur, id);
                if (list_count_ <= top + row) {
                    --row;
                }
                DrawEquipSlotCursor(slot, cur);
                if (list_count_ != 0) {
                    DrawEquipPreview(id, cur, list_[static_cast<std::size_t>(top + row)]);
                }
                DrawEquipList(top, row);
                return;
            }
        } else if (key == 0x48) {
            Sfx(0x0C);
            if (row < 1) {
                if (top > 0) {
                    --top;
                }
            } else {
                --row;
            }
        } else if (key == 0x50) {
            Sfx(0x0C);
            if (row < list_count_ - 1 && row < 3) {
                ++row;
            } else if (top + 3 < list_count_ - 1) {
                ++top;
            }
        }
    }
}

// 0x00015298
void Menu::BuildEquipList(int cur, int id) {
    int n = 0;
    for (int w = 0; w < 0xAF; ++w) {
        if (WeaponCount(w) == 0 || WeaponByte(w, 0x17 + id) == 0) {
            continue;
        }
        const int type = WeaponByte(w, 0x22);
        bool fits = false;
        switch (cur) {
            case 0:
            case 1: fits = type == cur; break;
            case 2: fits = type == 2 || type == 5; break;
            case 3: fits = type == 3; break;
            default:
                // 장신구 칸에는 몇몇 장신구(이야기 물건)를 넣지 않는다
                fits = type == 4 && w != 0x95 && w != 0x96 && w != 0x9E && w != 0x9F && w != 0xA1 && w != 0xA2;
                break;
        }
        if (fits) {
            list_[static_cast<std::size_t>(n++)] = w;
        }
    }
    list_count_ = n;
}

// 0x00015518
void Menu::DrawEquipList(int top, int row) {
    int y = 0x3C;
    if (list_count_ < 1) {
        e_.DrawTextShadow(0x96, 100, e_.OriginalString(0x704AC), 0xD3, D());
    } else {
        for (int i = 0; i < 4 && top + i < list_count_; ++i) {
            if (i == row) {
                video::RemapRect(e_.Vga(), 0x88, y + 3, 0xBC, 0x12, e_.shade, D());
            }
            const int w = list_[static_cast<std::size_t>(top + i)];
            e_.DrawPortrait(0x90, y + (w < 0xA3 ? 0 : 5), WeaponWord(w, 0x15) & 0xFFFF, D());
            e_.DrawTextShadow(0xB0, y + 4, RecordText(e_.WeaponRecord(w), 0, 0x15), 0xD3, D());
            e_.DrawDigitsRight(0x13F, y + 7, std::to_string(WeaponCount(w)), D());
            y += 0x18;
        }
    }
    Present();
}

// 0x00015808: 고른 장비를 끼웠을 때의 능력치 (오르면 밝게, 아니면 흐리게)
void Menu::DrawEquipPreview(int id, int cur, int weapon) {
    unsigned s[6];
    for (int i = 0; i < 6; ++i) {
        s[i] = M16(id, kStat[i] - 2);
    }
    for (int k = 0; k < 4; ++k) {
        const int w = k == cur ? weapon : M8(id, 0x88 + static_cast<std::uint32_t>(k));
        if (k != cur && w == 0xFF) {
            continue;
        }
        for (int i = 0; i < 6; ++i) {
            // 원본은 보정(i16)을 부호 없이 32비트 합에 더해, 음수 보정(스톤 실드의 민첩 -10 등)이 있으면
            // 미리보기가 65782 처럼 나왔다(실제 능력치는 16비트라 맞다). 포트는 부호대로 더한다.
            s[i] = static_cast<unsigned>(static_cast<int>(s[i]) + WeaponWord(w, 0x23 + 2 * i));
        }
    }
    for (int k = 4; k < 6; ++k) {
        // 원본은 빈 칸(0xFF)도 걸러 내지 않고 표 밖을 읽는다. 기록이 없으면 보정 0 으로 둔다.
        const int w = k == cur ? weapon : M8(id, 0x88 + static_cast<std::uint32_t>(k));
        for (int i = 0; i < 8; ++i) {
            const int v = WeaponWord(w, 0x23 + 2 * i);
            if (v == 0) {
                continue;
            }
            if (i < 4) {
                s[i] += static_cast<unsigned>(Trunc((s[i] & 0xFFFF) * 0.2));
            } else if (i == 4) {
                s[4] += v == 4 ? 1 : 2;
            } else if (i == 5) {
                s[5] += 1;
            }
        }
    }
    for (unsigned& v : s) {
        v &= 0xFFFF;  // 실제 능력치처럼 16비트
    }
    const int pos[6][2] = {{0x87, 0xAD}, {0x87, 0xBB}, {0x87, 0xC9}, {300, 0xAD}, {300, 0xC9}, {300, 0xBB}};
    for (int i = 0; i < 6; ++i) {
        const bool up = M16(id, kStat[i]) < static_cast<std::uint16_t>(s[i]);
        e_.DrawDigits(pos[i][0], pos[i][1], std::to_string(s[i]), D(), !up);
    }
}

// 0x00015E88
bool Menu::TryEquip(int id, int cur, int weapon) {
    bool ok = true;
    if (weapon < 0xA3) {
        if (cur == 2) {
            if (WeaponByte(weapon, 0x22) == 5 && M8(id, 0x8B) != 0xFF) {  // 양손 무기는 왼손이 비어야 한다
                Sfx(0x0D);
                ok = false;
            }
        } else if (cur == 3) {
            const int body = M8(id, 0x8A);
            if (body != 0xFF && WeaponByte(body, 0x22) == 5) {
                Sfx(0x0D);
                ok = false;
            }
        }
    } else if (cur == 4) {
        const int other = M8(id, 0x8D);
        if (other > 0xA2 && other < 0xAF) {  // 구슬은 하나만
            Sfx(0x0D);
            ok = false;
        }
    } else if (cur == 5) {
        if (M8(id, 0x8C) > 0xA2 && M8(id, 0x8D) < 0xAF) {  // 원본 그대로 (+0x8C 와 +0x8D 를 섞어 본다)
            Sfx(0x0D);
            ok = false;
        }
    }
    if (!ok) {
        return false;
    }
    if (weapon == 0x9D) {
        field_.SetSpeed(2);
    }
    SetM8(id, 0x88 + static_cast<std::uint32_t>(cur), static_cast<std::uint8_t>(weapon));
    if (weapon > 0xA2) {
        SetM8(id, 0x32, static_cast<std::uint8_t>(weapon + 0x5E));  // 0xA3 -> 구슬 1
    }
    --WeaponCount(weapon);
    Flash();
    RecalcStats(id);
    return true;
}

// 0x000166D0: 손·몸·머리 네 칸에 보정 합이 가장 큰 장비를 끼운다
void Menu::AutoEquip(int id) {
    UnequipAll(id);
    for (int k = 0; k < 4; ++k) {
        int best = 0;
        BuildEquipList(k, id);
        if (list_count_ == 0) {
            continue;
        }
        for (int i = 0; i < list_count_; ++i) {
            const int w = list_[static_cast<std::size_t>(i)];
            if (w >= 0xA3) {
                continue;
            }
            int sum = 0;
            for (int j = 0; j < 6; ++j) {
                sum += WeaponWord(w, 0x23 + 2 * j);
            }
            if (best >= sum) {
                continue;
            }
            if (k == 3 && WeaponByte(M8(id, 0x8A), 0x22) == 5) {
                continue;
            }
            best = sum;
            const auto f = 0x88 + static_cast<std::uint32_t>(k);
            if (M8(id, f) != 0xFF) {
                ++WeaponCount(M8(id, f));
            }
            SetM8(id, f, static_cast<std::uint8_t>(w));
            if (WeaponCount(w) != 0) {
                --WeaponCount(w);
            }
        }
        RecalcStats(id);
    }
}

// 0x00016658
void Menu::UnequipAll(int id) {
    for (int k = 0; k < 4; ++k) {
        const auto f = 0x88 + static_cast<std::uint32_t>(k);
        if (M8(id, f) != 0xFF) {
            ++WeaponCount(M8(id, f));
            SetM8(id, f, 0xFF);
        }
    }
    RecalcStats(id);
}

// ---------------------------------------------------------------------------
// 마법 (0x000187F4). 필드에서 쓰는 마법은 9~14 번 (회복, 모두 회복, 되살리기, 상태 이상 셋 풀기).
// MAGIC.LST (89바이트): +0x00 이름, +0x15 아이콘, +0x19 마력, +0x1D 설명.

int Menu::Magic(int slot) {
    MagicPanel(slot);
    int top = 0, row = 0;
    while (true) {
        DrawPartyStrip();
        DrawSpellList(top, row);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C) {
            const int spell = list_[static_cast<std::size_t>(top + row)];
            if (M16(PartyId(slot), 0x13) < MagicByte(spell, 0x19) || list_count_ < 1) {
                Sfx(0x0D);
            } else {
                Sfx(8);
                Image(0x10, 0x10, kBackground);
                Image(0x10, 0x10, kMagicTarget);
                DrawCasterStats(slot);
                DrawSpellList(top, row);
                video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), S());
                video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), S());
                Cast(top + row, slot);
                MagicPanel(slot);
            }
        } else if (key == 0x48) {
            Sfx(0x0C);
            if (row < 1) {
                if (top > 0) {
                    --top;
                }
            } else {
                --row;
            }
        } else if (key == 0x4B || key == 0x4D) {
            Sfx(0x0C);
            do {
                slot += key == 0x4B ? -1 : 1;
                if (slot < 0) {
                    slot = count_ - 1;
                } else if (slot >= count_) {
                    slot = 0;
                }
            } while (M8(PartyId(slot), 0x87) == 5);
            MagicPanel(slot);
            top = row = 0;
        } else if (key == 0x50) {
            Sfx(0x0C);
            if (row < list_count_ - 1 && row < 5) {
                ++row;
            } else if (top + 5 < list_count_ - 1) {
                ++top;
            }
        }
    }
    Panel(0x67);
    return slot;
}

// 0x0001872C
void Menu::MagicPanel(int slot) {
    Image(0x10, 0x10, kBackground);
    Image(0x10, 0x10, kMagicPanel);
    DrawCasterStats(slot);
    Keep();
    BuildSpellList(PartyId(slot));
}

// 0x000182F0
void Menu::DrawCasterStats(int slot) {
    video::DrawPlanarSprite(e_.Vga(), 0x3C, 0x28, sets_[static_cast<std::size_t>(slot)].Item(6), D());
    Image(0x2E, 0x46, kCardFrame);
    const int id = PartyId(slot);
    const int values[5] = {M8(id, 0x31), M16(id, 0x0F), M16(id, 0x11), M16(id, 0x13), M16(id, 0x15)};
    const int ys[5] = {0x47, 0x53, 0x61, 0x6D, 0x7B};
    for (int i = 0; i < 5; ++i) {
        const std::string s = std::to_string(values[i]);
        e_.DrawDigits(0x51 - static_cast<int>(s.size()) * 4, ys[i], s, D());
    }
}

// 0x000186C4 (아는지 보기 0x00029DF4)
void Menu::BuildSpellList(int id) {
    int n = 0;
    for (int spell = 9; spell < 15; ++spell) {
        if (M8(id, 0x8E + static_cast<std::uint32_t>(spell / 8)) & (1 << (spell % 8))) {
            list_[static_cast<std::size_t>(n++)] = spell;
        }
    }
    list_count_ = n;
}

// 0x00018554
void Menu::DrawSpellList(int top, int row) {
    int y = 0x28;
    if (list_count_ < 1) {
        e_.DrawTextShadow(0x80, 0x4C, e_.OriginalString(0x70520), 0xD3, D());
    } else {
        for (int i = 0; i < 6 && top + i < list_count_; ++i) {
            if (i == row) {
                video::RemapRect(e_.Vga(), 0x80, y + 3, 0xB2, 10, e_.shade, D());
                // 원본은 설명을 목록의 row 번째 (top 을 더하지 않고) 에서 읽는다
                const std::string text = RecordText(e_.MagicRecord(list_[static_cast<std::size_t>(row)]), 0x1D, 0x3C);
                e_.DrawTextShadow(0xAF - static_cast<int>(text.size()) * 4, 0x9B, text, 0xD3, D());
            }
            const int spell = list_[static_cast<std::size_t>(top + i)];  // 0x00018250
            e_.DrawPortrait(0x8C, y, MagicWord(spell, 0x15) & 0xFFFF, D());
            e_.DrawTextShadow(0x8C + 0x32, y, RecordText(e_.MagicRecord(spell), 0, 0x15), 0xD3, D());
            y += 0x12;
        }
    }
    Present();
}

// 0x00017A78: 아래쪽에 동료들이 걷는 그림
void Menu::DrawPartyStrip() {
    if (AnimTick()) {
        if (++anim_ > 0x0B) {
            anim_ = 8;
        }
    }
    int x = 0x20;
    for (int i = 0; i < count_; ++i) {
        const int status = M8(PartyId(i), 0x87);
        const std::uint8_t* frame = MemberFrame(i, status);
        if (status == 1) {
            video::DrawPlanarSprite(e_.Vga(), x, 0xB9, frame, D());
        } else {
            video::DrawPlanarSpriteRemapped(e_.Vga(), x, 0xB9, frame, e_.shade, D());
            e_.SelectShade(4);
        }
        x += 0x40;
    }
}

// 0x00017C18
void Menu::DrawCastEffect(int target, int frames) {
    for (int f = 0; f < frames; ++f) {
        DrawPartyStrip();
        if (target == 0xFF) {
            int x = 0x22;
            for (int i = 0; i < count_; ++i) {
                Image(x, 0xAA, kCastEffect + f);
                x += 0x40;
            }
        } else {
            Image(target * 0x40 + 0x22, 0xAA, kCastEffect + f);
        }
        Present();
        if (frames > 1) {
            e_.Delay(2);
        }
    }
}

// 0x00017D54
void Menu::Cast(int index, int slot) {
    e_.ClearKeys();
    const int spell = list_[static_cast<std::size_t>(index)];
    const int caster = PartyId(slot);
    int target = spell == 10 ? 0xFF : 0;
    while (true) {
        DrawCastEffect(target, 1);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return;
        }
        if (key == 0x4B) {
            Sfx(0x0C);
            if (target > 0) {
                --target;
            }
            continue;
        }
        if (key == 0x4D) {
            Sfx(0x0C);
            if (target < count_ - 1) {
                ++target;
            }
            continue;
        }
        if (key != 0x1C) {
            continue;
        }
        Sfx(0x0F);
        DrawCastEffect(target, 0x0D);
        if (!e_.CheatOn(Cheat::kInfiniteMp)) {
            SetM16(caster, 0x13, static_cast<std::uint16_t>(M16(caster, 0x13) - MagicByte(spell, 0x19)));
        }
        const int t = PartyId(target);
        const auto heal = [&](int id, int amount) {
            SetM16(id, 0x0F, static_cast<std::uint16_t>(M16(id, 0x0F) + amount));
            if (M16(id, 0x11) <= M16(id, 0x0F)) {
                SetM16(id, 0x0F, M16(id, 0x11));
            }
        };
        switch (spell - 9) {
            case 0:
                if (M8(t, 0x87) != 5) {
                    heal(t, M16(caster, 0x25) * 4);
                }
                break;
            case 1: {
                const int amount = static_cast<int>((static_cast<unsigned>(M16(caster, 0x25)) << 4) /
                                                    static_cast<unsigned>(count_));
                for (int i = 0; i < count_; ++i) {
                    if (M8(t, 0x87) != 5) {  // 원본 그대로: 대상(전체 = 0xFF 칸)의 상태를 본다
                        heal(PartyId(i), amount);
                    }
                }
                break;
            }
            case 2:
                if (M8(t, 0x87) == 5) {
                    // 원본은 체력을 초기화하지 않은 지역 변수 번째 동료에게 채운다. 포트는 대상에게 채운다.
                    SetM16(t, 0x0F, M16(t, 0x11));
                    SetM8(t, 0x87, 1);
                }
                break;
            case 3:
                if (M8(t, 0x87) == 4) SetM8(t, 0x87, 1);
                break;
            case 4:
                if (M8(t, 0x87) == 2) SetM8(t, 0x87, 1);
                break;
            case 5:
                if (M8(t, 0x87) == 3) SetM8(t, 0x87, 1);
                break;
            default:
                break;
        }
        return;
    }
}

}  // namespace protocoss::game

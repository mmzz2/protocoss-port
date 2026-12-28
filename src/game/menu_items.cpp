// 필드 메뉴: 아이템 (PROTOCOS.EXE 0x000173B4) 과 잠자기 (0x00016F38). menu.h 참고.
//
// 아이템 기록 (ITEM.LST, 58바이트): +0x00 이름, +0x15 아이콘(COMMON.IMG), +0x17 종류
// (0 / 2 = 동료에게 쓴다, 3 = 이야기 물건), +0x18 효과, +0x19 양 (u16), +0x1C 설명.
#include <SDL3/SDL.h>

#include <cstdint>
#include <string>

#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/menu.h"

namespace protocoss::game {

namespace {

constexpr int kUsePanel = 0xE7;
constexpr int kSleepImage = 0x121;

int Trunc(double v) { return static_cast<int>(v); }

}  // namespace

// 0x00028408(0): 가진 아이템 목록
void Menu::BuildItemList() {
    int n = 0;
    for (int i = 0; i < 0x27; ++i) {
        if (ItemCount(i) != 0) {
            list_[static_cast<std::size_t>(n++)] = i;
        }
    }
    list_count_ = n;
}

// 0x000173B4
void Menu::Items() {
    BuildItemList();
    int top = 0, row = 0;
    bool on = true;
    // 이야기 물건을 쓰면 사건 번호를 남기고 필드를 멈춘 채 어두워진다 (사건은 메뉴를 닫은 뒤 실행)
    const auto story = [&](int item, int event) {
        Sfx(8);
        --ItemCount(item);
        event_ = event;
        on = false;
        field_.SetActive(false);  // 0x0007FD4C
        e_.FadeOut();
    };
    while (on) {
        DrawItemList(top, row);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x48) {
            Sfx(0x0C);
            if (row < 1) {
                if (top > 0) {
                    --top;
                }
            } else {
                --row;
            }
            continue;
        }
        if (key == 0x50) {
            Sfx(0x0C);
            if (row < list_count_ - 1 && row < 5) {
                ++row;
            } else if (top + 5 < list_count_ - 1) {
                ++top;
            }
            continue;
        }
        if (key != 0x1C && key != 0x39) {
            continue;
        }
        const int item = list_[static_cast<std::size_t>(top + row)];
        const bool have = list_count_ >= 1;
        // 지금 지역은 필드에서 읽는다. 세이브 상태의 지역 값(0x0007E03C)을 저장할 때만 맞추던 때는
        // 기차·배로 지역이 바뀐 뒤 이야기 물건(아스가르드 역의 금 등)을 저장·불러오기 전까지 못 썼다.
        const int area = field_.Area();
        const int map = field_.MapIndex();
        if (have && (item == 0x19 || item == 0x1A)) {
            // 짐승 쫓는 향: 무작위 전투까지 걸음을 늘린다 (6단계의 전투가 쓴다)
            Sfx(8);
            Flash();
            const int speed = field_.Speed();
            if (speed != 0) {
                const int steps = item == 0x19 ? (speed < 2 ? 100 : 50) : (speed < 2 ? 400 : 200);
                if (speed <= 2) {
                    field_.encounter_steps = steps;
                    field_.encounter_base = steps;
                }
            }
            field_.encounter_ward = 10;
            --ItemCount(item);
            on = false;
        } else if (have && item == 0x25) {
            if (state_.Var(2) == 1) {
                Sfx(8);
                Sleep();
                --ItemCount(item);
                on = false;
            } else {
                Sfx(0x0D);
            }
        } else if (item == 0x1D) {
            if (area == 0 && state_.Var(170) == 0 && map == 0x30) {
                story(item, 3);
            } else {
                Sfx(0x0D);
            }
        } else if (item == 0x23) {
            if (area == 4 && field_.FacingInspectCell() && state_.Var(38) == 0 && map == 0x49) {
                story(item, 0x1D);
            } else {
                Sfx(0x0D);
            }
        } else if (item == 0x26) {
            if (area == 4 && field_.FacingInspectCell() && state_.Var(29) == 0 && map == 0) {
                story(item, 9);
            } else {
                Sfx(0x0D);
            }
        } else if (item == 0x15) {
            if (area == 2 && field_.FacingInspectCell() && state_.Var(23) == 0 && map == 3) {
                story(item, 0x58);
            } else {
                Sfx(0x0D);
            }
        } else if (!have || ItemByte(item, 0x17) != 3) {
            const int type = ItemByte(item, 0x17);
            if (!have || (type != 0 && type != 2)) {
                Sfx(0x0D);
            } else {
                Sfx(8);
                UseItem(top + row);
                BuildItemList();
                if (list_count_ <= top + row) {
                    --row;
                }
                if (list_count_ == 0) {
                    on = false;
                }
            }
        } else if (item == 0x22 && state_.Var(0) == 0x24 && area == 0) {
            if (field_.FacingInspectCell()) {
                story(item, 2);
            }
        }
    }
    e_.ClearKeys();
}

// 0x00019930
void Menu::DrawItemList(int top, int row) {
    int y = 0x32;
    if (list_count_ < 1) {
        e_.DrawTextShadow(0x28, 0xB9, e_.OriginalString(0x70544), 0xD3, D());
    } else {
        for (int i = 0; i < 6 && top + i < list_count_; ++i) {
            if (i == row) {
                video::RemapRect(e_.Vga(), 0x30, y + 3, 0x102, 10, e_.shade, D());
            }
            DrawItemLine(0x3C, y, top + i);
            y += 0x12;
        }
        const int item = list_[static_cast<std::size_t>(top + row)];
        e_.DrawTextShadow(0x28, 0xB9, RecordText(e_.ItemRecord(item), 0x1C, 0x1E), 0xD3, D());
    }
    Present();
}

// 0x000197A0: 동료에게 쓸 수 있는 것은 밝게, 아닌 것은 흐리게
void Menu::DrawItemLine(int x, int y, int index) {
    const int item = list_[static_cast<std::size_t>(index)];
    const int icon = ItemWord(item, 0x15) & 0xFFFF;
    const std::string count = std::to_string(ItemCount(item));
    const std::string name = RecordText(e_.ItemRecord(item), 0, 0x15);
    const int type = ItemByte(item, 0x17);
    if (type == 0 || type == 2 || type == 3) {
        e_.DrawPortrait(x, y, icon, D());
        e_.DrawTextShadow(x + 0x19, y, name, 0xD3, D());
        e_.DrawDigitsRight(x + 0xE1, y + 3, count, D());
    } else {
        e_.DrawPortraitShaded(x, y, icon, D());
        e_.DrawTextShadow(x + 0x19, y, name, 0xD5, D());
        e_.DrawDigitsRight(x + 0xE1, y + 3, count, D(), true);
    }
}

// 0x0001B844: 누구에게 쓸지 고른다
void Menu::UseItem(int index) {
    Panel(kUsePanel);
    int row = 0, col = 0;
    while (true) {
        int sel = col + row * 3;
        if (sel > count_ - 1) {
            sel = count_ - 1;
            col = sel % 3;
            row = sel / 3;
        }
        DrawItemTargets(sel, index);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C) {
            const int item = list_[static_cast<std::size_t>(index)];
            if (ItemCount(item) == 0) {
                Sfx(0x0D);
            } else if (item == 0x10 || M8(PartyId(sel), 0x87) != 5) {
                Sfx(8);
                ApplyItem(PartyId(sel), item);
            } else {
                Sfx(0x0D);
            }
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
    Panel(0x65);
}

// 0x0001B218
void Menu::DrawItemTargets(int sel, int index) {
    int x = 0x22, y = 0x44;
    for (int i = 0; i < count_; ++i) {
        DrawMemberCard(x, y, i, i == sel);
        if (i == 2) {
            x = 0x22;
            y += 0x4A;
        } else {
            x += 100;
        }
    }
    DrawItemLine(0x3C, 0x23, index);
    Present();
}

// 0x0001B2F8: 효과 번호 (+0x18) 별로 쓴다. 쓰였으면 하나 줄이고 화면을 번쩍인다.
void Menu::ApplyItem(int id, int item) {
    const int amount = ItemWord(item, 0x19);
    const int hp = M16(id, 0x0F), hp_max = M16(id, 0x11);
    const int mp = M16(id, 0x13), mp_max = M16(id, 0x15);
    const int status = M8(id, 0x87);
    const auto add_hp = [&] {
        SetM16(id, 0x0F, static_cast<std::uint16_t>(hp + amount));
        if (hp_max < M16(id, 0x0F)) {
            SetM16(id, 0x0F, static_cast<std::uint16_t>(hp_max));
        }
    };
    const auto cure = [&](int from) {
        if (status == from) {
            SetM8(id, 0x87, 1);
            return true;
        }
        return false;
    };
    bool used = false;
    switch (ItemByte(item, 0x18)) {
        case 1:
            if (hp < hp_max) {
                add_hp();
                used = true;
            }
            break;
        case 2:
            if (mp < mp_max) {
                SetM16(id, 0x13, static_cast<std::uint16_t>(mp + amount));
                if (mp_max < M16(id, 0x13)) {
                    SetM16(id, 0x13, static_cast<std::uint16_t>(mp_max));
                }
                used = true;
            }
            break;
        case 3:
            used = hp < hp_max;
            if (used) {
                SetM16(id, 0x0F, static_cast<std::uint16_t>(hp_max));
            }
            break;
        case 4:
            if (hp < hp_max) {
                SetM16(id, 0x0F, static_cast<std::uint16_t>(hp_max));
            }
            if (mp < mp_max) {
                SetM16(id, 0x13, static_cast<std::uint16_t>(mp_max));
            }
            used = mp < mp_max || hp < hp_max;
            break;
        case 5: used = cure(2); break;
        case 6: used = cure(3); break;
        case 7: used = cure(4); break;
        case 8: {
            const bool a = cure(2);
            const bool b = M8(id, 0x87) == 3 && (SetM8(id, 0x87, 1), true);
            const bool c = M8(id, 0x87) == 4 && (SetM8(id, 0x87, 1), true);
            used = a || b || c;
            break;
        }
        case 9: used = cure(5); break;
        case 10:
            if (hp < hp_max) {
                add_hp();
                used = true;
            }
            if (M8(id, 0x87) == 3) {
                SetM8(id, 0x87, 1);
                used = true;
            }
            break;
        case 0x11: {
            // 다음 레벨까지 경험치를 줄인다 (최소 1)
            std::int32_t exp = state_.Mem32(Member(id, 0x0B)) - amount;
            if (exp < 1) {
                exp = 1;
            }
            state_.SetMem32(Member(id, 0x0B), exp);
            used = true;
            break;
        }
        case 0x12:
            SetM16(id, 0x2F, static_cast<std::uint16_t>(M16(id, 0x2F) + amount));
            used = true;
            break;
        case 0x13:
            SetM16(id, 0x2B, static_cast<std::uint16_t>(M16(id, 0x2B) + 1));
            used = true;
            break;
        case 0x14:
            SetM16(id, 0x27, static_cast<std::uint16_t>(M16(id, 0x27) + 1));
            used = true;
            break;
        default:
            break;
    }
    if (used) {
        --ItemCount(item);
        Flash();
    }
}

// 0x00016F38: 잠자리 (변수 2번이 1 인 곳). 잠자는 그림과 음악 뒤에 체력·마력·기운을 80% 까지 채운다.
void Menu::Sleep() {
    auto& vga = e_.Vga();
    video::CopyRectWrapDest(vga, 8, 8, 0x150, 0xD8, D(), S());
    const auto fade = [&](bool in) {
        for (int k = 0; k <= 0x40; ++k) {
            const int step = in ? k : 0x40 - k;
            if (e_.faded_in != in) {
                e_.SetDacFraction(step, 0x40);
            }
            e_.SetMusicVolume(e_.music_volume * step >> 6);
            if (k % 8 == 7) {
                e_.Clock().WaitRetrace();  // 원본은 기다리지 않는다. 포트는 페이드가 보이게 귀선을 기다린다.
            }
        }
        e_.faded_in = in;
    };
    fade(false);
    e_.FillPage(0, static_cast<std::uint32_t>(e_.shown));
    e_.PlayMusic("SLEEP.MFA");
    e_.DrawImage(0x68, 0x40, kSleepImage, S());
    fade(true);
    for (int i = 0; i < count_; ++i) {
        const int id = PartyId(i);
        const int hp = Trunc(M16(id, 0x11) * 0.8);
        if (M16(id, 0x0F) < hp) {
            SetM16(id, 0x0F, static_cast<std::uint16_t>(hp));
        }
        const int mp = Trunc(M16(id, 0x15) * 0.8);
        if (M16(id, 0x13) < mp) {
            SetM16(id, 0x13, static_cast<std::uint16_t>(mp));
        }
        for (std::uint32_t k = 0; k < 12; ++k) {
            const int orb = Trunc(M8(id, 0x7B + k) * 0.8);
            if (M8(id, 0x6F + k) < orb) {
                SetM8(id, 0x6F + k, static_cast<std::uint8_t>(orb));
            }
        }
        SetM8(id, 0x87, 1);
    }
    for (std::uint32_t i = 0; i < 7; ++i) {  // 소환수 (0x00080AFC + n x 0x2E)
        const std::uint32_t base = 0x80AFC + i * 0x2E;
        if (state_.Mem8(base) != 0) {
            const int v = Trunc(state_.Mem16(base + 0x28) * 0.8);
            if (state_.Mem16(base + 0x26) < v) {
                state_.SetMem16(base + 0x26, static_cast<std::uint16_t>(v));
            }
        }
    }
    e_.WaitAnyKey();  // 0x00071520: 아무 키나 누를 때까지
    fade(false);
    video::CopyRectWrapDest(vga, 8, 8, 0x150, 0xD8, S(), D());
    video::CopyRectWrapSource(vga, 8, 8, 0x150, 0xD8, D(), C());
    e_.PlayMusic(state_.Var(4));  // 0x0001732B: 필드 음악으로
    fade(true);
    e_.ClearKeys();
}

}  // namespace protocoss::game

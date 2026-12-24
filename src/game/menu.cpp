// 필드 메뉴의 틀과 저장·음량·끝내기 (PROTOCOS.EXE 0x00018DCC 부근). menu.h 참고.
#include "game/menu.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "core/formats/bytes.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/save_store.h"

namespace protocoss::game {

namespace {

// IMENU.IMG 그림 번호
constexpr int kEntry = 0x47;         // 메뉴 칸 7개 (0x47~0x4D)
constexpr int kEntryLit = 0x4E;      // 고른 칸
constexpr int kTitle = 0x55;         // 하위 화면 제목 7개
constexpr int kClosePiece = 0x5C;    // 닫을 때 4조각
constexpr int kBackground = 0x60;
constexpr int kPanel = 0x63;         // 하위 화면 판 7개 (0x63 저장 ~ 0x69 끝내기)
constexpr int kQuitYes = 0x61, kQuitNo = 0x62;
constexpr int kSlotCursor = 0xEF;    // 세이브 칸 4개
constexpr int kLoadTitle = 0xF3;
constexpr int kVolumeMusic = 0x113, kVolumeSfx = 0x114;
constexpr int kKnobMusic = 0x114, kKnobSfx = 0x11A;  // + 단계 (1~6)

// 0x0007154E. 마지막 180 은 포트의 치트 칸이다.
constexpr std::uint8_t kEntryY[8] = {54, 72, 90, 108, 126, 144, 162, 180};
constexpr int kClosePieceX[4] = {112, 104, 80, 56};                         // 0x00014D60
constexpr int kTitleX[7] = {158, 148, 162, 141, 157, 152, 145};             // 0x00014D70
// 음량 손잡이 위치 (0x00071532: [음악 x, 음악 y, 효과음 x, 효과음 y] x 단계 0~6)
constexpr std::uint8_t kKnob[4][7] = {
    {0, 131, 108, 99, 98, 107, 128},
    {0, 166, 152, 134, 107, 91, 82},
    {0, 198, 221, 238, 238, 219, 196},
    {0, 165, 152, 133, 109, 88, 81},
};

// 세이브 칸 머리 (0x0007B830, 13바이트 x 4): 있음, 지명, 시, 분
struct SlotInfo {
    bool exists = false;
    std::string name;
    std::int32_t hours = 0, minutes = 0;
};

std::array<SlotInfo, SaveStore::kSlots> ReadSlots(const SaveStore& store) {  // 0x0001CD9C
    std::array<SlotInfo, SaveStore::kSlots> slots{};
    for (int i = 0; i < SaveStore::kSlots; ++i) {
        auto file = store.Read(i);
        if (!file || file->size() < 0x58) {
            continue;
        }
        SlotInfo& s = slots[static_cast<std::size_t>(i)];
        s.exists = true;
        for (std::size_t k = 0; k < 0x50 && (*file)[k] != 0; ++k) {
            s.name += static_cast<char>((*file)[k]);
        }
        s.hours = static_cast<std::int32_t>(formats::ReadU32(*file, 0x50));
        s.minutes = static_cast<std::int32_t>(formats::ReadU32(*file, 0x54));
    }
    return slots;
}

std::string Format02(std::int32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d", static_cast<int>(v));
    return buf;
}

}  // namespace

// ---------------------------------------------------------------------------
// 세이브 칸 화면 (0x0001D0A4, 칸 그리기 0x0001CF1C)

int SaveSlotScreen(Engine& e, const SaveStore& store, bool load, const std::function<void(int)>& save) {
    auto slots = ReadSlots(store);
    const auto draw = [&](int sel) {  // 0x0001CF1C
        int y = 0x2F;
        for (int i = 0; i < SaveStore::kSlots; ++i) {
            if (i == sel) {
                e.DrawImage(0x1F, y, static_cast<std::size_t>(kSlotCursor + sel), e.DrawAt());
            }
            const SlotInfo& s = slots[static_cast<std::size_t>(i)];
            if (s.exists) {
                e.DrawTextShadow(0x26, y + 0x0E, s.name, 0xD3, e.DrawAt());
                e.DrawDigitsRight(0x132, y + 0x12, Format02(s.hours), e.DrawAt());
                e.DrawDigits(0x137, y + 0x12, Format02(s.minutes), e.DrawAt());
            }
            y += 0x29;
        }
        e.Flip();
        video::CopyRectWrapSource(e.Vga(), 0x10, 0x10, 0x140, 200, e.DrawAt(), e.CleanAt());
    };

    if (load) {
        e.FadeOut();
        e.LoadImageBank("IMENU.IMG");
        e.DrawImage(0x10, 0x10, kBackground, e.DrawAt());
        e.DrawImage(0x10, 0x10, kPanel, e.DrawAt());
        e.DrawImage(0x10, 0x10, kLoadTitle, e.DrawAt());
        video::CopyRectWrapDest(e.Vga(), 0x10, 0x10, 0x140, 200, e.CleanAt(), e.DrawAt());
        draw(0);
        e.FadeIn();
    }
    MenuKey keys;
    int sel = 0;
    while (true) {
        draw(sel);
        const int key = keys.Poll(e.Keyboard());
        if (key == 0x48) {
            e.PlaySfx(0x0C);
            if (--sel < 0) {
                sel = 3;
            }
            e.PlaySfx(0x0C);
        } else if (key == 0x50) {
            e.PlaySfx(0x0C);
            if (++sel > 3) {
                sel = 0;
            }
            e.PlaySfx(0x0C);
        } else if (key == 0x01) {
            e.PlaySfx(8);
            return -1;
        } else if (key == 0x1C || key == 0x39) {
            e.PlaySfx(8);
            if (!load) {
                save(sel);
                slots = ReadSlots(store);
                e.FillPage(0xFF, e.DrawAt());
                e.Flip();
                video::CopyRectWrapSource(e.Vga(), 0x10, 0x10, 0x140, 200, e.DrawAt(), e.CleanAt());
            } else if (slots[static_cast<std::size_t>(sel)].exists) {
                return sel;
            }
        }
    }
}

// ---------------------------------------------------------------------------

Menu::Menu(Engine& engine, Field& field, GameState& state, const SaveStore& store)
    : e_(engine), field_(field), state_(state), store_(store) {}

std::uint32_t Menu::D() const { return e_.DrawAt(); }
std::uint32_t Menu::C() const { return e_.CleanAt(); }
std::uint32_t Menu::S() const { return e_.ShownAt(); }

void Menu::Image(int x, int y, int index) { e_.DrawImage(x, y, static_cast<std::size_t>(index), D()); }

void Menu::Present() {
    e_.Flip();
    video::CopyRectWrapSource(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), C());
}

void Menu::Keep() { video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), D()); }

void Menu::Panel(int index) {
    Image(0x10, 0x10, kBackground);
    Image(0x10, 0x10, index);
    Keep();
}

void Menu::Flash() {
    e_.FillPage(0xFF, D());
    Present();
}

int Menu::Key() { return keys_.Poll(e_.Keyboard()); }
void Menu::Sfx(int n) { e_.PlaySfx(n); }
bool Menu::AnimTick() { return field_.TakeTileTick(); }

int Menu::PartyId(int slot) const {
    if (slot >= 0 && slot < static_cast<int>(order_.size())) {
        return order_[static_cast<std::size_t>(slot)];
    }
    // 원본은 개수 밖(예: 전체 대상 0xFF)도 그대로 읽는다. 세이브 칸 안이면 같은 값을 읽는다.
    const std::uint32_t addr = 0x7EA2A + 2 * static_cast<std::uint32_t>(slot);
    return state_.Contains(addr) ? state_.Mem8(addr) : 0;
}

std::uint8_t Menu::M8(int id, std::uint32_t f) const {
    // 원본이 표 밖 번호(전체 대상 등)로 읽을 때가 있다. 세이브 밖이면 0 으로 읽는다.
    const std::uint32_t addr = Member(id, f);
    return state_.Contains(addr) ? state_.Mem8(addr) : 0;
}
void Menu::SetM8(int id, std::uint32_t f, std::uint8_t v) { state_.Mem8(Member(id, f)) = v; }
std::uint16_t Menu::M16(int id, std::uint32_t f) const { return state_.Mem16(Member(id, f)); }
void Menu::SetM16(int id, std::uint32_t f, std::uint16_t v) { state_.SetMem16(Member(id, f), v); }
std::uint8_t& Menu::ItemCount(int item) { return state_.Mem8(0x7EA38 + static_cast<std::uint32_t>(item)); }
std::uint8_t& Menu::WeaponCount(int item) { return state_.Mem8(0x7EA5F + static_cast<std::uint32_t>(item)); }

namespace {
int Byte(const std::uint8_t* r, int o) { return r ? r[o] : 0; }
int Word(const std::uint8_t* r, int o) { return r ? static_cast<std::int16_t>(r[o] | (r[o + 1] << 8)) : 0; }
}  // namespace

int Menu::WeaponByte(int w, int o) const { return Byte(e_.WeaponRecord(w), o); }
int Menu::WeaponWord(int w, int o) const { return Word(e_.WeaponRecord(w), o); }
int Menu::ItemByte(int i, int o) const { return Byte(e_.ItemRecord(i), o); }
int Menu::ItemWord(int i, int o) const { return Word(e_.ItemRecord(i), o); }
int Menu::MagicByte(int s, int o) const { return Byte(e_.MagicRecord(s), o); }
int Menu::MagicWord(int s, int o) const { return Word(e_.MagicRecord(s), o); }

std::string Menu::RecordText(const std::uint8_t* record, int offset, int max) const {
    std::string out;
    if (record) {
        for (int i = 0; i < max && record[offset + i] != 0; ++i) {
            out += static_cast<char>(record[offset + i]);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// 틀

// 0x00018DCC
int Menu::Run() {
    e_.ClearKeys();
    EnterMenu();
    e_.LoadImageBank("IMENU.IMG");
    BuildCheatEntry();
    LoadParty();
    bool open = true;
    cursor_ = 3;
    event_ = -1;
    while (open) {
        OpenAnimation();
        switch (Select()) {
            case 0:
                SaveSlotScreen(e_, store_, false, [this](int slot) { Save(slot); });
                break;
            case 1:
                PickMember(0);
                break;
            case 2:
                Items();
                if (event_ != -1) {
                    open = false;
                }
                break;
            case 3:
                PickMember(1);
                break;
            case 4:
                PickMember(2);
                break;
            case 5:
                Volume();
                break;
            case kCheatSlot:
                Cheats();
                break;
            case 6:
                if (Quit() == 0) {
                    // 원본은 여기서 DOS 로 나간다 (0x00010120(1), exit(0))
                    sets_.clear();
                    throw QuitToTitle();
                }
                break;
            default:
                open = false;
                break;
        }
        if (open) {
            CloseAnimation();
        }
    }
    ExitMenu();
    sets_.clear();  // 0x0002793C
    const int event = event_;
    event_ = -1;
    return event;
}

// 0x00028700
void Menu::EnterMenu() {
    e_.SetMusicVolume(e_.music_volume * 80 / 100);
    video::CopyRectWrapSource(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), S());
    video::CopyRectWrapDest(e_.Vga(), 0x10, 0x10, 0x140, 200, C(), D());
}

// 0x00027998
void Menu::LoadParty() {
    count_ = 0;
    for (int id = 0; id < 11; ++id) {
        if (M8(id, 0x0A) != 0 && count_ < static_cast<int>(order_.size())) {
            order_[static_cast<std::size_t>(count_++)] = static_cast<std::uint8_t>(id);
        }
    }
    sets_.clear();
    for (int i = 0; i < count_; ++i) {
        sets_.push_back(field_.PeopleSet(order_[static_cast<std::size_t>(i)]));  // 0x00023778
    }
    party_x_ = 0xAF - 0x19 * count_;
}

// 0x000191E4: 고른 칸이 위에서 내려온 뒤 메뉴 판이 위아래로 펼쳐진다
void Menu::OpenAnimation() {
    Sfx(9);
    const int target = kEntryY[cursor_];
    int y = 0x10;
    do {
        EntryImage(y, cursor_, true);
        Present();
        y += 6;
    } while (y <= target);
    int pieces = 1;
    int half = 0;
    for (int step = 0; step < 12; ++step) {
        if (step % 2 == 0) {
            pieces += 2;
            ++half;
        }
        int py = target - (step + 1) * 9;
        int index = cursor_ + kEntry - half;
        int draw_y = 0, draw_index = 0;
        for (int k = 0; k < pieces; ++k) {
            if (step % 2 == 0) {
                if (k == 0) {
                    draw_y = py;
                    draw_index = index++;
                } else if (k == 1) {
                    draw_index = index + step + 1;
                    draw_y = py + (step + 1) * 0x12;
                    py += 9;
                } else {
                    draw_index = index++;
                    draw_y = py;
                    py += 0x12;
                }
                EntryImage(draw_y, draw_index - kEntry, false);
            } else {
                EntryImage(py, index - kEntry, false);
                ++index;
                py += 0x12;
            }
        }
        EntryImage(target, cursor_, true);
        Present();
    }
}

bool Menu::SaveAllowed() const { return state_.Var(2) != 0 || e_.CheatOn(Cheat::kSaveAnywhere); }

// 0x00019F3C
void Menu::DrawEntries() {
    for (int i = 0; i < kEntries; ++i) {
        EntryImage(kEntryY[i], i, false);
    }
    EntryImage(kEntryY[cursor_], cursor_, true);
    Present();
}

// 칸 그림: 원본 7칸은 IMENU.IMG, 치트 칸은 BuildCheatEntry 가 만든 그림. 범위 밖은 그리지 않는다
// (펼치기 애니메이션이 앞뒤 칸 번호를 넘겨 부른다).
void Menu::EntryImage(int y, int slot, bool lit) {
    if (slot < 0 || slot >= kEntries) {
        return;
    }
    if (slot == kCheatSlot) {
        DrawBar(0x78, y, cheat_bar_[lit ? 1 : 0]);
    } else {
        Image(0x78, y, (lit ? kEntryLit : kEntry) + slot);
    }
}

void Menu::TitleImage() {
    if (cursor_ == kCheatSlot) {
        DrawBar(0x10 + (0x140 - 112) / 2, 0x11, cheat_title_);
    } else {
        Image(kTitleX[cursor_], 0x13, kTitle + cursor_);
    }
}

// 0x0001ACFC
int Menu::Select() {
    constexpr int kCancel = -1;
    int chosen = kCancel;
    bool on = true;
    while (on) {
        DrawEntries();
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            chosen = kCancel;
            on = false;
        } else if (key == 0x1C) {
            Sfx(8);
            chosen = cursor_;
            on = false;
        } else if (key == 0x48) {
            Sfx(0x0C);
            const int old = cursor_--;
            // 저장 칸은 변수 2번이 0 이면 건너뛴다 (0x0007E2A4). 치트로 풀 수 있다.
            if (!SaveAllowed() && cursor_ == 0) {
                cursor_ = old - 2;
            }
            if (cursor_ < 0) {
                cursor_ = kEntries - 1;
            }
        } else if (key == 0x50) {
            Sfx(0x0C);
            if (++cursor_ > kEntries - 1) {
                cursor_ = 0;
            }
            if (!SaveAllowed() && cursor_ == 0) {
                cursor_ = 1;
            }
        }
    }
    CollapseAnimation();
    if (chosen != kCancel) {
        SubmenuFrame();
    }
    return chosen;
}

// 0x00018F14: 펼칠 때의 거꾸로, 그 뒤 고른 칸이 위로 올라간다
void Menu::CollapseAnimation() {
    Sfx(10);
    const int target = kEntryY[cursor_];
    int pieces = 0x0D;
    int half = 6;
    for (int step = 10; step >= 0; --step) {
        if (step % 2 != 0) {
            pieces -= 2;
            --half;
        }
        int py = target - (step + 1) * 9;
        int index = cursor_ + kEntry - half;
        int draw_y = 0, draw_index = 0;
        for (int k = 0; k < pieces; ++k) {
            if (step % 2 == 0) {
                if (k == 0) {
                    draw_y = py;
                    draw_index = index++;
                } else if (k == 1) {
                    draw_index = index + step + 1;
                    draw_y = py + (step + 1) * 0x12;
                    py += 9;
                } else {
                    draw_index = index++;
                    draw_y = py;
                    py += 0x12;
                }
                EntryImage(draw_y, draw_index - kEntry, false);
            } else {
                EntryImage(py, index - kEntry, false);
                ++index;
                py += 0x12;
            }
        }
        EntryImage(target, cursor_, true);
        Present();
    }
    int y = target;
    do {
        EntryImage(y, cursor_, true);
        Present();
        y -= 6;
    } while (y > 0x0F);
}

// 0x00019658
void Menu::SubmenuFrame() {
    Image(0x10, 0x10, kBackground);
    TitleImage();
    if (cursor_ >= 0 && cursor_ <= 6) {
        Image(0x10, 0x10, kPanel + cursor_);
    }
    Keep();
}

// 0x000194BC: 필드를 다시 그리고 판을 네 조각으로 걷어 낸다
void Menu::CloseAnimation() {
    for (int i = 0; i < 0x1B; ++i) {
        field_.DrawRowAt(8, i * 8 + 8, field_.ScrollX() - 1, field_.ScrollY() - 1 + i, D());
    }
    field_.DrawSpritesNow();
    video::CopyRectWrapDest(e_.Vga(), 8, 8, 0x150, 0xD8, C(), D());
    for (int k = 3; k >= 0; --k) {
        Image(kClosePieceX[k], 0x10, kClosePiece + k);
        TitleImage();
        e_.Flip();
        video::CopyRectWrapSource(e_.Vga(), 8, 8, 0x150, 0xD8, D(), C());
        e_.Delay(1);
    }
}

// 0x00028618
void Menu::ExitMenu() {
    for (int i = 0; i < 0x1B; ++i) {
        field_.DrawRowAt(8, i * 8 + 8, field_.ScrollX() - 1, field_.ScrollY() - 1 + i, D());
    }
    video::CopyRectWrapDest(e_.Vga(), 8, 8, 0x150, 0xD8, C(), D());
    field_.DrawSpritesNow();
    e_.Flip();
    video::CopyRectWrapSource(e_.Vga(), 8, 8, 0x150, 0xD8, D(), C());
    field_.SetRestoreTarget(S());  // 0x0007E520
    e_.SetMusicVolume(e_.music_volume);
}

// ---------------------------------------------------------------------------
// 저장 (0x0001C57C)

void Menu::Save(int slot) {
    field_.StoreToState();
    state_.Var(3) = 0xFFFF;                 // 0x0007E2A6
    state_.Var(297) = static_cast<std::uint16_t>(field_.Speed());
    state_.Var(298) = e_.volume_level[0];   // 0x0007E4F4 <- 0x0007B868
    state_.Var(299) = e_.volume_level[1];   // 0x0007E4F6 <- 0x0007B86A
    if (!store_.Write(slot, state_.Serialize(GameState::DosTimeNow()))) {
        SDL_Log("save: slot %d was not written", slot);
    }
}

// ---------------------------------------------------------------------------
// 끝내기 (0x00016DC8, 그리기 0x00016D14)

int Menu::Quit() {
    e_.ClearKeys();
    int sel = 0;
    while (true) {
        if (sel == 0) {
            Image(0x67, 0x6C, kQuitYes);
        } else {
            Image(0xC0, 0x6C, kQuitNo);
        }
        Present();
        const int key = Key();
        if (key == 0x4B) {
            Sfx(0x0C);
            sel = 0;
        } else if (key == 0x4D) {
            Sfx(0x0C);
            sel = 1;
        } else if (key == 0x1C || key == 0x39) {
            Sfx(8);
            return sel;
        }
    }
}

// ---------------------------------------------------------------------------
// 음량 (0x0001D994, 그리기 0x0001D7FC)

void Menu::DrawVolume(int sel) {
    if (sel == 0) {
        Image(0x74, 0x81, kVolumeMusic);
    } else {
        Image(0xCA, 0x81, kVolumeSfx);
    }
    for (int k = 0; k < 2; ++k) {
        for (int level = 1; level <= e_.volume_level[static_cast<std::size_t>(k)]; ++level) {
            Image(kKnob[k * 2][level], kKnob[k * 2 + 1][level], (k == 0 ? kKnobMusic : kKnobSfx) + level);
        }
    }
    Present();
}

void Menu::Volume() {
    e_.SetMusicVolume(e_.music_volume);
    int sel = 0;
    while (true) {
        DrawVolume(sel);
        const int key = Key();
        auto& level = e_.volume_level[static_cast<std::size_t>(sel)];
        if (key == 0x01 || key == 0x1C) {
            Sfx(8);
            e_.ApplyVolumeLevels();
            break;
        }
        if (key == 0x48) {
            Sfx(0x0C);
            if (level < 6) {
                ++level;
                e_.ApplyVolumeLevels();
                if (sel == 0) {
                    e_.SetMusicVolume(e_.music_volume);
                }
            }
        } else if (key == 0x4B || key == 0x4D) {
            Sfx(0x0C);
            sel = sel == 0 ? 1 : 0;
        } else if (key == 0x50) {
            Sfx(0x0C);
            if (level != 0) {
                --level;
                e_.ApplyVolumeLevels();
                if (sel == 0) {
                    e_.SetMusicVolume(e_.music_volume);
                }
            }
        }
    }
    e_.SetMusicVolume(e_.music_volume * 80 / 100);
}

}  // namespace protocoss::game

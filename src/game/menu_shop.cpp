// 상점 (스크립트 명령 0x10, PROTOCOS.EXE 0x00029A1C), 마법 상점 (0x0B, 0x0002AA0C), 여관 (0x0C, 0x0002B3CC).
// menu.h 참고.
//
// 셋 다 필드 화면 위에 그린다: 깨끗한 페이지를 필드로 두고, 판을 그린 뒤 Keep 으로 깨끗한 페이지에 남긴다.
// 처음 화면은 위아래 키로 도는 바퀴 그림이다. 바퀴 칸은 3칸이 한 항목이고 (키 한 번에 3프레임 돈다),
// 상점은 0 사기 / 3 팔기 / 6 나가기, 마법 상점은 0 배우기 / 3 나가기, 여관은 0 자기 / 3 저장 / 6 나가기다.
//
// 가격표 (DATA\ITEM_P.GUP, WEAPON_P.GUP, MAGICSHO.GUP, HOTEL.GUP) 는 덩어리마다 (u16 사는 값, u16 파는 값)이
// 아이템·무기·마법 번호 순으로 늘어선다. 사는 값이 0 이 아니면 그 가게에서 판다. 여관은 [자기, 저장] 두 칸이다.
#include <SDL3/SDL.h>

#include <cstdint>
#include <string>

#include "core/formats/bytes.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/menu.h"
#include "game/save_store.h"

namespace protocoss::game {

namespace {

// IMENU.IMG 그림 번호
constexpr int kWheelShade = 0x0F;   // 바퀴 그늘 (0x83, 0x1B)
constexpr int kWheelFrame = 0x09;   // 바퀴 틀 (0x77, 0x11)
constexpr int kListShade = 0x10;    // 목록 그늘 (0x31, 0x88)
constexpr int kListPanel = 0x0A;    // 목록 판 (0x10, 0x7B)
constexpr int kArrowLeftDim = 0x0B;
constexpr int kArrowLeftLit = 0x0C;
constexpr int kArrowRightDim = 0x0D;
constexpr int kArrowRightLit = 0x0E;
constexpr int kMoneyMark = 0x35;    // + 동전이 도는 프레임 (0~11)
constexpr int kPartyPanel = 0x41;   // 동료 판 (0x10, 0x39)
constexpr int kPartyShade = 0x42;
constexpr int kStatLabels = 0x43;   // 능력치 이름 4줄
constexpr int kStatUp = 0x44;
constexpr int kStatDown = 0x45;
constexpr int kStatSame = 0x46;
constexpr int kBackground = 0x60;
constexpr int kYes = 0x61;          // + 고른 칸 (0 예, 1 아니오)
constexpr int kSavePanel = 0x63;
constexpr int kInnYes = 0x102;
constexpr int kInnNo = 0x103;
constexpr int kManaLabel = 0x101;

constexpr std::uint8_t kWalkFrame[12] = {0, 1, 0, 2, 3, 4, 3, 5, 6, 7, 6, 8};  // 0x00071588
constexpr int kStandFrame = 6;  // 0x00071590 (= kWalkFrame[8])

// 바퀴 칸 그림 (0x000715F4, 0x13바이트 x 3): 마지막 칸 번호, 칸마다 그림 번호
struct Wheel {
    int last;
    int image[9];
};
constexpr Wheel kWheel[3] = {
    {8, {0, 1, 2, 3, 4, 5, 6, 7, 8}},
    {5, {244, 245, 246, 6, 247, 248, 0, 0, 0}},
    {8, {249, 250, 251, 252, 253, 254, 6, 255, 256}},
};

// 동전이 도는 12프레임 (0x000715D0 x 빼기, 0x000715DC y 빼기, 0x000715E8 기다림)
constexpr int kCoinDx[12] = {0, 0, 0, 0, 0, 0, 0, 1, 0, 2, 2, 0};
constexpr int kCoinDy[12] = {0, 0, 0, 0, 0, 0, 0, 4, 5, 4, 3, 2};
constexpr int kCoinWait[12] = {0, 2, 2, 2, 1, 1, 0, 0, 0, 0, 0, 0};

// 목록이 옆으로 밀릴 때의 시작 x 와 프레임당 이동 (0x000271D0, 0x000271DC, 마법 0x000271E2)
constexpr int kScrollX[2][3] = {{0, 0x6B, 0x8A}, {0, 0x67, 0x86}};
constexpr int kScrollStep[3] = {0, 4, -4};

// 여관 잠자리 그림 자리 (0x000271EE): 동료 수 1~5 마다 x 5개, y 5개
constexpr int kSleepX[5][5] = {
    {128, 0, 0, 0, 0}, {72, 200, 0, 0, 0}, {40, 136, 232, 0, 0}, {72, 208, 72, 208, 0}, {40, 136, 232, 88, 184}};
constexpr int kSleepY[5][5] = {
    {71, 0, 0, 0, 0}, {72, 72, 0, 0, 0}, {72, 72, 72, 0, 0}, {32, 32, 120, 120, 0}, {32, 32, 32, 128, 128}};

// 여관에서 묻는 말 (원본 실행 파일의 문자열: 자기, 저장)
constexpr std::uint32_t kInnQuestion[2] = {0x000709D8, 0x000709EC};

int TextWidth(const std::string& s) { return static_cast<int>(s.size()) * 4; }

}  // namespace

// ---------------------------------------------------------------------------
// 공통

// 0x0002897C
void Menu::LoadPrices(const char* file, int number) {
    const auto data = e_.ReadOrThrow(std::string(".\\DATA\\") + file);
    const std::size_t at = static_cast<std::size_t>(number) * 8;
    if (number < 0 || at + 8 > data.size()) {
        throw EngineError(std::string("price table out of range: ") + file + " " + std::to_string(number));
    }
    const std::uint32_t offset = formats::ReadU32(data.data() + at);
    const std::uint32_t size = formats::ReadU32(data.data() + at + 4);
    if (offset > data.size() || size > data.size() - offset) {
        throw EngineError(std::string("broken price table: ") + file);
    }
    prices_.assign(data.begin() + offset, data.begin() + offset + size);
}

int Menu::Price(int index, int half) const {
    const std::size_t at = static_cast<std::size_t>(index) * 4 + static_cast<std::size_t>(half) * 2;
    if (index < 0 || at + 2 > prices_.size()) {
        return 0;
    }
    return prices_[at] | (prices_[at + 1] << 8);
}

// 0x0002879C: 가진 돈 (가운데 맞춤) 과 돈 표시
void Menu::DrawMoney() {
    const std::string s = std::to_string(state_.Mem32(0x7EA34));
    e_.DrawDigits(0xAF - TextWidth(s), 0x2A, s, D());
    Image(TextWidth(s) + 0xB0, 0x29, kMoneyMark);
}

void Menu::DrawMoneyCoin(int frame) {
    const std::string s = std::to_string(state_.Mem32(0x7EA34));
    e_.DrawDigits(0xAF - TextWidth(s), 0x2A, s, D());
    Image(TextWidth(s) + 0xB0 - kCoinDx[frame], 0x29 - kCoinDy[frame], kMoneyMark + frame);
}

// 0x00029B1C: 필드를 다시 그려 깨끗한 페이지로 둔다
void Menu::RestoreField() {
    for (int i = 0; i < 0x1B; ++i) {
        field_.DrawRowAt(8, i * 8 + 8, field_.ScrollX() - 1, field_.ScrollY() - 1 + i, D());
    }
    field_.DrawSpritesNow();
    video::CopyRectWrapDest(e_.Vga(), 8, 8, 0x150, 0xD8, C(), D());
}

// 0x00028C18
int Menu::ShopWheel() {
    e_.ClearKeys();
    int dir = 0;
    while (true) {
        DrawWheel(dir);
        dir = 0;
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return -1;
        }
        if (key == 0x1C || key == 0x39) {
            Sfx(8);
            return cursor_;
        }
        if (key == 0x48) {
            dir = 1;
        } else if (key == 0x50) {
            dir = 2;
        }
    }
}

// 0x00028A68: dir 1 이면 칸이 늘고 2 면 준다. 움직일 때는 3프레임을 그린다.
void Menu::DrawWheel(int dir) {
    int frames = 1;
    if (dir != 0) {
        frames = 3;
        Sfx(0x0B);
    }
    const Wheel& w = kWheel[shop_mode_];
    for (int f = 0; f < frames; ++f) {
        e_.ShadeImage(0x83, 0x1B, kWheelShade, D());
        Image(0x77, 0x11, kWheelFrame);
        Image(0x86, 0x38, w.image[cursor_]);
        DrawMoney();
        Present();
        if (dir == 1) {
            if (++cursor_ > w.last) {
                cursor_ = 0;
            }
        } else if (dir == 2) {
            if (--cursor_ < 0) {
                cursor_ = w.last;
            }
        }
        e_.Delay(1);
    }
}

// 0x00029BB4: 목록 판. kind 1 이면 동료 판, 3 이면 여관의 예/아니오 판도
void Menu::ShopPanels(int kind) {
    e_.ShadeImage(0x83, 0x1B, kWheelShade, D());
    Image(0x77, 0x11, kWheelFrame);
    Image(0x86, 0x38, kWheel[shop_mode_].image[cursor_]);
    e_.ShadeImage(0x31, 0x88, kListShade, D());
    Image(0x10, 0x7B, kListPanel);
    if (kind == 1) {
        e_.ShadeImage(0x1B, 0x47, kPartyShade, D());
        Image(0x10, 0x39, kPartyPanel);
    } else if (kind == 3) {
        video::RemapRect(e_.Vga(), 0x10, 0x56, 0x140, 0x22, e_.shade, D());
        Image(0x6D, 0xA3, kInnYes);
        Image(0xBB, 0xA3, kInnNo);
    }
    Keep();
}

// 0x000273C8: 목록 양쪽 화살표. 더 있는 쪽은 타이머 틱마다 깜빡인다.
void Menu::DrawArrows(int sel) {
    if (sel < 3 || field_.Blink()) {
        Image(0x59, 0x95, kArrowLeftDim);
    } else {
        Image(0x58, 0x95, kArrowLeftLit);
    }
    if (sel + 2 < list_count_ - 1 && !field_.Blink()) {
        Image(0xFF, 0x95, kArrowRightLit);
    } else {
        Image(0xFE, 0x95, kArrowRightDim);
    }
}

void Menu::AnimStep() {
    if (AnimTick()) {
        if (++anim_ > 0x0B) {
            anim_ = 8;
        }
    }
}

const std::uint8_t* Menu::WalkFrame(int slot, int frame) const {
    return sets_[static_cast<std::size_t>(slot)].Item(static_cast<std::size_t>(frame));
}

// ---------------------------------------------------------------------------
// 아이템·무기 상점

// 0x00029A1C
void Menu::Shop(int number, int kind) {
    EnterMenu();
    if (kind == 0) {
        LoadPrices("ITEM_P.GUP", number);
    } else if (kind == 1) {
        LoadPrices("WEAPON_P.GUP", number);
    }
    e_.LoadImageBank("IMENU.IMG");
    if (kind == 1) {
        LoadParty();
    }
    cursor_ = 0;
    shop_mode_ = 0;
    bool open = true;
    while (open) {
        switch (ShopWheel()) {
            case 0: Buy(kind, true); break;
            case 3: Sell(kind, false); break;
            case -1:
            case 6: open = false; break;
            default: break;
        }
    }
    sets_.clear();  // 0x0002793C
    prices_.clear();
    ExitMenu();
}

// 0x0002834C: 이 가게에서 파는 것 (사는 값이 0 이 아닌 것)
void Menu::BuildBuyList(int kind) {
    const int n = kind == 0 ? 0x27 : kind == 1 ? 0xA3 : 0x22;
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if (Price(i, 0) != 0) {
            list_[static_cast<std::size_t>(count)] = i;
            price_[static_cast<std::size_t>(count)] = Price(i, 0);
            ++count;
        }
    }
    list_count_ = count;
}

// 0x00028408: 가진 것과 파는 값
void Menu::BuildSellList(int kind) {
    const int n = kind == 0 ? 0x27 : 0xA3;
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if ((kind == 0 ? ItemCount(i) : WeaponCount(i)) != 0) {
            list_[static_cast<std::size_t>(count)] = i;
            price_[static_cast<std::size_t>(count)] = Price(i, 1);
            ++count;
        }
    }
    list_count_ = count;
}

// 0x00028180
void Menu::Buy(int kind, bool compare) {
    BuildBuyList(kind);
    if (list_count_ <= 0) {
        return;
    }
    ShopPanels(kind);
    int sel = 0;
    while (true) {
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C) {
            Sfx(8);
            BuyCount(list_[static_cast<std::size_t>(sel)], price_[static_cast<std::size_t>(sel)], kind, compare);
        } else if (key == 0x4B) {
            if (sel > 0) {
                Sfx(0x0C);
                ScrollShopList(--sel, 1, kind, compare);
            }
        } else if (key == 0x4D) {
            if (sel < list_count_ - 1) {
                Sfx(0x0C);
                ScrollShopList(++sel, 2, kind, compare);
            }
        } else {
            DrawShopList(sel, kind, compare);
        }
    }
    RestoreField();
}

// 0x00027254
void Menu::Sell(int kind, bool compare) {
    BuildSellList(kind);
    if (list_count_ <= 0) {
        return;
    }
    ShopPanels(0);
    int sel = 0;
    while (true) {
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C) {
            Sfx(8);
            SellCount(list_[static_cast<std::size_t>(sel)], price_[static_cast<std::size_t>(sel)], kind, compare);
            BuildSellList(kind);
            if (sel == list_count_) {
                --sel;
            }
            if (list_count_ <= 0) {
                break;
            }
        } else if (key == 0x4B) {
            if (sel > 0) {
                Sfx(0x0C);
                ScrollShopList(--sel, 1, kind, compare);
            }
        } else if (key == 0x4D) {
            if (sel < list_count_ - 1) {
                Sfx(0x0C);
                ScrollShopList(++sel, 2, kind, compare);
            }
        } else {
            DrawShopList(sel, kind, compare);
        }
    }
    RestoreField();
}

// 0x00028F0C: 고른 것을 가운데에 두고 아이콘 5개, 이름, 가진 수, 값
void Menu::DrawShopList(int sel, int kind, bool compare) {
    const int x0 = kind == 0 ? 0x6B : 0x67;
    const int y = kind == 0 ? 0x95 : 0x91;
    const auto record = [&](int index) {
        const int id = list_[static_cast<std::size_t>(index)];
        return kind == 0 ? e_.ItemRecord(id) : e_.WeaponRecord(id);
    };
    const int id = list_[static_cast<std::size_t>(sel)];
    if (kind == 1 && compare) {
        if (WeaponByte(id, 0x22) == 4) {
            const std::string text = RecordText(e_.WeaponRecord(id), 0x36, 30);
            e_.DrawTextShadow(0xAF - TextWidth(text), 0x5F, text, 0xD3, D());
        } else {
            CompareAll(id);
            DrawComparison();
        }
    }
    int x = x0;
    for (int i = 0, k = sel - 2; i < 5 && k < list_count_; ++i, ++k, x += 0x1F) {
        if (k < 0) {
            continue;
        }
        const std::uint8_t* r = record(k);
        const int icon = r ? (r[0x15] | (r[0x16] << 8)) : 0;
        if (k == sel) {
            e_.DrawPortrait(x, y, icon, D());
        } else {
            e_.DrawPortraitShaded(x, y, icon, D());
        }
    }
    DrawMoney();
    const std::string name = RecordText(record(sel), 0, 0x15);
    e_.DrawTextShadow(0xAF - TextWidth(name), 0xA9, name, 0xD3, D());
    const int owned = kind == 0 ? ItemCount(id) : WeaponCount(id);
    e_.DrawDigitsRight(0x8C, 0xBA, std::to_string(owned), D());
    e_.DrawDigitsRight(0xFA, 0xBA, std::to_string(price_[static_cast<std::size_t>(sel)]), D());
    Image(0xFB, 0xB9, kMoneyMark);
    DrawArrows(sel);
    Present();
}

// 0x00029308: 아이콘이 옆으로 밀리는 7프레임. dir 1 = 왼쪽 것을 골랐다, 2 = 오른쪽
void Menu::ScrollShopList(int sel, int dir, int kind, bool compare) {
    const int y = kind == 0 ? 0x95 : 0x91;
    const int id = list_[static_cast<std::size_t>(sel)];
    if (kind == 1) {
        CompareAll(id);
    }
    for (int f = 0; f < 7; ++f) {
        if (kind == 1 && compare) {
            if (WeaponByte(id, 0x22) == 4) {
                const std::string text = RecordText(e_.WeaponRecord(id), 0x36, 30);
                e_.DrawTextShadow(0xAF - TextWidth(text), 0x5F, text, 0xD3, D());
            } else {
                DrawComparison();
            }
        }
        int x = kScrollX[kind][dir] + kScrollStep[dir] * f;
        for (int i = 0, k = sel - dir; i < 4 && k < list_count_; ++i, ++k, x += 0x1F) {
            if (k < 0) {
                continue;
            }
            const int item = list_[static_cast<std::size_t>(k)];
            const std::uint8_t* r = kind == 0 ? e_.ItemRecord(item) : e_.WeaponRecord(item);
            e_.DrawPortraitShaded(x, y, r ? (r[0x15] | (r[0x16] << 8)) : 0, D());
        }
        DrawMoney();
        DrawArrows(sel);
        Present();
    }
}

// 0x00027EE4: 살 수 정하기. 위/아래 10개, 왼쪽/오른쪽 1개. 한 가지를 99개까지 가진다.
void Menu::BuyCount(int id, int price, int kind, bool compare) {
    std::uint8_t& owned = kind == 0 ? ItemCount(id) : WeaponCount(id);
    const auto money = [&] { return state_.Mem32(0x7EA34); };
    int n = (owned < 99 && money() - price >= 0) ? 1 : 0;
    while (true) {
        const int total = owned + n;
        DrawCount(id, price, n, true, false, kind, compare);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return;
        }
        if (key == 0x1C) {
            Sfx(8);
            if (n != 0) {
                DrawCount(id, price, n, false, false, kind, compare);
                owned = static_cast<std::uint8_t>(owned + n);
                state_.SetMem32(0x7EA34, money() - n * price);
            }
            return;
        }
        if (key == 0x48) {
            if (total < 90) {
                Sfx(0x0C);
                if (money() - (n + 10) * price >= 0) {
                    n += 10;
                } else {
                    n = money() / price;
                }
            } else if (total < 99) {
                // 원본은 여기서 돈과 견주지 않는다 (곱이 음수인지만 본다). 그래서 돈보다 많이 살 수 있다.
                n = 99 - owned;
                if (n * price < 0) {
                    Sfx(0x0C);
                    n = money() / price;
                }
            }
        } else if (key == 0x50) {
            if (n > 9) {
                Sfx(0x0C);
                n -= 10;
            } else if (n > 0) {
                Sfx(0x0C);
                n = 0;
            }
        } else if (key == 0x4B) {
            if (n > 0) {
                Sfx(0x0C);
                --n;
            }
        } else if (key == 0x4D) {
            if (total < 99 && money() - (n + 1) * price >= 0) {
                Sfx(0x0C);
                ++n;
            }
        }
    }
}

// 0x00028CF8: 팔 수 정하기
void Menu::SellCount(int id, int price, int kind, bool compare) {
    std::uint8_t& owned = kind == 0 ? ItemCount(id) : WeaponCount(id);
    if (owned == 0) {
        return;
    }
    int n = 1;
    while (true) {
        DrawCount(id, price, n, true, true, kind, compare);
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return;
        }
        if (key == 0x1C) {
            Sfx(8);
            if (n != 0) {
                DrawCount(id, price, n, false, true, kind, compare);
                owned = static_cast<std::uint8_t>(owned - n);
                state_.SetMem32(0x7EA34, state_.Mem32(0x7EA34) + n * price);
            }
            return;
        }
        if (key == 0x48) {
            if (n < owned - 10) {
                Sfx(0x0C);
                n += 10;
            } else if (n < owned) {
                Sfx(0x0C);
                n = owned;
            }
        } else if (key == 0x50) {
            if (n > 9) {
                Sfx(0x0C);
                n -= 10;
            } else if (n > 0) {
                Sfx(0x0C);
                n = 0;
            }
        } else if (key == 0x4B) {
            if (n > 0) {
                Sfx(0x0C);
                --n;
            }
        } else if (key == 0x4D) {
            if (n < owned) {
                Sfx(0x0C);
                ++n;
            }
        }
    }
}

// 0x00029590: 수와 값, 사고 난 뒤의 돈. still 이 아니면 동전이 도는 12프레임 (5번째에 효과음 7)
void Menu::DrawCount(int id, int price, int count, bool still, bool sell, int kind, bool compare) {
    const int frames = still ? 1 : 12;
    const std::uint8_t* record = kind == 0 ? e_.ItemRecord(id) : e_.WeaponRecord(id);
    const int icon = record ? (record[0x15] | (record[0x16] << 8)) : 0;
    const int y = kind == 0 ? 0x95 : 0x91;
    const int total = count * price;
    const int owned = kind == 0 ? ItemCount(id) : WeaponCount(id);
    for (int f = 0; f < frames; ++f) {
        if (kind == 1 && compare) {
            if (WeaponByte(id, 0x22) == 4) {
                const std::string text = RecordText(record, 0x36, 30);
                e_.DrawTextShadow(0xAF - TextWidth(text), 0x5F, text, 0xD3, D());
            } else {
                DrawComparison();
            }
        }
        DrawMoneyCoin(f);
        const int coin = kMoneyMark + f;
        e_.DrawPortrait(0x61, y, icon, D());
        e_.DrawDigitsRight(0xFA, 0x91, std::to_string(count), D());
        e_.DrawDigitsRight(0xFA, 0x9D, std::to_string(total), D());
        Image(0xFB - kCoinDx[f], 0x9C - kCoinDy[f], coin);
        e_.DrawTextShadow(0x59, 0xA9, RecordText(record, kind == 0 ? 0x1C : 0x36, 30), 0xD3, D());
        e_.DrawDigitsRight(0x8C, 0xBA, std::to_string(owned), D());
        const int after = sell ? state_.Mem32(0x7EA34) + total : state_.Mem32(0x7EA34) - total;
        e_.DrawDigitsRight(0xFA, 0xBA, std::to_string(after), D());
        Image(0xFB - kCoinDx[f], 0xB9 - kCoinDy[f], coin);
        e_.Flip();
        if (f == 5) {
            Sfx(7);
        }
        video::CopyRectWrapSource(e_.Vga(), 0x10, 0x10, 0x140, 200, D(), C());
        e_.Delay(kCoinWait[f]);
    }
}

// 0x000278F8
void Menu::CompareAll(int weapon) {
    for (int i = 0; i < count_; ++i) {
        Compare(i, weapon);
    }
}

// 0x00027520: 동료 slot 이 weapon 으로 바꾸면 능력치 4개가 어떻게 되는지
void Menu::Compare(int slot, int weapon) {
    const int id = PartyId(slot);
    auto& mark = mark_[static_cast<std::size_t>(slot)];
    if (WeaponByte(weapon, 0x17 + id) == 0) {
        mark = 3;
        return;
    }
    const int type = WeaponByte(weapon, 0x22);
    const auto bonus = [&](int w, int s) { return WeaponWord(w, 0x23 + s * 2); };
    int current[4] = {0, 0, 0, 0};
    if (type < 4) {
        const int equipped = M8(id, 0x88 + static_cast<std::uint32_t>(type));
        if (equipped == weapon) {
            mark = 2;
            return;
        }
        for (int s = 0; s < 4; ++s) {
            current[s] = equipped == 0xFF ? 0 : bonus(equipped, s);
        }
    } else if (type == 5) {
        if (M8(id, 0x8A) == weapon) {
            mark = 2;
            return;
        }
        for (int s = 0; s < 4; ++s) {
            for (std::uint32_t hand = 2; hand < 4; ++hand) {
                const int equipped = M8(id, 0x88 + hand);
                if (equipped != 0xFF) {
                    current[s] += bonus(equipped, s);
                }
            }
        }
    } else {
        return;  // 장신구: 원본은 앞 값을 그대로 둔다 (그리지도 않는다)
    }
    mark = 1;
    for (int s = 0; s < 4; ++s) {
        const int next = bonus(weapon, s);
        Delta& d = delta_[static_cast<std::size_t>(slot)][static_cast<std::size_t>(s)];
        if (current[s] < next) {
            d = {0, 1, kStatUp};
        } else if (next < current[s]) {
            d = {0, 2, kStatDown};
        } else {
            d = {1, 2, kStatSame};
        }
    }
}

// 0x00027B68: 동료마다 그림과 능력치 화살표 4개
void Menu::DrawComparison() {
    AnimStep();
    int x = party_x_ + field_.PanPx();
    auto& vga = e_.Vga();
    for (int i = 0; i < count_; ++i, x += 0x32) {
        const int mark = mark_[static_cast<std::size_t>(i)];
        if (mark == 1) {
            video::DrawPlanarSprite(vga, x, 0x62, WalkFrame(i, kWalkFrame[anim_]), D());
            Image(x + 0x18, 0x58, kStatLabels);
            int y = 0x58;
            for (int s = 0; s < 4; ++s, y += 8) {
                const Delta& d = delta_[static_cast<std::size_t>(i)][static_cast<std::size_t>(s)];
                Image(x + 0x27 + d.dx, y + d.dy, d.image);
            }
        } else if (mark == 2) {
            video::DrawPlanarSprite(vga, x, 0x5A, WalkFrame(i, kStandFrame), D());
            Image(x + 0x18, 0x58, kStatLabels);
            for (int s = 0, y = 0x58; s < 4; ++s, y += 8) {
                Image(x + 0x28, y + 2, kStatSame);
            }
        } else if (mark == 3) {
            video::DrawPlanarSpriteRemapped(vga, x, 0x5A, WalkFrame(i, kStandFrame), e_.shade, D());
            e_.DrawImageShaded(x + 0x18, 0x58, kStatLabels, D());
            for (int s = 0, y = 0x58; s < 4; ++s, y += 8) {
                e_.DrawImageShaded(x + 0x28, y + 2, kStatSame, D());
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 마법 상점

// 0x0002AA0C
void Menu::MagicShop(int number) {
    e_.ClearKeys();
    EnterMenu();
    LoadPrices("MAGICSHO.GUP", number);
    e_.LoadImageBank("IMENU.IMG");
    LoadParty();
    party_x_ = 0xAF - 0x0C * ((count_ - 1) + count_);
    cursor_ = 0;
    shop_mode_ = 1;
    while (true) {
        const int r = ShopWheel();
        if (r == 0) {
            MagicBuy();
        } else if (r == 3 || r == -1) {
            break;
        }
    }
    sets_.clear();
    prices_.clear();
    e_.ClearKeys();
    ExitMenu();
}

// 0x0002A8D8
void Menu::MagicBuy() {
    BuildBuyList(2);
    if (list_count_ <= 0) {
        return;
    }
    ShopPanels(1);
    int sel = 0;
    while (true) {
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            break;
        }
        if (key == 0x1C) {
            Sfx(8);
            Learn(list_[static_cast<std::size_t>(sel)], price_[static_cast<std::size_t>(sel)]);
        } else if (key == 0x4B) {
            if (sel > 0) {
                Sfx(0x0C);
                ScrollSpellShop(--sel, 1);
            }
        } else if (key == 0x4D) {
            if (sel < list_count_ - 1) {
                Sfx(0x0C);
                ScrollSpellShop(++sel, 2);
            }
        } else {
            DrawSpellShop(sel);
        }
    }
    RestoreField();
}

// 0x0002A4A4: 아이콘 5개, 이름, 마력, 값, 설명
void Menu::DrawSpellShop(int sel) {
    int x = 0x67;
    for (int i = 0, k = sel - 2; i < 5 && k < list_count_; ++i, ++k, x += 0x1F) {
        if (k < 0) {
            continue;
        }
        const int icon = MagicWord(list_[static_cast<std::size_t>(k)], 0x15) & 0xFFFF;
        if (k == sel) {
            e_.DrawPortrait(x, 0x95, icon, D());
        } else {
            e_.DrawPortraitShaded(x, 0x95, icon, D());
        }
    }
    DrawMoney();
    const int spell = list_[static_cast<std::size_t>(sel)];
    const std::uint8_t* record = e_.MagicRecord(spell);
    const std::string name = RecordText(record, 0, 0x15);
    e_.DrawTextShadow(0xAF - TextWidth(name), 0xA9, name, 0xD3, D());
    Image(0x5F, 0xB9, kManaLabel);
    e_.DrawDigitsRight(0x96, 0xBA, std::to_string(MagicByte(spell, 0x19)), D());
    e_.DrawDigitsRight(0xFA, 0xBA, std::to_string(price_[static_cast<std::size_t>(sel)]), D());
    Image(0xFB, 0xB9, kMoneyMark);
    const std::string text = RecordText(record, 0x1D, 60);
    if (0xAF - TextWidth(text) < 0x2D) {
        e_.DrawTextWrapped(0x32, 0x5A, 0x1E, text, 0xD3, D());
    } else {
        e_.DrawTextShadow(0xAF - TextWidth(text), 0x5A, text, 0xD3, D());
    }
    DrawArrows(sel);
    Present();
}

// 0x0002A77C
void Menu::ScrollSpellShop(int sel, int dir) {
    for (int f = 0; f < 7; ++f) {
        int x = kScrollX[1][dir] + kScrollStep[dir] * f;
        for (int i = 0, k = sel - dir; i < 4 && k < list_count_; ++i, ++k, x += 0x1F) {
            if (k >= 0) {
                e_.DrawPortraitShaded(x, 0x95, MagicWord(list_[static_cast<std::size_t>(k)], 0x15) & 0xFFFF, D());
            }
        }
        DrawMoney();
        DrawArrows(sel);
        Present();
    }
}

// 0x00029DF4: 아는 마법 비트 (+0x8E)
bool Menu::KnowsSpell(int id, int spell) const {
    return (M8(id, 0x8E + static_cast<std::uint32_t>(spell / 8)) & (1 << (spell % 8))) != 0;
}

// 0x00029ECC
void Menu::MarkLearners(int spell) {
    for (int i = 0; i < count_; ++i) {
        const int id = PartyId(i);
        auto& mark = mark_[static_cast<std::size_t>(i)];
        if (M16(id, 0x2F) < (MagicWord(spell, 0x17) & 0xFFFF)) {
            mark = 0;
        } else {
            mark = KnowsSpell(id, spell) ? 1 : 2;
        }
    }
}

// 0x0002A368: 배울 동료 고르기
void Menu::Learn(int spell, int price) {
    MarkLearners(spell);
    int frames = 1;
    int sel = 0;
    while (true) {
        DrawLearners(sel, spell, frames);
        frames = 1;
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return;
        }
        if (key == 0x1C) {
            if (state_.Mem32(0x7EA34) < price || mark_[static_cast<std::size_t>(sel)] != 2) {
                Sfx(0x0D);
            } else {
                Sfx(8);
                state_.SetMem32(0x7EA34, state_.Mem32(0x7EA34) - price);
                frames = 12;
            }
        } else if (key == 0x4B) {
            Sfx(0x0C);
            if (--sel < 0) {
                sel = 0;
            }
        } else if (key == 0x4D) {
            Sfx(0x0C);
            if (++sel >= count_) {
                sel = count_ - 1;
            }
        }
    }
}

// 0x00029F74: 동료들 (고른 동료는 내려 그린다). frames 12 면 고른 동료가 번쩍이며 마법을 배운다.
void Menu::DrawLearners(int sel, int spell, int frames) {
    const std::uint8_t* record = e_.MagicRecord(spell);
    const int icon = MagicWord(spell, 0x15) & 0xFFFF;
    const std::string name = RecordText(record, 0, 0x15);
    auto& vga = e_.Vga();
    for (int f = 0; f < frames; ++f) {
        AnimStep();
        int x = party_x_ + field_.PanPx();
        for (int i = 0; i < count_; ++i, x += 0x30) {
            const int y = i == sel ? 0x62 : 0x5A;
            const int mark = mark_[static_cast<std::size_t>(i)];
            const std::uint8_t* frame = WalkFrame(i, mark == 2 ? kWalkFrame[anim_] : kStandFrame);
            if (mark == 0) {
                video::DrawPlanarSpriteRemapped(vga, x, y, frame, e_.shade, D());
            } else {
                video::DrawPlanarSprite(vga, x, y, frame, D());
            }
            if (frames == 12 && mark == 2 && i == sel) {
                video::DrawPlanarSpriteSolid(vga, x, y, frame, static_cast<std::uint8_t>(0x40 + f), D());
            }
        }
        e_.DrawPortrait(0xA2 - TextWidth(name), 0x9B, icon, D());
        e_.DrawTextShadow(0xBC - TextWidth(name), 0x9B, name, 0xD3, D());
        if (frames == 1) {
            DrawMoney();
        } else if (frames == 12) {
            DrawMoneyCoin(f);
        }
        Present();
        e_.Delay(kCoinWait[f]);
    }
    if (frames == 12) {
        // 0x00029E68: 아는 마법 비트를 켠다
        const int id = PartyId(sel);
        const std::uint32_t at = 0x8E + static_cast<std::uint32_t>(spell / 8);
        SetM8(id, at, static_cast<std::uint8_t>(M8(id, at) | (1 << (spell % 8))));
        MarkLearners(spell);
    }
}

// ---------------------------------------------------------------------------
// 여관

// 0x0002B3CC
bool Menu::Inn(int number) {
    e_.ClearKeys();
    EnterMenu();
    LoadPrices("HOTEL.GUP", number);
    e_.LoadImageBank("IMENU.IMG");
    LoadParty();
    sets_.clear();  // 원본도 곧바로 0x0002793C 로 놓는다
    cursor_ = 0;
    shop_mode_ = 2;
    bool open = true;
    bool slept = false;
    while (open) {
        switch (ShopWheel()) {
            case 0:
                if (state_.Mem32(0x7EA34) - Price(0, 0) < 0) {
                    Sfx(0x0D);
                } else {
                    // 0x0002B300
                    const int r = InnConfirm(0);
                    if (r == 0) {
                        InnSleep();
                        open = false;
                        slept = true;
                    } else if (r == 1) {
                        RestoreField();
                    }
                }
                break;
            case 3:
                InnSave();
                break;
            case -1:
            case 6:
                open = false;
                break;
            default:
                break;
        }
    }
    prices_.clear();
    e_.ClearKeys();
    if (!slept) {
        ExitMenu();
    }
    return slept;
}

// 0x0002AD7C: 예/아니오. 원본은 Esc 를 받지 않는다. 예면 값을 치르고 동전이 돈다.
int Menu::InnConfirm(int which) {
    ShopPanels(3);
    int frames = 1;
    int sel = 0;
    bool on = true;
    while (on) {
        const int key = Key();
        if (key == 0x1C) {
            Sfx(8);
            if (sel == 0) {
                std::int32_t money = state_.Mem32(0x7EA34) - Price(which, 0);
                if (money < 0) {
                    money = 0;
                }
                state_.SetMem32(0x7EA34, money);
                frames = 12;
            }
            on = false;
        } else if (key == 0x4B) {
            Sfx(0x0C);
            sel = 0;
        } else if (key == 0x4D) {
            Sfx(0x0C);
            sel = 1;
        }
        DrawInnConfirm(sel, which, frames);
    }
    DrawInnConfirm(sel, which, 1);
    return sel;
}

// 0x0002AAE4
void Menu::DrawInnConfirm(int sel, int which, int frames) {
    const std::string question = e_.OriginalString(kInnQuestion[which]);
    const std::string price = std::to_string(Price(which, 0));
    for (int f = 0; f < frames; ++f) {
        DrawMoneyCoin(f);
        e_.DrawDigits(0xAF - TextWidth(price), 0x94, price, D());
        Image(TextWidth(price) + 0xB0 - kCoinDx[f], 0x93 - kCoinDy[f], kMoneyMark + f);
        e_.DrawTextShadow(0x6C, 0x5F, question, 0xD3, D());
        Image(sel == 0 ? 0x6D : 0xBB, 0xA3, kYes + sel);
        Present();
        e_.Delay(kCoinWait[f]);
    }
}

// 0x0002AE88: 값을 치르고 세이브 칸 화면
void Menu::InnSave() {
    if (InnConfirm(1) == 0) {
        Image(0x10, 0x10, kBackground);
        Image(0x10, 0x10, kSavePanel);
        Keep();
        SaveSlotScreen(e_, store_, false, [this](int slot) { Save(slot); });
    }
    RestoreField();
}

// 0x0002B0E8: 어두워진 화면에 동료들이 자는 그림, 음악이 끝나면 모두 낫는다
void Menu::InnSleep() {
    e_.LoadImageBank("SLEEP.IMG");
    state_.Var(4) = 0;  // 0x0007E2A8: 배경 음악 없음
    SDL_Log("inn: sleep music W_SLEEP.MFA (FM music is not implemented yet)");
    const auto fade = [&](bool in) {
        for (int k = 0; k <= 0x20; ++k) {
            const int step = in ? k : 0x20 - k;
            if (e_.faded_in != in) {
                e_.SetDacFraction(step, 0x20);
            }
            e_.SetMusicVolume(e_.music_volume * step / 32);
            if (k % 4 == 3) {
                e_.Clock().WaitRetrace();  // 원본은 기다리지 않는다. 포트는 페이드가 보이게 귀선을 기다린다.
            }
        }
    };
    fade(false);
    e_.faded_in = false;
    e_.FillPage(0, static_cast<std::uint32_t>(e_.shown));
    const int n = count_ < 1 ? 1 : count_;
    for (int i = 0; i < count_; ++i) {
        const int id = PartyId(i);
        const int index = e_.Rand() % 3 + id * 3;
        e_.DrawImage(kSleepX[n - 1][i], kSleepY[n - 1][i], static_cast<std::size_t>(index), S());
    }
    fade(true);
    e_.faded_in = true;
    // 원본은 잠자는 음악이 끝나기를 기다린다 (0x00071520). 음악은 7단계에서 옮기므로 지금은 3초 쉰다.
    e_.Delay(55);
    e_.LoadImageBank("IMENU.IMG");
    RestAll();
}

// 0x0002AFDC: 함께 다니는 동료와 소환수를 모두 낫게 한다
void Menu::RestAll() {
    for (int i = 0; i < count_; ++i) {
        const int id = PartyId(i);
        SetM16(id, 0x0F, M16(id, 0x11));
        SetM16(id, 0x13, M16(id, 0x15));
        for (std::uint32_t k = 0; k < 12; ++k) {
            SetM8(id, 0x6F + k, M8(id, 0x7B + k));
        }
        SetM8(id, 0x87, 1);
    }
    for (std::uint32_t i = 0; i < 7; ++i) {
        const std::uint32_t base = 0x80AFC + i * 0x2E;
        if (state_.Mem8(base) != 0) {
            state_.SetMem16(base + 0x26, state_.Mem16(base + 0x28));
        }
    }
}

}  // namespace protocoss::game

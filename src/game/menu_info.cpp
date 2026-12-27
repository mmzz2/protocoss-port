// 구슬·소환수 정보 화면 (원본에 없는 화면). menu.h 참고.
//
// STATUS 화면에서 스페이스(또는 엔터)를 누르면 그 동료의 구슬 화면, 한 번 더 누르면 소환수 화면, 또 누르면
// STATUS 로 돌아간다. 좌우는 STATUS 처럼 동료를 바꾼다. 값은 세이브 기록 그대로 읽는다:
//   동료 +0x32 장착한 구슬(1~12), +0x33 구슬별 레벨, +0x3F 구슬별 다음 레벨까지 경험치(u32),
//   +0x6F 구슬별 기운, +0x7B 구슬별 최대 기운. 구슬 n 의 이름은 WEAPON.LST 0xA3 + n - 1.
//   소환수 0x00080AFC + k x 0x2E: +0x00 있음, +0x01 이름, +0x16 기술, +0x24 레벨, +0x26 기운,
//   +0x28 최대 기운, +0x2A 다음 레벨까지 남은 값 (부를 때마다 레벨 x 10 씩 준다, 5 가 최고)
#include <algorithm>
#include <cstdio>
#include <string>

#include "core/formats/font.h"
#include "game/cheats.h"
#include "game/engine.h"
#include "game/game_state.h"
#include "game/menu.h"

namespace protocoss::game {

namespace {

constexpr int kBackgroundImage = 0x60;
constexpr int kSlash = 0xE6;  // STATUS 화면의 빗금 그림 (원본 글자 함수는 '/' 를 줄바꿈으로 쓴다)
constexpr int kOrbCount = 12;
constexpr int kFirstOrbWeapon = 0xA3;
constexpr int kOrbMaxLevel = 10;
constexpr int kSummonCount = 7;
constexpr int kSummonMaxLevel = 5;
constexpr std::uint32_t kSummonBase = 0x80AFC;
constexpr int kTop = 0x24;   // 머리글 줄
constexpr int kStep = 0x11;  // 줄 간격 (글자 높이 16)
constexpr std::uint8_t kLabel = 0xD3, kValue = 0x50, kDim = 0x58;

std::string J(const char* utf8) { return formats::Utf8ToJohab(utf8); }

bool EndsWith(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// "OO의 구슬", "OO 구슬" -> "OO" (조합형 그대로)
std::string ShortOrbName(std::string s) {
    const std::string orb = J("구슬");
    const std::string of = J("의");
    if (EndsWith(s, orb)) {
        s.erase(s.size() - orb.size());
        while (!s.empty() && s.back() == ' ') {
            s.pop_back();
        }
        if (EndsWith(s, of)) {
            s.erase(s.size() - of.size());
        }
    }
    return s;
}

}  // namespace

int Menu::InfoRows() { return (0xD8 - 16 - kTop) / kStep; }  // 머리글 아래에 보이는 줄 수

void Menu::InfoPanel(const char* title) {
    Image(0x10, 0x10, kBackgroundImage);
    DrawBar(0x10 + (0x140 - 112) / 2, 0x11, TextBar(title));
    Keep();
}

// 지금/최대 (빗금은 그림으로)
void Menu::DrawRatio(int x, int y, int now, int max, std::uint8_t color) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%3d", now);
    e_.DrawTextShadow(x, y, buf, color, D());
    Image(x + 24, y + 4, kSlash);
    std::snprintf(buf, sizeof(buf), "%d", max);
    e_.DrawTextShadow(x + 32, y, buf, color, D());
}

int Menu::OrbList(int id, int* out) const {
    int n = 0;
    const int equipped = M8(id, 0x32);
    for (int o = 1; o <= kOrbCount; ++o) {
        if (M8(id, 0x33 + static_cast<std::uint32_t>(o - 1)) != 0 || o == equipped) {
            out[n++] = o;
        }
    }
    return n;
}

void Menu::DrawOrbInfo(int id, int& scroll) {
    int orbs[kOrbCount];
    const int n = OrbList(id, orbs);
    const int rows = InfoRows();
    scroll = std::clamp(scroll, 0, std::max(0, n - rows));
    const int equipped = M8(id, 0x32);
    std::string name;
    for (std::uint32_t i = 0; i < 10 && M8(id, i) != 0; ++i) {
        name += static_cast<char>(M8(id, i));
    }
    e_.DrawTextShadow(0x18, kTop, name, kValue, D());
    e_.DrawTextShadow(0x70, kTop, J("레벨"), kLabel, D());
    e_.DrawTextShadow(0x98, kTop, J("남은 경험"), kLabel, D());
    e_.DrawTextShadow(0xF0, kTop, J("기운"), kLabel, D());
    if (n == 0) {
        e_.DrawTextShadow(0x18, kTop + kStep, J("구슬이 없다"), kLabel, D());
    }
    char buf[32];
    for (int r = 0; r < rows && scroll + r < n; ++r) {
        const int o = orbs[scroll + r];
        const auto k = static_cast<std::uint32_t>(o - 1);
        const int y = kTop + (r + 1) * kStep;
        const std::uint8_t color = o == equipped ? kValue : kLabel;
        if (o == equipped) {
            e_.DrawTextShadow(0x10, y, ">", kValue, D());
        }
        e_.DrawTextShadow(0x18, y, ShortOrbName(RecordText(e_.WeaponRecord(kFirstOrbWeapon + o - 1), 0, 0x15)), color, D());
        const int level = M8(id, 0x33 + k);
        std::snprintf(buf, sizeof(buf), "%2d", level);
        e_.DrawTextShadow(0x78, y, buf, color, D());
        if (level >= kOrbMaxLevel) {
            e_.DrawTextShadow(0xA8, y, J("최고"), kDim, D());
        } else {
            std::snprintf(buf, sizeof(buf), "%6u", state_.Mem32(Member(id, 0x3F + k * 4)));
            e_.DrawTextShadow(0x98, y, buf, color, D());
        }
        DrawRatio(0xE8, y, M8(id, 0x6F + k), M8(id, 0x7B + k), color);
    }
    // 더 있으면 오른쪽에 위·아래 표시 (위·아래 키로 넘긴다)
    if (scroll > 0) {
        e_.DrawTextShadow(0x140, kTop + kStep, "^", kValue, D());
    }
    if (scroll + rows < n) {
        e_.DrawTextShadow(0x140, kTop + rows * kStep, "v", kValue, D());
    }
    Present();
}

void Menu::DrawSummonInfo() {
    const auto at = [](int k, int off) { return kSummonBase + static_cast<std::uint32_t>(k * 0x2E + off); };
    const auto text = [&](int k, int off, int max) {
        std::string s;
        for (int i = 0; i < max; ++i) {
            const std::uint8_t c = state_.Mem8(at(k, off + i));
            if (c == 0) {
                break;
            }
            s += static_cast<char>(c);
        }
        return s;
    };
    int rows[kSummonCount];
    int n = 0;
    for (int k = 0; k < kSummonCount; ++k) {
        if (state_.Mem8(at(k, 0)) != 0) {
            rows[n++] = k;
        }
    }
    e_.DrawTextShadow(0x18, kTop, J("소환수"), kLabel, D());
    e_.DrawTextShadow(0x70, kTop, J("레벨"), kLabel, D());
    e_.DrawTextShadow(0xA8, kTop, J("기운"), kLabel, D());
    e_.DrawTextShadow(0xE0, kTop, J("남은 횟수"), kLabel, D());
    if (n == 0) {
        e_.DrawTextShadow(0x18, kTop + kStep, J("소환수가 없다"), kLabel, D());
    }
    const int scale = e_.CheatOn(Cheat::kOrbExp) ? 16 : 1;  // battle_summon.cpp SummonSpend 와 같은 배율
    char buf[32];
    for (int r = 0; r < n; ++r) {
        const int k = rows[r];
        const int y = kTop + (r + 1) * kStep;
        e_.DrawTextShadow(0x18, y, text(k, 0x01, 0x15), kValue, D());
        const int level = state_.Mem8(at(k, 0x24));
        std::snprintf(buf, sizeof(buf), "%2d", level);
        e_.DrawTextShadow(0x78, y, buf, kLabel, D());
        DrawRatio(0xA0, y, state_.Mem16(at(k, 0x26)), state_.Mem16(at(k, 0x28)), kLabel);
        if (level >= kSummonMaxLevel || level <= 0) {
            e_.DrawTextShadow(0xE8, y, J("최고"), kDim, D());
        } else {
            // 부를 때마다 남은 값이 레벨 x 10 (치트면 16배) 씩 줄고, 그 몫이 남은 값 이상인 번에 레벨이 오른다
            const int per_use = level * 10 * scale;
            const int remain = state_.Mem16(at(k, 0x2A));
            std::snprintf(buf, sizeof(buf), "%3d", std::max(1, (remain + per_use - 1) / per_use));
            e_.DrawTextShadow(0xE8, y, buf + J("회"), kLabel, D());
        }
    }
    Present();
}

}  // namespace protocoss::game

// 치트와 편의 기능 (원본 게임에는 없는 것). 켜고 끄는 값은 앱 설정 파일에 비트 묶음으로 남는다.
// 세이브 파일에는 아무것도 더하지 않는다: 치트를 끄면 원본과 똑같이 돌아간다.
#pragma once

#include <array>
#include <cstdint>

namespace protocoss::game {

enum class Cheat : std::uint32_t {
    kExpMoney = 1u << 0,      // 전투 경험치와 돈 16배
    kDamage = 1u << 1,        // 동료가 주는 피해 10배
    kInvincible = 1u << 2,    // 동료가 피해와 상태 이상을 받지 않는다
    kFewerBattles = 1u << 3,  // 무작위 전투 빈도: 단계의 낮은 비트 (아래 EncounterLevel)
    kFast = 1u << 4,          // 게임 속도 2배 (앱이 시계를 두 배로 돌린다)
    kInfiniteMp = 1u << 5,    // 마력, 구슬 기운, 소환수 기운이 줄지 않는다
    kSureFlee = 1u << 6,      // 도망이 언제나 성공한다 (스크립트 전투는 원본처럼 실패)
    kHealAfter = 1u << 7,     // 이긴 뒤 살아 있는 동료의 체력과 마력을 모두 채운다
    kOrbExp = 1u << 8,        // 구슬 경험치와 소환수 경험치 16배
    kSaveAnywhere = 1u << 9,  // 저장을 막는 곳에서도 메뉴의 저장 칸을 쓸 수 있다
    kEnemyGauge = 1u << 11,   // 전투에서 몬스터의 차례 게이지를 그린다 (보기만 바뀐다)
    kFewerBattlesHigh = 1u << 10,  // 무작위 전투 빈도: 단계의 높은 비트 (1.0.2 까지의 "절반" 설정이 그대로 이어지게 따로 둔다)
};

struct CheatInfo {
    Cheat bit;
    const char* label;  // UTF-8, 설정 화면에 쓴다
    int choices = 2;    // 값의 수. 2 면 켬/끔, 그보다 많으면 CheatValueName 의 단계
};

inline constexpr std::array<CheatInfo, 11> kCheatList = {{
    {Cheat::kExpMoney, "경험치와 돈 16배"},
    {Cheat::kDamage, "공격 피해 10배"},
    {Cheat::kInvincible, "무적"},
    {Cheat::kFewerBattles, "무작위 전투 빈도", 4},
    {Cheat::kFast, "게임 속도 2배"},
    {Cheat::kInfiniteMp, "마력 무한"},
    {Cheat::kSureFlee, "도망 언제나 성공"},
    {Cheat::kHealAfter, "전투 뒤 모두 회복"},
    {Cheat::kOrbExp, "구슬 소환수 경험치 16배"},
    {Cheat::kSaveAnywhere, "아무 데서나 저장"},
    {Cheat::kEnemyGauge, "적 차례 게이지 보기"},
}};

inline constexpr std::uint32_t kAllCheats = (1u << 12) - 1;

// 켜고 끄는 값이 아니라 한 번 실행하는 항목: 타나토스의 구슬(무기 번호 174, 구슬 12)을 하나 얻는다.
// 원본은 이 구슬을 데이터에만 두고 주는 곳이 없다 (스크립트 획득 명령, 상점, 시작 데이터 어디에도 없다).
// 설정 화면이나 메뉴의 치트 화면에서 고르면 걸어 두고, 필드로 돌아오면 원본 획득 알림과 함께 준다.
inline constexpr const char* kOrbGiftLabel = "타나토스의 구슬 얻기";
inline constexpr int kOrbGiftWeapon = 174;

// 무작위 전투 빈도 단계: 0 그대로, 1 절반, 2 4분의 1, 3 8분의 1
inline int EncounterLevel(std::uint32_t bits) {
    return ((bits & static_cast<std::uint32_t>(Cheat::kFewerBattles)) ? 1 : 0) |
           ((bits & static_cast<std::uint32_t>(Cheat::kFewerBattlesHigh)) ? 2 : 0);
}

// 항목의 지금 값 (0 = 끔)
inline int CheatValue(std::uint32_t bits, const CheatInfo& c) {
    if (c.bit == Cheat::kFewerBattles) {
        return EncounterLevel(bits);
    }
    return (bits & static_cast<std::uint32_t>(c.bit)) ? 1 : 0;
}

inline std::uint32_t SetCheatValue(std::uint32_t bits, const CheatInfo& c, int value) {
    const auto low = static_cast<std::uint32_t>(c.bit);
    bits &= ~low;
    if (value & 1) {
        bits |= low;
    }
    if (c.bit == Cheat::kFewerBattles) {
        const auto high = static_cast<std::uint32_t>(Cheat::kFewerBattlesHigh);
        bits &= ~high;
        if (value & 2) {
            bits |= high;
        }
    }
    return bits;
}

// 값의 이름 (UTF-8). 원본 글자 함수는 '/' 를 줄바꿈으로 쓰므로 분수는 한글로 쓴다.
inline const char* CheatValueName(const CheatInfo& c, int value) {
    if (c.choices <= 2) {
        return value ? "켬" : "끔";
    }
    static constexpr const char* kEncounter[4] = {"끔", "절반", "4분의1", "8분의1"};
    return kEncounter[value & 3];
}

}  // namespace protocoss::game

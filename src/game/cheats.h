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
    kFewerBattles = 1u << 3,  // 무작위 전투 절반
    kFast = 1u << 4,          // 게임 속도 2배 (앱이 시계를 두 배로 돌린다)
    kInfiniteMp = 1u << 5,    // 마력, 구슬 기운, 소환수 기운이 줄지 않는다
    kSureFlee = 1u << 6,      // 도망이 언제나 성공한다 (스크립트 전투는 원본처럼 실패)
    kHealAfter = 1u << 7,     // 이긴 뒤 살아 있는 동료의 체력과 마력을 모두 채운다
    kOrbExp = 1u << 8,        // 구슬 경험치와 소환수 경험치 16배
    kSaveAnywhere = 1u << 9,  // 저장을 막는 곳에서도 메뉴의 저장 칸을 쓸 수 있다
};

struct CheatInfo {
    Cheat bit;
    const char* label;  // UTF-8, 설정 화면에 쓴다
};

inline constexpr std::array<CheatInfo, 10> kCheatList = {{
    {Cheat::kExpMoney, "경험치와 돈 16배"},
    {Cheat::kDamage, "공격 피해 10배"},
    {Cheat::kInvincible, "무적"},
    {Cheat::kFewerBattles, "무작위 전투 절반"},
    {Cheat::kFast, "게임 속도 2배"},
    {Cheat::kInfiniteMp, "마력 무한"},
    {Cheat::kSureFlee, "도망 언제나 성공"},
    {Cheat::kHealAfter, "전투 뒤 모두 회복"},
    {Cheat::kOrbExp, "구슬 소환수 경험치 16배"},
    {Cheat::kSaveAnywhere, "아무 데서나 저장"},
}};

inline constexpr std::uint32_t kAllCheats = (1u << kCheatList.size()) - 1;

}  // namespace protocoss::game

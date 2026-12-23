// 저장되는 게임 상태: START.DAT / SAVEn.DAT 와 같은 구조 (로더 PROTOCOS.EXE 0x0001BB74).
//
// 파일 전체를 바이트 그대로 들고 있고, 지금 쓰는 칸만 접근자로 연다. 저장할 때 원본과 같은 파일을
// 다시 만들 수 있도록 나머지 칸은 건드리지 않는다. 칸의 의미는 쓰는 기능을 옮기면서 채운다.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace protocoss::game {

class GameState {
public:
    static constexpr int kVarCount = 300;

    static std::optional<GameState> Parse(std::vector<std::uint8_t> file);

    // ---- 위치 ----
    std::string LocationNameRaw() const;   // +0x00, 0x50바이트 조합형 (0x0007D818)
    std::uint32_t Area() const { return U32(0x5C); }       // 0x0007E03C
    std::uint32_t MapIndex() const { return U32(0x60); }   // 0x0007D7F8
    std::uint32_t ScrollX() const { return U32(0x64); }    // 0x0007D7FC
    std::uint32_t ScrollY() const { return U32(0x68); }    // 0x0007D800
    std::uint32_t PlayerX() const { return U32(0x6C); }    // 0x0007E1E4
    std::uint32_t PlayerY() const { return U32(0x70); }    // 0x0007E1E8

    // ---- 스크립트 변수 (0x0007E2A0, 300워드) ----
    // 0번은 현재 이벤트, 1번은 이벤트 인자. 297번은 이동 속도, 298·299번은 음량 단계로 쓰인다.
    std::uint16_t& Var(int i) { return vars_[static_cast<std::size_t>(i)]; }
    std::uint16_t Var(int i) const { return vars_[static_cast<std::size_t>(i)]; }

    // ---- 원본 메모리 주소로 여는 세이브 칸 ----
    // 원본 코드를 그대로 옮기기 쉽도록, 원본의 전역 변수 주소(예: 돈 0x0007EA34, 동료 0x0007EB10 + n x 0x99)를
    // 파일 안의 위치로 바꿔 준다. 세이브에 없는 주소면 EngineError 를 던진다. 스크립트 변수는 Var 로 연다.
    std::uint8_t& Mem8(std::uint32_t addr);
    std::int32_t Mem32(std::uint32_t addr) const;
    void SetMem32(std::uint32_t addr, std::int32_t value);
private:
    std::uint32_t U32(std::size_t o) const;
    std::size_t Offset(std::uint32_t addr, std::size_t bytes) const;

    std::vector<std::uint8_t> raw_;
    std::vector<std::uint16_t> vars_ = std::vector<std::uint16_t>(kVarCount, 0);
};

// 파일 안의 위치 (0x0001BB74 의 읽기 순서에서 계산)
inline constexpr std::size_t kStateVarsOffset = 0x926;  // 인물 11명 x 153바이트, 소환수 7 x 46바이트 뒤
inline constexpr std::size_t kStateMinimumSize = kStateVarsOffset + 2 * GameState::kVarCount + 2;

}  // namespace protocoss::game

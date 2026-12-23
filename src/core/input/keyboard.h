// 원본 키보드 인터럽트가 채우던 스캔코드 상태표 흉내.
//
// 원본은 키 256개의 상태를 표로 두고, 방향키 같은 확장 키(E0 접두)는 (코드 | 0x80) 칸을 쓴다
// (예: 위쪽 화살표 = 0xC8). 스페이스·엔터·Esc 같은 키는 게임이 읽고 나서 지운다.
// 메인 스레드가 Press/Release 하고 게임 스레드가 읽는다.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace protocoss::input {

// DOS 스캔코드 (세트 1). 확장 키는 0x80 을 더한 값.
namespace scan {
inline constexpr std::uint8_t kEsc = 0x01;
inline constexpr std::uint8_t kEnter = 0x1C;
inline constexpr std::uint8_t kCtrl = 0x1D;
inline constexpr std::uint8_t kSpace = 0x39;
inline constexpr std::uint8_t kUp = 0xC8;
inline constexpr std::uint8_t kLeft = 0xCB;
inline constexpr std::uint8_t kRight = 0xCD;
inline constexpr std::uint8_t kDown = 0xD0;
}  // namespace scan

class Keyboard {
public:
    // ---- 메인 스레드 ----
    // 누름. 자동 반복으로 다시 눌려도 부른다 (원본 키보드의 타이프매틱 반복과 같다).
    void Press(std::uint8_t code) {
        state_[code].store(1, std::memory_order_relaxed);
        last_pressed_.store(code, std::memory_order_relaxed);
    }
    // 뗌. 게임이 직접 지우는 키(래치)는 떼어도 지우지 않는다.
    void Release(std::uint8_t code);
    void ReleaseAll();

    // ---- 게임 스레드 ----
    bool Down(std::uint8_t code) const { return state_[code].load(std::memory_order_relaxed) != 0; }
    // 눌렸는지 보고 지운다.
    bool Take(std::uint8_t code) { return state_[code].exchange(0, std::memory_order_relaxed) != 0; }
    // 마지막으로 누른 키 (원본 0x00071520: 키보드 인터럽트가 누를 때마다 스캔코드를 넣는다). 0 = 없음
    std::uint8_t LastPressed() const { return last_pressed_.load(std::memory_order_relaxed); }
    void ClearLastPressed() { last_pressed_.store(0, std::memory_order_relaxed); }

private:
    std::array<std::atomic<std::uint8_t>, 256> state_{};
    std::atomic<std::uint8_t> last_pressed_{0};
};

// 게임이 읽은 뒤 지우는 키인가
bool IsLatchedKey(std::uint8_t code);

}  // namespace protocoss::input

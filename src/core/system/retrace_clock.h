// 원본의 시간 흐름 흉내.
//
// 원본 게임 코드는 "그리기 -> 수직 귀선 대기 -> BIOS 틱 n개 대기" 처럼 흐름을 막는 방식으로 짜여 있다.
// 포트는 게임 로직을 별도 스레드(게임 스레드)에서 원본과 같은 흐름으로 돌리고, 그 스레드는
// 여기서 메인 스레드가 만드는 가상 귀선 신호(약 70Hz)를 기다린다.
//
//   메인 스레드: Advance() 로 귀선 수를 늘린다 (실제 경과 시간 기준). 일시정지 중에는 늘리지 않는다.
//   게임 스레드: WaitRetrace() 에서 다음 귀선까지 멈춘다. 이때 화면을 내보낸다(Presenter).
//
// BIOS 틱(약 18.2Hz, 원본의 지연 함수가 쓰는 0x46C 카운터)은 귀선 수에서 계산한다.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <stdexcept>

namespace protocoss::system {

inline constexpr double kVgaRefreshHz = 70.086;                 // 320x200 256색 모드의 화면 주기
inline constexpr double kBiosTickHz = 1193182.0 / 65536.0;      // 18.2065Hz

// 게임 스레드를 끝낼 때 원본식 반복문을 빠져나오려고 던진다.
struct QuitRequested : std::exception {
    const char* what() const noexcept override { return "quit requested"; }
};

class RetraceClock {
public:
    // 게임 스레드가 귀선을 기다리기 직전에 부른다 (화면 내보내기).
    using Presenter = std::function<void()>;

    void SetPresenter(Presenter p) { presenter_ = std::move(p); }

    // BIOS 틱마다 게임 스레드에서 부르는 함수 (원본의 타이머 인터럽트 0x0002BEB9 자리).
    // 귀선을 기다린 뒤, 그사이 지난 틱 수만큼 부른다.
    using TickHook = std::function<void()>;
    void SetTickHook(TickHook hook) { tick_hook_ = std::move(hook); }

    // 자동 진행: 기다리지 않고 귀선마다 수를 하나씩 늘린다 (도구·테스트용).
    void SetAutoAdvance(bool on) { auto_advance_ = on; }

    // ---- 메인 스레드 ----
    void Advance(std::uint64_t retraces);
    void RequestQuit();

    // ---- 게임 스레드 ----
    void WaitRetrace();
    // BIOS 틱 n개가 지날 때까지 기다린다 (PROTOCOS.EXE 0x00010660).
    void DelayTicks(int ticks);
    std::uint64_t Retraces() const;
    std::uint32_t BiosTicks() const;
    bool QuitPending() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::uint64_t retraces_ = 0;
    bool quit_ = false;
    bool auto_advance_ = false;
    Presenter presenter_;
    TickHook tick_hook_;
    std::uint32_t ticks_seen_ = 0;  // 게임 스레드만 쓴다
};

}  // namespace protocoss::system

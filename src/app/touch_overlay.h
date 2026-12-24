// 터치 조작 오버레이. 화면 왼쪽에 방향 패드, 오른쪽에 확인·스페이스·취소 단추를 그리고, 손가락이 닿은 곳을
// 원본 키보드 상태표(input::Keyboard)의 키 누름으로 바꾼다. 원본 게임은 키보드만 쓰므로 엔진은 그대로다.
//
// 그리기와 판정은 창의 픽셀 좌표로 한다 (게임 화면은 가운데 4:3, 오버레이는 양옆 여백까지 쓴다).
// 오른쪽 위 작은 단추는 포트 설정 화면을 연다 (settings_screen.h). 표시 방식(보임·흐림·숨김)은 거기서 바꾸고,
// 설정 파일에 남긴다 (settings.h).
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <map>

namespace protocoss::input {
class Keyboard;
}

namespace protocoss::app {

enum class TouchMode { kShown = 0, kDim = 1, kHidden = 2 };

class TouchOverlay {
public:
    explicit TouchOverlay(input::Keyboard& keyboard) : keyboard_(keyboard) {}

    void SetMode(TouchMode mode) { mode_ = mode; }
    TouchMode Mode() const { return mode_; }
    // 손가락 입력이 한 번이라도 있었는가 (데스크톱은 그때부터 보인다)
    bool Active() const { return active_; }
    void SetActive(bool active) { active_ = active; }

    // 손가락 이벤트를 처리한다. 오른쪽 위 설정 단추를 눌렀으면 true.
    bool HandleEvent(SDL_Renderer* renderer, const SDL_Event& event);
    // 창 좌표로 그린다 (게임 화면을 그린 뒤 부른다)
    void Render(SDL_Renderer* renderer);
    // 모든 손가락을 뗀다 (백그라운드로 갈 때)
    void ReleaseAll();

private:
    enum Control : int { kNone = -1, kUp, kDown, kLeft, kRight, kEnter, kSpace, kEsc, kModeButton, kCount };

    struct Layout {
        float w = 0, h = 0;
        float pad_cx = 0, pad_cy = 0, pad_r = 0;
        std::array<SDL_FRect, 3> buttons{};  // 확인, 스페이스, 취소
        SDL_FRect mode{};
    };

    Layout Compute(SDL_Renderer* renderer) const;
    // 한 손가락이 누르는 컨트롤 (방향 패드는 대각선이면 둘)
    std::uint32_t Hit(const Layout& l, float x, float y) const;
    void Apply();

    input::Keyboard& keyboard_;
    TouchMode mode_ = TouchMode::kShown;
    bool active_ = false;
    std::map<SDL_FingerID, std::uint32_t> fingers_;  // 손가락마다 누른 컨트롤 비트
    std::uint32_t pressed_ = 0;                       // 지금 누른 컨트롤 비트 (키로 보낸 것)
    // 짧게 톡 쳐도 게임이 읽을 수 있게 키는 적어도 kMinHoldMs 동안 누른 채로 둔다
    static constexpr Uint64 kMinHoldMs = 100;
    std::array<Uint64, 8> pressed_at_{};
};

}  // namespace protocoss::app

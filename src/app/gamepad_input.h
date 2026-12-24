// 게임패드 입력. 방향 패드와 왼쪽 아날로그 스틱은 방향키로, A·B·X 단추는 스페이스·Esc·엔터로 바꿔
// 원본 키보드 상태표(input::Keyboard)에 누른다. 원본 게임은 키보드만 쓰므로 엔진은 그대로다.
//
// 단추는 패드에 적힌 글자(SDL_GetGamepadButtonLabel)로 고른다. 그래서 A 가 아래에 있는 패드와
// 오른쪽에 있는 패드 모두 A 가 스페이스다. 글자를 모르는 패드는 위치(아래·오른쪽·왼쪽)로 고른다.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <map>

namespace protocoss::input {
class Keyboard;
}

namespace protocoss::app {

class GamepadInput {
public:
    explicit GamepadInput(input::Keyboard& keyboard) : keyboard_(keyboard) {}
    ~GamepadInput();

    // 게임패드 이벤트(연결·해제·단추·축)를 처리한다. 처리했으면 true.
    bool HandleEvent(const SDL_Event& event);
    // 매 프레임 부른다: 최소 유지 시간이 지난 키를 뗀다
    void Update();
    // 연결된 게임패드가 있는가
    bool Connected() const { return !pads_.empty(); }
    // 게임패드로 조작하고 있는가 (터치 조작을 감춘다). 연결만으로는 정하지 않는다: Android 는 방향키가 있는
    // 내장 입력 장치(에뮬레이터 키보드 등)도 게임패드로 알리기 때문이다. 단추나 스틱을 쓰면 켜지고,
    // 화면을 만지거나(StopUsing) 게임패드가 모두 빠지면 꺼진다.
    bool InUse() const { return in_use_; }
    void StopUsing() { in_use_ = false; }
    // 모든 키를 뗀다 (백그라운드로 갈 때)
    void ReleaseAll();

private:
    enum Control : int { kUp, kDown, kLeft, kRight, kSpace, kEsc, kEnter, kCount };

    struct Pad {
        SDL_Gamepad* handle = nullptr;
        std::uint32_t buttons = 0;  // 단추로 누른 컨트롤 비트
        std::uint32_t stick = 0;    // 스틱으로 누른 컨트롤 비트
    };

    void Open(SDL_JoystickID id);
    void Close(SDL_JoystickID id);
    int ControlOf(SDL_Gamepad* pad, SDL_GamepadButton button) const;
    void Apply();

    input::Keyboard& keyboard_;
    std::map<SDL_JoystickID, Pad> pads_;
    std::uint32_t pressed_ = 0;  // 지금 누른 컨트롤 비트 (키로 보낸 것)
    std::uint32_t wanted_ = 0;   // 패드가 누르고 있는 컨트롤 비트
    bool in_use_ = false;
    // 짧게 눌러도 게임이 읽을 수 있게 키는 적어도 kMinHoldMs 동안 누른 채로 둔다 (터치와 같다)
    static constexpr Uint64 kMinHoldMs = 100;
    std::array<Uint64, kCount> pressed_at_{};
};

}  // namespace protocoss::app

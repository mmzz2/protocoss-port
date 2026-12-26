#include "app/gamepad_input.h"

#include "core/input/keyboard.h"

namespace protocoss::app {

namespace {

// 스틱이 이만큼 기울면 누르고, 이보다 덜 기울면 뗀다 (경계에서 떨리지 않게 둘을 나눈다)
constexpr int kStickPress = 16000;
constexpr int kStickRelease = 11000;

std::uint8_t CodeOf(int control) {
    static constexpr std::uint8_t kCodes[] = {input::scan::kUp,    input::scan::kDown, input::scan::kLeft,
                                              input::scan::kRight, input::scan::kSpace, input::scan::kEsc,
                                              input::scan::kEnter};
    return kCodes[control];
}

}  // namespace

GamepadInput::~GamepadInput() {
    for (auto& [id, pad] : pads_) {
        SDL_CloseGamepad(pad.handle);
    }
}

void GamepadInput::Open(SDL_JoystickID id) {
    if (pads_.count(id) != 0) {
        return;
    }
    SDL_Gamepad* handle = SDL_OpenGamepad(id);
    if (!handle) {
        SDL_Log("gamepad: open failed: %s", SDL_GetError());
        return;
    }
    const char* name = SDL_GetGamepadName(handle);
    SDL_Log("gamepad: connected (%s)", name ? name : "unknown");
    pads_[id].handle = handle;
}

void GamepadInput::Close(SDL_JoystickID id) {
    auto it = pads_.find(id);
    if (it == pads_.end()) {
        return;
    }
    SDL_CloseGamepad(it->second.handle);
    pads_.erase(it);
    SDL_Log("gamepad: disconnected");
    if (pads_.empty()) {
        in_use_ = false;
    }
    Apply();
}

int GamepadInput::ControlOf(SDL_Gamepad* pad, SDL_GamepadButton button) const {
    switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return kUp;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return kDown;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return kLeft;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return kRight;
        // Select. Android 는 기기의 뒤로 가기 키도 이 단추로 보낸다 (SDL 이 AKEYCODE_BACK 을 BACK 으로 바꾼다).
        // 그래서 Esc 로 쓴다: 게임에서는 취소, 타이틀에서는 앱 종료.
        case SDL_GAMEPAD_BUTTON_BACK: return kEsc;
        default: break;
    }
    switch (SDL_GetGamepadButtonLabel(pad, button)) {
        case SDL_GAMEPAD_BUTTON_LABEL_A: return kSpace;
        case SDL_GAMEPAD_BUTTON_LABEL_B: return kEsc;
        case SDL_GAMEPAD_BUTTON_LABEL_X: return kEnter;
        case SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN: break;
        default: return -1;  // Y, 플레이스테이션 기호 등은 아래 위치로
    }
    switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return kSpace;
        case SDL_GAMEPAD_BUTTON_EAST: return kEsc;
        case SDL_GAMEPAD_BUTTON_WEST: return kEnter;
        default: return -1;
    }
}

bool GamepadInput::HandleEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            Open(event.gdevice.which);
            return true;
        case SDL_EVENT_GAMEPAD_REMOVED:
            Close(event.gdevice.which);
            return true;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            auto it = pads_.find(event.gbutton.which);
            if (it == pads_.end()) {
                return true;
            }
            const int c = ControlOf(it->second.handle, static_cast<SDL_GamepadButton>(event.gbutton.button));
            if (c >= 0) {
                if (event.gbutton.down) {
                    it->second.buttons |= 1u << c;
                    in_use_ = true;
                } else {
                    it->second.buttons &= ~(1u << c);
                }
                Apply();
            }
            return true;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            auto it = pads_.find(event.gaxis.which);
            if (it == pads_.end()) {
                return true;
            }
            int neg = -1;
            int pos = -1;
            if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
                neg = kLeft;
                pos = kRight;
            } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
                neg = kUp;
                pos = kDown;
            } else {
                return true;
            }
            const int v = event.gaxis.value;
            std::uint32_t& s = it->second.stick;
            const auto set = [&](int c, bool on_press, bool on_release) {
                const std::uint32_t bit = 1u << c;
                if (on_press) {
                    s |= bit;
                } else if (on_release) {
                    s &= ~bit;
                }
            };
            set(neg, v <= -kStickPress, v > -kStickRelease);
            set(pos, v >= kStickPress, v < kStickRelease);
            if (v <= -kStickPress || v >= kStickPress) {
                in_use_ = true;
            }
            Apply();
            return true;
        }
        default:
            return false;
    }
}

void GamepadInput::Apply() {
    wanted_ = 0;
    for (const auto& [id, pad] : pads_) {
        wanted_ |= pad.buttons | pad.stick;
    }
    Update();
}

void GamepadInput::Update() {
    const Uint64 t = SDL_GetTicks();
    for (int c = 0; c < kCount; ++c) {
        const std::uint32_t bit = 1u << c;
        if ((wanted_ & bit) && !(pressed_ & bit)) {
            keyboard_.Press(CodeOf(c));
            pressed_at_[static_cast<std::size_t>(c)] = t;
            pressed_ |= bit;
        } else if (!(wanted_ & bit) && (pressed_ & bit) && t - pressed_at_[static_cast<std::size_t>(c)] >= kMinHoldMs) {
            keyboard_.Release(CodeOf(c));
            pressed_ &= ~bit;
        }
    }
}

void GamepadInput::ReleaseAll() {
    for (auto& [id, pad] : pads_) {
        pad.buttons = 0;
        pad.stick = 0;
    }
    wanted_ = 0;
    for (int c = 0; c < kCount; ++c) {
        if (pressed_ & (1u << c)) {
            keyboard_.Release(CodeOf(c));
        }
    }
    pressed_ = 0;
}

}  // namespace protocoss::app

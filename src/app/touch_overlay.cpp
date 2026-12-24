#include "app/touch_overlay.h"

#include <algorithm>
#include <cmath>

#include "core/input/keyboard.h"
#include "core/input/sdl_keymap.h"

namespace protocoss::app {

namespace {

// 컨트롤마다 보내는 원본 스캔코드
std::uint8_t CodeOf(int control) {
    switch (control) {
        case 0: return input::ToDosScancode(SDL_SCANCODE_UP);
        case 1: return input::ToDosScancode(SDL_SCANCODE_DOWN);
        case 2: return input::ToDosScancode(SDL_SCANCODE_LEFT);
        case 3: return input::ToDosScancode(SDL_SCANCODE_RIGHT);
        case 4: return input::ToDosScancode(SDL_SCANCODE_RETURN);
        case 5: return input::ToDosScancode(SDL_SCANCODE_SPACE);
        case 6: return input::ToDosScancode(SDL_SCANCODE_ESCAPE);
        default: return 0;
    }
}

bool Inside(const SDL_FRect& r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

void FillCircle(SDL_Renderer* r, float cx, float cy, float radius) {
    for (float dy = -radius; dy <= radius; dy += 1.0f) {
        const float dx = std::sqrt(std::max(0.0f, radius * radius - dy * dy));
        SDL_RenderLine(r, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

}  // namespace

TouchOverlay::Layout TouchOverlay::Compute(SDL_Renderer* renderer) const {
    Layout l;
    int w = 0, h = 0;
    SDL_GetCurrentRenderOutputSize(renderer, &w, &h);
    l.w = static_cast<float>(w);
    l.h = static_cast<float>(h);
    const float unit = std::min(l.w, l.h);
    l.pad_r = unit * 0.20f;
    l.pad_cx = l.pad_r * 1.25f;
    l.pad_cy = l.h - l.pad_r * 1.25f;
    const float b = unit * 0.15f;  // 단추 크기
    const float right = l.w - b * 0.4f;
    const float bottom = l.h - b * 0.4f;
    l.buttons[0] = {right - b, bottom - b * 2.2f, b, b};          // 확인 (Enter)
    l.buttons[1] = {right - b * 2.3f, bottom - b * 1.1f, b, b};  // 스페이스
    l.buttons[2] = {right - b, bottom - b * 4.4f + b, b, b};     // 취소 (Esc)
    const float m = unit * 0.08f;
    l.mode = {l.w - m * 1.3f, m * 0.3f, m, m};
    return l;
}

std::uint32_t TouchOverlay::Hit(const Layout& l, float x, float y) const {
    if (Inside(l.mode, x, y)) {
        return 1u << kModeButton;
    }
    if (mode_ == TouchMode::kHidden) {
        return 0;
    }
    std::uint32_t bits = 0;
    const float dx = x - l.pad_cx;
    const float dy = y - l.pad_cy;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist <= l.pad_r * 1.4f && dist >= l.pad_r * 0.15f) {
        // 8방향: 45도 부채꼴마다. 대각선은 두 방향을 함께 누른다.
        const float angle = std::atan2(dy, dx) * 180.0f / 3.14159265f;  // 오른쪽 0, 아래 +90
        const int sector = static_cast<int>(std::floor((angle + 202.5f) / 45.0f)) % 8;
        static constexpr std::uint32_t kDir[8] = {
            1u << kLeft,                   // 왼쪽
            (1u << kLeft) | (1u << kUp),   // 왼쪽 위
            1u << kUp,                     // 위
            (1u << kUp) | (1u << kRight),  // 오른쪽 위
            1u << kRight,                  // 오른쪽
            (1u << kRight) | (1u << kDown),
            1u << kDown,
            (1u << kDown) | (1u << kLeft),
        };
        bits |= kDir[sector];
    }
    for (int k = 0; k < 3; ++k) {
        SDL_FRect r = l.buttons[static_cast<std::size_t>(k)];
        const float grow = r.w * 0.15f;  // 손가락이 조금 빗나가도 잡는다
        r = {r.x - grow, r.y - grow, r.w + grow * 2, r.h + grow * 2};
        if (Inside(r, x, y)) {
            bits |= 1u << (kEnter + k);
        }
    }
    return bits;
}

void TouchOverlay::Apply() {
    std::uint32_t now = 0;
    for (const auto& f : fingers_) {
        now |= f.second;
    }
    now &= ~(1u << kModeButton);
    const Uint64 t = SDL_GetTicks();
    for (int c = 0; c < kModeButton; ++c) {
        const std::uint32_t bit = 1u << c;
        if ((now & bit) && !(pressed_ & bit)) {
            keyboard_.Press(CodeOf(c));
            pressed_at_[static_cast<std::size_t>(c)] = t;
            pressed_ |= bit;
        } else if (!(now & bit) && (pressed_ & bit) && t - pressed_at_[static_cast<std::size_t>(c)] >= kMinHoldMs) {
            keyboard_.Release(CodeOf(c));
            pressed_ &= ~bit;
        }
    }
}

bool TouchOverlay::HandleEvent(SDL_Renderer* renderer, const SDL_Event& event) {
    if (event.type != SDL_EVENT_FINGER_DOWN && event.type != SDL_EVENT_FINGER_MOTION && event.type != SDL_EVENT_FINGER_UP &&
        event.type != SDL_EVENT_FINGER_CANCELED) {
        return false;
    }
    active_ = true;
    const Layout l = Compute(renderer);
    const float x = event.tfinger.x * l.w;
    const float y = event.tfinger.y * l.h;
    bool changed = false;
    if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
        fingers_.erase(event.tfinger.fingerID);
    } else {
        const std::uint32_t bits = Hit(l, x, y);
        if (event.type == SDL_EVENT_FINGER_DOWN && (bits & (1u << kModeButton))) {
            mode_ = static_cast<TouchMode>((static_cast<int>(mode_) + 1) % 3);
            changed = true;
        }
        fingers_[event.tfinger.fingerID] = bits;
    }
    Apply();
    return changed;
}

void TouchOverlay::ReleaseAll() {
    fingers_.clear();
    for (int c = 0; c < kModeButton; ++c) {
        if (pressed_ & (1u << c)) {
            keyboard_.Release(CodeOf(c));
        }
    }
    pressed_ = 0;
}

void TouchOverlay::Render(SDL_Renderer* renderer) {
    Apply();  // 최소 유지 시간이 지난 키를 뗀다
    if (!active_) {
        return;
    }
    const Layout l = Compute(renderer);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const Uint8 alpha = mode_ == TouchMode::kShown ? 110 : 45;
    // 표시 방식 단추 (언제나 보인다)
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 90);
    SDL_RenderRect(renderer, &l.mode);
    if (mode_ == TouchMode::kHidden) {
        return;
    }
    const auto on = [&](int c) { return (pressed_ & (1u << c)) != 0; };
    // 방향 패드: 바탕 원과 네 방향 표시
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, static_cast<Uint8>(alpha / 3));
    FillCircle(renderer, l.pad_cx, l.pad_cy, l.pad_r);
    const float arm = l.pad_r * 0.62f;
    const float knob = l.pad_r * 0.28f;
    const struct {
        int control;
        float dx, dy;
    } arrows[4] = {{kUp, 0, -arm}, {kDown, 0, arm}, {kLeft, -arm, 0}, {kRight, arm, 0}};
    for (const auto& a : arrows) {
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, on(a.control) ? 220 : alpha);
        FillCircle(renderer, l.pad_cx + a.dx, l.pad_cy + a.dy, knob);
    }
    // 단추: 확인, 스페이스, 취소
    static const char* kLabels[3] = {"OK", "SPC", "ESC"};
    for (int k = 0; k < 3; ++k) {
        const SDL_FRect& r = l.buttons[static_cast<std::size_t>(k)];
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, on(kEnter + k) ? 220 : alpha);
        FillCircle(renderer, r.x + r.w / 2, r.y + r.h / 2, r.w / 2);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 200);
        const float scale = std::max(1.0f, r.w / 48.0f);
        SDL_SetRenderScale(renderer, scale, scale);
        const float tw = static_cast<float>(SDL_strlen(kLabels[k])) * 8.0f;
        SDL_RenderDebugText(renderer, (r.x + r.w / 2) / scale - tw / 2, (r.y + r.h / 2) / scale - 4, kLabels[k]);
        SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    }
}

}  // namespace protocoss::app

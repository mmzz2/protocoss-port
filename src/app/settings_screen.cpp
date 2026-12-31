#include "app/settings_screen.h"

#include <algorithm>
#include <vector>

#include "game/cheats.h"

namespace protocoss::app {

namespace {

// 판의 자리 (논리 좌표 320x240)
constexpr float kPanelX = 40, kPanelW = 240;
constexpr float kRowH = 15;  // 14줄이 논리 화면(높이 240)에 들어가게
constexpr float kTitleY = 5;
constexpr float kFirstRowY = 24;
constexpr int kStickOn = 16000, kStickOff = 11000;

// 줄: 0 터치 조작, 1..N 치트, N+1 타나토스의 구슬 얻기, N+2 닫기
constexpr int kCheatRows = static_cast<int>(game::kCheatList.size());
constexpr int kTouchRow = 0;
constexpr int kGiftRow = kCheatRows + 1;
constexpr int kCloseRow = kCheatRows + 2;

const char* const kTouchModes[3] = {"보임", "흐림", "숨김"};

float RowY(int row) { return kFirstRowY + static_cast<float>(row) * kRowH; }

}  // namespace

SettingsScreen::~SettingsScreen() {
    for (auto& [text, texture] : cache_) {
        SDL_DestroyTexture(texture);
    }
}

void SettingsScreen::Open(const Settings& current, bool gift_pending) {
    values_ = current;
    gift_ = gift_pending;
    open_ = true;
    stick_y_ = 0;
}

int SettingsScreen::Rows() const { return kCloseRow + 1; }

void SettingsScreen::Move(int delta) { cursor_ = (cursor_ + delta + Rows()) % Rows(); }

std::string SettingsScreen::Label(int row) const {
    if (row == kTouchRow) {
        return "터치 조작";
    }
    if (row == kGiftRow) {
        return game::kOrbGiftLabel;
    }
    if (row == kCloseRow) {
        return "닫기";
    }
    return game::kCheatList[static_cast<std::size_t>(row - 1)].label;
}

std::string SettingsScreen::Value(int row) const {
    if (row == kTouchRow) {
        return kTouchModes[std::clamp(values_.touch_mode, 0, 2)];
    }
    if (row == kGiftRow) {
        return gift_ ? "예약됨" : "받기";
    }
    if (row == kCloseRow) {
        return "";
    }
    const auto& c = game::kCheatList[static_cast<std::size_t>(row - 1)];
    return game::CheatValueName(c, game::CheatValue(values_.cheats, c));
}

bool SettingsScreen::Toggle(int row, int dir) {
    if (row == kTouchRow) {
        values_.touch_mode = (values_.touch_mode + dir + 3) % 3;
        return true;
    }
    if (row == kGiftRow) {
        gift_ = true;
        return false;
    }
    if (row == kCloseRow) {
        open_ = false;
        return false;
    }
    const auto& c = game::kCheatList[static_cast<std::size_t>(row - 1)];
    values_.cheats = game::SetCheatValue(values_.cheats, c, (game::CheatValue(values_.cheats, c) + dir + c.choices) % c.choices);
    return true;
}

bool SettingsScreen::HandleEvent(SDL_Renderer* renderer, const SDL_Event& event) {
    if (!open_) {
        return false;
    }
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
            switch (event.key.scancode) {
                case SDL_SCANCODE_UP: Move(-1); break;
                case SDL_SCANCODE_DOWN: Move(1); break;
                case SDL_SCANCODE_LEFT: return !event.key.repeat && Toggle(cursor_, -1);
                case SDL_SCANCODE_RIGHT:
                case SDL_SCANCODE_RETURN:
                case SDL_SCANCODE_KP_ENTER:
                case SDL_SCANCODE_SPACE: return !event.key.repeat && Toggle(cursor_, 1);
                case SDL_SCANCODE_ESCAPE:
                case SDL_SCANCODE_F1:
                case SDL_SCANCODE_AC_BACK: open_ = false; break;
                default: break;
            }
            return false;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            const auto button = static_cast<SDL_GamepadButton>(event.gbutton.button);
            SDL_Gamepad* pad = SDL_GetGamepadFromID(event.gbutton.which);
            const SDL_GamepadButtonLabel label = pad ? SDL_GetGamepadButtonLabel(pad, button) : SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN;
            switch (button) {
                case SDL_GAMEPAD_BUTTON_DPAD_UP: Move(-1); return false;
                case SDL_GAMEPAD_BUTTON_DPAD_DOWN: Move(1); return false;
                case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return Toggle(cursor_, -1);
                case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return Toggle(cursor_, 1);
                case SDL_GAMEPAD_BUTTON_BACK:
                case SDL_GAMEPAD_BUTTON_START: open_ = false; return false;
                default: break;
            }
            // 게임 조작과 같이 A·X 는 확인, B 는 취소 (표시가 없으면 위치로)
            const bool cancel = label == SDL_GAMEPAD_BUTTON_LABEL_B ||
                                (label == SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN && button == SDL_GAMEPAD_BUTTON_EAST);
            const bool ok = label == SDL_GAMEPAD_BUTTON_LABEL_A || label == SDL_GAMEPAD_BUTTON_LABEL_X ||
                            (label == SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN &&
                             (button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_WEST));
            if (cancel) {
                open_ = false;
            } else if (ok) {
                return Toggle(cursor_, 1);
            }
            return false;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
                const int v = event.gaxis.value;
                if (stick_y_ == 0 && (v <= -kStickOn || v >= kStickOn)) {
                    stick_y_ = v < 0 ? -1 : 1;
                    Move(stick_y_);
                } else if (v > -kStickOff && v < kStickOff) {
                    stick_y_ = 0;
                }
            }
            return false;
        case SDL_EVENT_FINGER_DOWN: {
            SDL_Window* window = SDL_GetRenderWindow(renderer);
            int ww = 0, wh = 0;
            SDL_GetWindowSize(window, &ww, &wh);
            float x = 0, y = 0;
            SDL_RenderCoordinatesFromWindow(renderer, event.tfinger.x * static_cast<float>(ww),
                                            event.tfinger.y * static_cast<float>(wh), &x, &y);
            if (x < kPanelX || x >= kPanelX + kPanelW || y < kFirstRowY || y >= RowY(Rows())) {
                open_ = false;  // 판 밖을 누르면 닫는다
                return false;
            }
            cursor_ = std::clamp(static_cast<int>((y - kFirstRowY) / kRowH), 0, Rows() - 1);
            return Toggle(cursor_, 1);
        }
        default:
            return false;
    }
}

SDL_Texture* SettingsScreen::Text(SDL_Renderer* renderer, const std::string& utf8) {
    if (cache_owner_ != renderer) {
        for (auto& [text, texture] : cache_) {
            SDL_DestroyTexture(texture);
        }
        cache_.clear();
        cache_owner_ = renderer;
    }
    if (auto it = cache_.find(utf8); it != cache_.end()) {
        return it->second;
    }
    const std::string johab = formats::Utf8ToJohab(utf8);
    int width = 0;
    for (std::size_t i = 0; i < johab.size(); ++i) {
        if (static_cast<std::uint8_t>(johab[i]) >= 0x80) {
            ++i;
            width += 16;
        } else {
            width += 8;
        }
    }
    if (width == 0) {
        return nullptr;
    }
    // 흰 글자에 검은 그림자 (오른쪽 아래 1픽셀)
    const int w = width + 1, h = 17;
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w * h), 0);
    const auto plot = [&](const std::uint8_t* glyph, int gw, int x0, int dx, std::uint32_t color) {
        const int stride = gw / 8;
        for (int row = 0; row < 16; ++row) {
            for (int col = 0; col < gw; ++col) {
                if (glyph[row * stride + col / 8] & (0x80 >> (col % 8))) {
                    pixels[static_cast<std::size_t>((row + dx) * w + x0 + col + dx)] = color;
                }
            }
        }
    };
    for (int pass = 0; pass < 2; ++pass) {
        const std::uint32_t color = pass == 0 ? 0xFF000000u : 0xFFFFFFFFu;
        const int d = pass == 0 ? 1 : 0;
        int x = 0;
        for (std::size_t i = 0; i < johab.size(); ++i) {
            const auto c = static_cast<std::uint8_t>(johab[i]);
            if (c >= 0x80 && i + 1 < johab.size()) {
                const auto glyph = font_->Hangul(c, static_cast<std::uint8_t>(johab[++i]));
                plot(glyph.data(), 16, x, d, color);
                x += 16;
            } else {
                plot(font_->Ascii(c), 8, x, d, color);
                x += 8;
            }
        }
    }
    SDL_Surface* surface = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ARGB8888, pixels.data(), w * 4);
    SDL_Texture* texture = surface ? SDL_CreateTextureFromSurface(renderer, surface) : nullptr;
    SDL_DestroySurface(surface);
    if (texture) {
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    }
    cache_[utf8] = texture;
    return texture;
}

void SettingsScreen::Render(SDL_Renderer* renderer) {
    if (!open_ || !font_) {
        return;
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 140);
    const SDL_FRect shade{0, 0, 320, 240};
    SDL_RenderFillRect(renderer, &shade);
    const SDL_FRect panel{kPanelX, kTitleY - 4, kPanelW, RowY(Rows()) - kTitleY + 8};
    SDL_SetRenderDrawColor(renderer, 16, 24, 56, 235);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 150, 170, 230, 255);
    SDL_RenderRect(renderer, &panel);

    const auto draw = [&](const std::string& s, float x, float y, bool right, Uint8 r, Uint8 g, Uint8 b) {
        SDL_Texture* t = Text(renderer, s);
        if (!t) {
            return;
        }
        float tw = 0, th = 0;
        SDL_GetTextureSize(t, &tw, &th);
        SDL_SetTextureColorMod(t, r, g, b);
        const SDL_FRect dst{right ? x - tw : x, y, tw, th};
        SDL_RenderTexture(renderer, t, nullptr, &dst);
    };
    draw("포트 설정", kPanelX + 8, kTitleY, false, 255, 230, 140);

    for (int row = 0; row < Rows(); ++row) {
        const float y = RowY(row);
        if (row == cursor_) {
            const SDL_FRect bar{kPanelX + 2, y, kPanelW - 4, kRowH};
            SDL_SetRenderDrawColor(renderer, 70, 100, 180, 255);
            SDL_RenderFillRect(renderer, &bar);
        }
        draw(Label(row), kPanelX + 8, y, false, 255, 255, 255);
        const std::string v = Value(row);
        const bool off = v == "끔";
        draw(v, kPanelX + kPanelW - 8, y, true, off ? 150 : 140, off ? 150 : 255, off ? 150 : 140);
    }
}

}  // namespace protocoss::app

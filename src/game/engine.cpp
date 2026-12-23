#include "game/engine.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "core/formats/eff.h"

namespace protocoss::game {

Engine::Engine(const fs::GameData& data, video::Vga& vga, input::Keyboard& keyboard, audio::Mixer& mixer,
               system::RetraceClock& clock)
    : data_(data), vga_(vga), keyboard_(keyboard), mixer_(mixer), clock_(clock) {}

std::vector<std::uint8_t> Engine::ReadOrThrow(const std::string& dos_path) const {
    auto file = data_.Read(dos_path);
    if (!file) {
        // 원본도 파일이 없으면 "File open ERROR" 를 내고 끝난다.
        throw EngineError("File open ERROR: " + dos_path);
    }
    return std::move(*file);
}

void Engine::Init() {
    const auto pal = ReadOrThrow(".\\DATA\\PROTOCOS.PAL");
    if (pal.size() < palette_.size()) {
        throw EngineError("PROTOCOS.PAL is too short");
    }
    std::copy(pal.begin(), pal.begin() + palette_.size(), palette_.begin());
    SetDacScaled(0);
    faded_in = false;

    font_ = formats::Font::Load(ReadOrThrow("HANGUL.FNT"), ReadOrThrow("ENGLISH.FNT"));
    if (!font_) {
        throw EngineError("broken HANGUL.FNT / ENGLISH.FNT");
    }

    // 공용 효과음 16개 (0x0002B560: .\S&W\E%04d.EFF)
    for (int i = 0; i < static_cast<int>(sfx_.size()); ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), ".\\S&W\\E%04d.EFF", i);
        auto file = data_.Read(name);
        auto pcm = file ? formats::ParseEff(*file) : std::nullopt;
        if (pcm) {
            sfx_[i] = std::make_shared<const std::vector<std::uint8_t>>(std::move(*pcm));
        } else {
            SDL_Log("sfx: %s missing or broken", name);
        }
    }
}

void Engine::ResetPages() {
    shown = kPageA;
    draw = kPageB;
    clean = kPageC;
    scroll = 0;
}

void Engine::Flip() {
    std::swap(draw, shown);
    vga_.SetStartAddress(shown + scroll + video::kVisibleOrigin);
    clock_.WaitRetrace();
}

void Engine::SetDacScaled(int step) {
    for (int i = 0; i < 256; ++i) {
        vga_.SetDac(i, static_cast<std::uint8_t>((palette_[i * 3 + 0] * step) >> 5),
                    static_cast<std::uint8_t>((palette_[i * 3 + 1] * step) >> 5),
                    static_cast<std::uint8_t>((palette_[i * 3 + 2] * step) >> 5));
    }
}

void Engine::SetTargetPalette(const std::uint8_t* vga6) {
    std::copy(vga6, vga6 + palette_.size(), palette_.begin());
}

void Engine::SetDacFraction(int step, int total) {
    for (int i = 0; i < 256; ++i) {
        vga_.SetDac(i, static_cast<std::uint8_t>(palette_[i * 3 + 0] * step / total),
                    static_cast<std::uint8_t>(palette_[i * 3 + 1] * step / total),
                    static_cast<std::uint8_t>(palette_[i * 3 + 2] * step / total));
    }
}

// 원본은 귀선을 기다리지 않고 33단계를 연달아 쓴다. 실제 길이는 하드웨어 속도에 달려 있고(수십 ms),
// 포트는 귀선 때만 화면을 내보내므로 8단계마다 귀선을 한 번 기다려 페이드가 보이게 한다.
void Engine::FadeIn() {
    if (faded_in) {
        return;
    }
    for (int step = 0; step <= 32; ++step) {
        SetDacScaled(step);
        if (step % 8 == 7) {
            clock_.WaitRetrace();
        }
    }
    faded_in = true;
}

void Engine::FadeOut() {
    if (!faded_in) {
        return;
    }
    for (int step = 32; step >= 0; --step) {
        SetDacScaled(step);
        if (step % 8 == 0) {
            clock_.WaitRetrace();
        }
    }
    faded_in = false;
}

void Engine::LoadImageBank(const std::string& name) {
    auto bank = formats::ImageBank::FromCounted(ReadOrThrow(".\\GRP\\" + name));
    if (!bank) {
        throw EngineError("broken image bank: " + name);
    }
    image_bank_ = std::move(bank);
}

void Engine::DrawImage(int x, int y, std::size_t index, std::uint32_t page) {
    if (!image_bank_ || index >= image_bank_->Count()) {
        throw EngineError("image index out of range: " + std::to_string(index));
    }
    video::DrawPlanarSprite(vga_, x, y, image_bank_->Item(index), page);
}

void Engine::DrawText(int x, int y, const std::string& johab, std::uint8_t color, std::uint32_t page) {
    const int start_x = x;
    for (std::size_t i = 0; i < johab.size(); ++i) {
        const auto c = static_cast<std::uint8_t>(johab[i]);
        if (c < 0x80) {
            if (c == '/') {
                y += 16;
                x = start_x;
                continue;
            }
            if (x >= 0) {
                video::DrawGlyph(vga_, x, y, font_->Ascii(c), 8, color, page);
            }
            x += 8;
        } else {
            if (i + 1 >= johab.size()) {
                break;
            }
            const auto glyph = font_->Hangul(c, static_cast<std::uint8_t>(johab[++i]));
            if (x >= 0) {
                video::DrawGlyph(vga_, x, y, glyph.data(), 16, color, page);
            }
            x += 16;
        }
        if (x > 0x14F) {
            return;
        }
    }
}

int Engine::Rand() {
    rand_state_ = rand_state_ * 1103515245u + 12345u;
    return static_cast<int>((rand_state_ >> 16) & 0x7FFF);
}

void Engine::PlaySfx(int index) {
    if (index >= 0 && index < static_cast<int>(sfx_.size())) {
        mixer_.Play(sfx_[index]);
    }
}

}  // namespace protocoss::game

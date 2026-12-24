#include "game/engine.h"

#include <algorithm>

#include <SDL3/SDL.h>

#include <cstdio>

#include "core/formats/eff.h"
#include "core/formats/mfa.h"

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

    common_ = formats::ImageBank::FromCounted(ReadOrThrow(".\\GRP\\COMMON.IMG"));  // 0x000234F4
    if (!common_) {
        throw EngineError("broken COMMON.IMG");
    }

    items_ = ReadOrThrow(".\\DATA\\ITEM.LST");      // 0x00012DC4
    weapons_ = ReadOrThrow(".\\DATA\\WEAPON.LST");
    magic_ = ReadOrThrow(".\\DATA\\MAGIC.LST");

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

void Engine::DrawImageShaded(int x, int y, std::size_t index, std::uint32_t page) {
    if (!image_bank_ || index >= image_bank_->Count() || !shade) {
        throw EngineError("image index out of range: " + std::to_string(index));
    }
    video::DrawPlanarSpriteRemapped(vga_, x, y, image_bank_->Item(index), shade, page);
}

void Engine::ShadeImage(int x, int y, std::size_t index, std::uint32_t page) {
    if (!image_bank_ || index >= image_bank_->Count() || !shade) {
        throw EngineError("image index out of range: " + std::to_string(index));
    }
    video::ShadePlanarSprite(vga_, x, y, image_bank_->Item(index), shade, page);
}

void Engine::DrawDigits(int x, int y, const std::string& text, std::uint32_t page, bool shaded) {
    int glyph = -1;  // 원본은 초기화하지 않은 지역 변수
    for (const char ch : text) {
        const auto c = static_cast<std::uint8_t>(ch);
        const int at = x;
        if (c >= '0' && c <= '9') {
            glyph = c - 0x1F;
            x += 8;
        } else if (c >= 'A' && c <= 'Z') {
            glyph = c - 0x26;
            x += 9;
        } else if (c >= 'a' && c <= 'z') {
            glyph = static_cast<std::uint8_t>(c + 0xBA);
            x += 9;
        }
        if (glyph < 0) {
            continue;
        }
        if (shaded) {
            DrawImageShaded(at, y, static_cast<std::size_t>(glyph), page);
        } else {
            DrawImage(at, y, static_cast<std::size_t>(glyph), page);
        }
    }
}

void Engine::DrawDigitsRight(int x, int y, const std::string& text, std::uint32_t page, bool shaded) {
    DrawDigits(x - static_cast<int>(text.size()) * 8, y, text, page, shaded);
}

void Engine::FillPage(std::uint8_t color, std::uint32_t page) {
    for (std::uint32_t a = 0; a < static_cast<std::uint32_t>(kPageB); ++a) {
        for (int plane = 0; plane < 4; ++plane) {
            vga_.At(page + a, plane) = color;
        }
    }
}

void Engine::SelectShade(int n) {
    if (n < 0 || n > 7 || !shade_tables) {
        throw EngineError("bad shade table " + std::to_string(n));
    }
    shade = shade_tables + 256 * n;
}

void Engine::ApplyVolumeLevels() {
    static constexpr std::uint8_t kMusic[7] = {0, 21, 42, 63, 84, 105, 127};  // 0x00071524
    static constexpr std::uint8_t kSfx[7] = {0, 10, 20, 30, 40, 50, 64};      // 0x0007152B
    music_volume = kMusic[std::min<int>(volume_level[0], 6)];
    sfx_volume = kSfx[std::min<int>(volume_level[1], 6)];
}

void Engine::DrawText(int x, int y, const std::string& johab, std::uint8_t color, std::uint32_t page) {
    const int start_x = x;
    for (std::size_t i = 0; i < johab.size(); ++i) {
        const auto c = static_cast<std::uint8_t>(johab[i]);
        if (c < 0x80) {
            if (c == '/') {
                ++i;  // 원본은 다음 글자('N' 등)를 건너뛴다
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

void Engine::DrawTextShadow(int x, int y, const std::string& johab, std::uint8_t color, std::uint32_t page) {
    // 원본은 글자마다 그림자와 본 글자를 번갈아 그린다. 겹치는 부분이 없으므로 순서만 지키면 결과가 같다.
    const int start_x = x;
    for (std::size_t i = 0; i < johab.size(); ++i) {
        const auto c = static_cast<std::uint8_t>(johab[i]);
        if (c < 0x80) {
            if (c == '/') {
                ++i;  // 다음 글자('N' 등)를 건너뛴다
                y += 16;
                x = start_x;
                continue;
            }
            if (x >= 0) {
                video::DrawGlyph(vga_, x + 1, y + 1, font_->Ascii(c), 8, 0, page);
                video::DrawGlyph(vga_, x, y, font_->Ascii(c), 8, color, page);
            }
            x += 8;
        } else {
            if (i + 1 >= johab.size()) {
                break;
            }
            const auto glyph = font_->Hangul(c, static_cast<std::uint8_t>(johab[++i]));
            if (x >= 0) {
                video::DrawGlyph(vga_, x + 1, y + 1, glyph.data(), 16, 0, page);
                video::DrawGlyph(vga_, x, y, glyph.data(), 16, color, page);
            }
            x += 16;
        }
        if (x > 0x14F) {
            return;
        }
    }
}

void Engine::DrawTextWrapped(int x, int y, int limit, const std::string& johab, std::uint8_t color,
                             std::uint32_t page) {
    const int start_x = x;
    int bytes = 0;  // 이 줄에 쓴 바이트 수
    for (std::size_t i = 0; i < johab.size(); ++i) {
        const auto c = static_cast<std::uint8_t>(johab[i]);
        if (c < 0x80) {
            if (x >= 0) {
                video::DrawGlyph(vga_, x + 1, y + 1, font_->Ascii(c), 8, 0, page);
                video::DrawGlyph(vga_, x, y, font_->Ascii(c), 8, color, page);
            }
            x += 8;
            bytes += 1;
        } else {
            if (i + 1 >= johab.size()) {
                break;
            }
            const auto glyph = font_->Hangul(c, static_cast<std::uint8_t>(johab[++i]));
            if (x >= 0) {
                video::DrawGlyph(vga_, x + 1, y + 1, glyph.data(), 16, 0, page);
                video::DrawGlyph(vga_, x, y, glyph.data(), 16, color, page);
            }
            x += 16;
            bytes += 2;
        }
        if (x > 0x14F) {
            return;
        }
        if (bytes > limit) {
            bytes = 0;
            y += 16;
            x = start_x;
        }
    }
}

const std::uint8_t* Engine::Portrait(int index) const {
    if (!common_ || index < 0 || static_cast<std::size_t>(index) >= common_->Count()) {
        throw EngineError("portrait out of range: " + std::to_string(index));
    }
    return common_->Item(static_cast<std::size_t>(index));
}

void Engine::DrawPortrait(int x, int y, int index, std::uint32_t page) {
    if (common_ && index >= 0 && static_cast<std::size_t>(index) < common_->Count()) {
        video::DrawPlanarSprite(vga_, x, y, common_->Item(static_cast<std::size_t>(index)), page);
    }
}

void Engine::DrawPortraitShaded(int x, int y, int index, std::uint32_t page) {
    if (common_ && shade && index >= 0 && static_cast<std::size_t>(index) < common_->Count()) {
        video::DrawPlanarSpriteRemapped(vga_, x, y, common_->Item(static_cast<std::size_t>(index)), shade, page);
    }
}

std::string Engine::OriginalString(std::uint32_t addr) {
    if (!original_exe_) {
        auto exe = formats::ExtractArchiveEntry(ReadOrThrow("PROTOCOS.FNT"), "PROTOCOS.EXE");
        auto image = exe ? formats::LeImage::Parse(std::move(*exe)) : std::nullopt;
        if (!image) {
            throw EngineError("cannot read PROTOCOS.EXE from PROTOCOS.FNT");
        }
        original_exe_ = std::move(image);
    }
    return original_exe_->String(addr);
}

const std::uint8_t* Engine::ItemRecord(int index) const {
    const std::size_t o = static_cast<std::size_t>(index) * 58;
    return o + 58 <= items_.size() ? items_.data() + o : nullptr;
}

const std::uint8_t* Engine::MagicRecord(int index) const {
    const std::size_t o = static_cast<std::size_t>(index) * 89;
    return o + 89 <= magic_.size() ? magic_.data() + o : nullptr;
}

const std::uint8_t* Engine::WeaponRecord(int index) const {
    const std::size_t o = static_cast<std::size_t>(index) * 84;
    return o + 84 <= weapons_.size() ? weapons_.data() + o : nullptr;
}

void Engine::ClearKeys() {
    static constexpr std::uint8_t kCodes[] = {0x01, 0x4D, 0x4B, 0x48, 0x50, 0x1C, 0x39, 0x1D};
    for (std::uint8_t code : kCodes) {
        keyboard_.Take(code);
    }
}

void Engine::SetMusicVolume(int volume) {
    music_output_volume_ = volume;
    mixer_.Music().SetVolume(volume);
}

void Engine::PlayMusic(const std::string& name, bool loop) {
    auto file = data_.Read(".\\S&W\\" + name);
    auto song = file ? formats::Mfa::Parse(*file) : std::nullopt;
    if (!song) {
        SDL_Log("music: %s missing or broken", name.c_str());
        StopMusic();
        return;
    }
    mixer_.Music().Play(std::move(*song), loop);
    mixer_.Music().SetVolume(music_output_volume_);
}

void Engine::PlayMusic(int index) {
    char name[16];
    std::snprintf(name, sizeof(name), "S%04d.MFA", index);
    PlayMusic(name);
}

void Engine::StopMusic() { mixer_.Music().Stop(); }

void Engine::WaitAnyKey() {
    keyboard_.ClearLastPressed();
    while (keyboard_.LastPressed() == 0) {
        clock_.WaitRetrace();
    }
}

void Engine::PlaySfx(int index) {
    if (index >= 0 && index < static_cast<int>(sfx_.size())) {
        mixer_.Play(sfx_[index], sfx_volume * 4);  // 원본은 0~64 (0x00071648)
    }
}

}  // namespace protocoss::game

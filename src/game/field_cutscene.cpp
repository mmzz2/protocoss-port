// 스크립트 연출: VIS 재생 (0x1A, PROTOCOS.EXE 0x000134B8) 과 파노라마 (0x1B, 0x00013994). field.h 참고.
#include <SDL3/SDL.h>

#include <algorithm>
#include <optional>
#include <vector>

#include "core/formats/vis.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"

namespace protocoss::game {

namespace {

// 320x200 그림을 페이지의 보이는 영역 (가상 화면 (16, 16)) 에 깐다 (0x0002CDDD)
void BlitScreen(Engine& e, const std::uint8_t* pixels, std::uint32_t page) {
    auto& vga = e.Vga();
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            vga.At(page + static_cast<std::uint32_t>((16 + y) * video::kRowBytes + ((16 + x) >> 2)), (16 + x) & 3) =
                pixels[y * 320 + x];
        }
    }
}

}  // namespace

// 0x000134B8: 화면이 어두워지고 (곡이 다르면 음악도 줄며), VIS 를 frame_ticks BIOS 틱마다 한 장면씩 튼 뒤
// 다시 어두워진다. restore 면 원래 곡으로 돌아가고 필드를 다시 그려 밝힌다.
void Field::PlayVis(const std::string& name, int frame_ticks, int music, bool restore) {
    active_ = false;
    const bool change = music_ != music;
    for (int k = 0x40; k >= 0; --k) {
        if (change) {
            e_.SetMusicVolume(e_.music_volume * k >> 6);
        }
        if (e_.faded_in) {
            e_.SetDacFraction(k, 0x40);
        }
    }
    e_.faded_in = false;
    e_.FillPage(0, e_.DrawAt());
    e_.FillPage(0, e_.ShownAt());
    if (change) {
        e_.PlayMusic(music);
        e_.SetMusicVolume(e_.music_volume);
    }
    auto file = e_.Data().Read(".\\GRP\\" + name);
    auto vis = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
    if (vis) {
        const std::uint8_t* pal = vis->Palette();
        for (int c = 0; c < 256; ++c) {
            e_.Vga().SetDac(c, pal[c * 3], pal[c * 3 + 1], pal[c * 3 + 2]);
        }
        std::vector<std::uint8_t> screen(formats::Vis::kScreenBytes, 0);
        const std::uint32_t start = e_.Clock().BiosTicks();
        std::uint32_t due = static_cast<std::uint32_t>(frame_ticks);
        for (int k = 0; k < vis->FrameCount() - 1 && vis->NextFrame(screen.data()); ++k) {
            BlitScreen(e_, screen.data(), e_.DrawAt());
            e_.Flip();
            while (e_.Clock().BiosTicks() - start < due) {  // 원본은 타이머 카운터 0x0007FD48 를 기다린다
                e_.Clock().WaitRetrace();
            }
            due += static_cast<std::uint32_t>(frame_ticks);
        }
        for (int k = 0x40; k >= 0; --k) {
            for (int c = 0; c < 256; ++c) {
                e_.Vga().SetDac(c, static_cast<std::uint8_t>(pal[c * 3] * k >> 6), static_cast<std::uint8_t>(pal[c * 3 + 1] * k >> 6),
                                static_cast<std::uint8_t>(pal[c * 3 + 2] * k >> 6));
            }
            if (change) {
                e_.SetMusicVolume(e_.music_volume * k >> 6);
            }
            e_.Clock().WaitRetrace();
        }
    } else {
        SDL_Log("field: %s missing or broken", name.c_str());
    }
    e_.faded_in = false;
    if (!restore) {
        return;
    }
    if (change) {
        e_.PlayMusic(music_);
    }
    // 원본은 배경만 다시 그리고 페이지를 한 번 넘긴 뒤 ((*0x0007FD40)()) 밝힌다. 스프라이트는 그리지 않는다.
    // 자동 연출 도중(C 명령)에 불리면 주인공은 배우 0 으로 그려지므로, 여기서 주인공을 그리면 연출 전 자리에
    // 지워지지 않는 주인공이 하나 더 남는다.
    DrawScreen(scroll_x_, scroll_y_);
    e_.Flip();
    for (int k = 0; k <= 0x40; ++k) {
        e_.SetDacFraction(k, 0x40);
        if (change) {
            e_.SetMusicVolume(e_.music_volume * k >> 6);
        }
    }
    e_.faded_in = true;
    active_ = true;
}

// 0x00013994: #4.VIS 파노라마가 한 장면에 4픽셀씩 262 장면 흐른다. 처음 33 장면 동안 밝아지고, 끝나면 어두워진다.
void Field::Panorama() {
    active_ = false;
    e_.FadeOut();
    auto file = e_.Data().Read(".\\GRP\\#4.VIS");
    auto pano = file ? formats::DecodePanorama(*file) : std::nullopt;
    if (!pano || pano->width < 320) {
        SDL_Log("field: #4.VIS missing or broken");
        active_ = true;
        return;
    }
    e_.SetTargetPalette(pano->palette.data());
    std::vector<std::uint8_t> screen(formats::Vis::kScreenBytes, 0);
    e_.faded_in = true;
    for (int i = 0; i < 0x106; ++i) {
        const int offset = std::min((i + 1) * 4, pano->width - 320);
        for (int y = 0; y < 200; ++y) {
            std::copy_n(pano->pixels.begin() + y * pano->width + offset, 320, screen.begin() + y * 320);
        }
        BlitScreen(e_, screen.data(), e_.DrawAt());
        e_.Flip();
        if (i < 0x21) {
            e_.SetDacFraction(i, 0x20);
        }
    }
    e_.FadeOut();
    active_ = true;
}

}  // namespace protocoss::game

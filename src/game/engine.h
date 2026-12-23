// 게임 스레드가 쓰는 원본 엔진 상태와 공용 루틴.
//
// 원본의 전역 변수(화면 페이지, 현재 이미지 묶음, 팔레트, 효과음 표 등)를 한곳에 모은다.
// 함수마다 대응하는 원본 주소를 적는다 (PROTOCOS.EXE, 기준 주소 0x10000 평면 이미지).
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/audio/mixer.h"
#include "core/formats/font.h"
#include "core/formats/image_bank.h"
#include "core/fs/game_data.h"
#include "core/input/keyboard.h"
#include "core/system/retrace_clock.h"
#include "core/video/vga.h"

namespace protocoss::game {

// 원본의 화면 페이지 VRAM 위치 (0x000715B8)
inline constexpr std::int32_t kPageA = 0;
inline constexpr std::int32_t kPageB = 20416;
inline constexpr std::int32_t kPageC = 40832;

struct EngineError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Engine {
public:
    Engine(const fs::GameData& data, video::Vga& vga, input::Keyboard& keyboard, audio::Mixer& mixer,
           system::RetraceClock& clock);

    // 원본 초기화 중 지금 필요한 부분: 팔레트, 효과음 (0x0001019C 일부)
    void Init();

    // ---- 화면 페이지 (0x0007E51C, 0x0007E528, 0x0007E540, 스크롤 0x0007E534) ----
    // 원본처럼 부호 있는 값이다. 세로 스크롤이 페이지를 0xFFC0 원형 버퍼 안에서 돌린다.
    std::int32_t shown = kPageA;   // 0x0007E51C: 보이는 페이지
    std::int32_t draw = kPageB;    // 0x0007E528: 그리는 페이지
    std::int32_t clean = kPageC;   // 0x0007E540: 깨끗한 배경을 보관하는 페이지
    std::int32_t scroll = 0;       // 0x0007E534: 가로 스크롤 (VRAM 바이트)

    void ResetPages();                   // 0x000263A0
    void Flip();                         // 0x0002C2FC: 그리는 페이지와 보이는 페이지를 바꾸고 귀선을 기다린다
    void Delay(int ticks) { clock_.DelayTicks(ticks); }  // 0x00010660

    // ---- 팔레트 ----
    void FadeIn();    // 0x0002B730
    void FadeOut();   // 0x0002B900
    bool faded_in = false;  // 0x00071660
    // 페이드의 목표 팔레트를 바꾼다 (6비트 768바이트). 맵 타일셋을 불러올 때 쓴다.
    void SetTargetPalette(const std::uint8_t* vga6);
    // DAC = 목표 팔레트 x step / total (0x0002B838)
    void SetDacFraction(int step, int total);

    // ---- 현재 이미지 묶음 (0x00071630, 0x00071634) ----
    void LoadImageBank(const std::string& name);  // 0x00028508: .\GRP\<name>
    void DrawImage(int x, int y, std::size_t index, std::uint32_t page);  // 0x0002D11A 로 그린다

    // Watcom C 런타임의 rand() 와 같은 난수 (0x00067F1F)
    int Rand();

    // ---- 글자 (0x00014274) ----
    // 조합형 문자열을 한 색으로 그린다. '/' 는 줄바꿈(16픽셀). x 가 0x14F 를 넘으면 멈춘다.
    void DrawText(int x, int y, const std::string& johab, std::uint8_t color, std::uint32_t page);

    // ---- 효과음 (0x0007F1B0, 재생 0x0002B6F0) ----
    void PlaySfx(int index);

    video::Vga& Vga() { return vga_; }
    input::Keyboard& Keyboard() { return keyboard_; }
    system::RetraceClock& Clock() { return clock_; }
    const fs::GameData& Data() const { return data_; }

    std::vector<std::uint8_t> ReadOrThrow(const std::string& dos_path) const;

private:
    void SetDacScaled(int step);  // 목표 팔레트 x step / 32

    const fs::GameData& data_;
    video::Vga& vga_;
    input::Keyboard& keyboard_;
    audio::Mixer& mixer_;
    system::RetraceClock& clock_;

    std::array<std::uint8_t, 768> palette_{};  // 0x0007FA40: 페이드의 목표 팔레트
    std::optional<formats::ImageBank> image_bank_;
    std::optional<formats::Font> font_;
    std::array<audio::Pcm, 16> sfx_{};
    std::uint32_t rand_state_ = 1;
};

}  // namespace protocoss::game

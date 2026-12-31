// 게임 스레드가 쓰는 원본 엔진 상태와 공용 루틴.
//
// 원본의 전역 변수(화면 페이지, 현재 이미지 묶음, 팔레트, 효과음 표 등)를 한곳에 모은다.
// 함수마다 대응하는 원본 주소를 적는다 (PROTOCOS.EXE, 기준 주소 0x10000 평면 이미지).
#pragma once

#include <array>
#include <map>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/audio/mixer.h"
#include "core/formats/font.h"
#include "core/formats/image_bank.h"
#include "core/formats/original_exe.h"
#include "core/fs/game_data.h"
#include "core/input/keyboard.h"
#include "core/system/retrace_clock.h"
#include "core/video/vga.h"
#include "game/cheats.h"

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

    // 원본은 페이지 값에 스크롤을 더한 주소로 그린다
    std::uint32_t DrawAt() const { return static_cast<std::uint32_t>(draw + scroll); }
    std::uint32_t CleanAt() const { return static_cast<std::uint32_t>(clean + scroll); }
    std::uint32_t ShownAt() const { return static_cast<std::uint32_t>(shown + scroll); }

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
    void DrawImageShaded(int x, int y, std::size_t index, std::uint32_t page);  // 0x0002CF03 (색을 shade 로 바꿔)
    void ShadeImage(int x, int y, std::size_t index, std::uint32_t page);       // 0x0002D040 (그림 모양 그늘)
    // 현재 묶음의 숫자·영문 그림으로 쓴다 (0x0002887C). '0'~'9' 는 그림 0x11~ (폭 8), 영문은 0x1B~ (폭 9).
    // shaded 면 shade 표로 바꿔 그린다 (흐린 숫자). 그 밖의 글자는 앞 글자 그림을 제자리에 다시 그린다.
    void DrawDigits(int x, int y, const std::string& text, std::uint32_t page, bool shaded = false);
    // 오른쪽 끝을 x 에 맞춘다: x - 글자 수 x 8 에서 시작 (0x00028834)
    void DrawDigitsRight(int x, int y, const std::string& text, std::uint32_t page, bool shaded = false);
    // 페이지 하나(0x4FC0바이트 x 4플레인)를 한 색으로 채운다 (0x0002CD51)
    void FillPage(std::uint8_t color, std::uint32_t page);

    // ---- 색 변환표 (타일셋 끝의 0x800바이트 = 8개, 0x0007F240) ----
    const std::uint8_t* shade_tables = nullptr;  // 지역을 불러올 때 필드가 넣는다
    const std::uint8_t* shade = nullptr;         // 0x00071658: 지금 쓰는 표
    void SelectShade(int n);                     // 0x0002C184

    // Watcom C 런타임의 rand() 와 같은 난수 (0x00067F1F)
    int Rand();
    void Srand(std::uint32_t seed) { rand_state_ = seed; }  // 0x00067F43

    // ---- 글자 (0x00014274) ----
    // 조합형 문자열을 한 색으로 그린다. '/' 와 다음 한 글자는 줄바꿈(16픽셀). x 가 0x14F 를 넘으면 멈춘다.
    void DrawText(int x, int y, const std::string& johab, std::uint8_t color, std::uint32_t page);
    const formats::Font& GameFont() const { return *font_; }
    // 지금 불러 둔 그림 묶음 (없으면 nullptr)
    const formats::ImageBank* Images() const { return image_bank_ ? &*image_bank_ : nullptr; }
    // 검은 그림자(+1, +1)를 깔고 그린다 (0x00014398, 대화창 이름)
    void DrawTextShadow(int x, int y, const std::string& johab, std::uint8_t color, std::uint32_t page);
    // 그림자 글자를 limit 바이트를 넘을 때마다 다음 줄(16픽셀)로 넘기며 쓴다. '/' 는 글자로 쓴다 (0x000144F0)
    void DrawTextWrapped(int x, int y, int limit, const std::string& johab, std::uint8_t color, std::uint32_t page);

    // 원본 실행 파일(PROTOCOS.FNT 안)의 주소 addr 에 있는 문자열. 처음 부를 때 푼다.
    std::string OriginalString(std::uint32_t addr);
    // 알려진 문구마다 실제로 찾은 주소를 적는다 (판본 확인용). 모두 찾았으면 true.
    bool CheckOriginalStrings(std::string& report);

    // ITEM.LST / WEAPON.LST 레코드 (0x00071504, 0x00071508). 레코드 크기 58 / 84
    const std::uint8_t* ItemRecord(int index) const;
    const std::uint8_t* WeaponRecord(int index) const;

    // ---- 초상화 COMMON.IMG (0x00071598, 0x0007159C) ----
    void DrawPortrait(int x, int y, int index, std::uint32_t page);
    void DrawPortraitShaded(int x, int y, int index, std::uint32_t page);  // 0x0002CF03

    // MAGIC.LST 레코드 (0x0007150C, 89바이트)
    const std::uint8_t* MagicRecord(int index) const;

    // 키 상태표의 몇 칸을 지운다 (0x000284B8): Esc, Ctrl, 엔터, 스페이스, 숫자패드 방향(0x48/0x4B/0x4D/0x50)
    void ClearKeys();

    // ---- 효과음 (0x0007F1B0, 재생 0x0002B6F0) ----
    void PlaySfx(int index);
    // 효과음 하나를 지금 음량으로 (전투 효과음 BATEFF.DAT, 0x00065760)
    void PlaySample(const audio::Pcm& pcm) { mixer_.Play(pcm, sfx_volume * 4); }
    // COMMON.IMG 그림 (머리 없음)
    const std::uint8_t* Portrait(int index) const;
    // 페이드의 목표 팔레트 (6비트 768바이트, 0x0007FA40)
    const std::uint8_t* TargetPalette() const { return palette_.data(); }
    std::uint8_t* MutableTargetPalette() { return palette_.data(); }

    // ---- 음량 ----
    // 메뉴의 음량 단계 (0x0007B868: [0] 음악, [1] 효과음, 0~6). 세이브의 변수 298, 299 로 오간다.
    std::array<std::uint16_t, 2> volume_level{6, 6};

    // ---- 치트 (cheats.h). 앱(메인 스레드)이 바꾸고 게임 스레드가 읽는다. ----
    bool CheatOn(Cheat c) const { return (cheats_.load(std::memory_order_relaxed) & static_cast<std::uint32_t>(c)) != 0; }
    std::uint32_t Cheats() const { return cheats_.load(std::memory_order_relaxed); }
    void SetCheats(std::uint32_t bits) { cheats_.store(bits & kAllCheats, std::memory_order_relaxed); }
    // 치트의 "타나토스의 구슬 얻기" (cheats.h). 어느 스레드에서나 걸고, 필드가 받아 간다.
    void RequestOrbGift() { orb_gift_.store(true, std::memory_order_relaxed); }
    bool OrbGiftPending() const { return orb_gift_.load(std::memory_order_relaxed); }
    bool TakeOrbGift() { return orb_gift_.exchange(false, std::memory_order_relaxed); }
    int music_volume = 127;  // 0x00071644 (0~127)
    int sfx_volume = 64;     // 0x00071648 (0~64)
    void ApplyVolumeLevels();  // 단계 -> 음량 (표 0x00071524 / 0x0007152B)
    // 음악 음량 (0x00066368)
    void SetMusicVolume(int volume);

    // ---- 음악 (S&W/*.MFA, 0x0002B650 로 읽어 0x00066025 로 연주) ----
    // name 은 S&W 안의 파일 이름. 곡이 바뀌면 처음부터, 끝나면 되풀이한다.
    void PlayMusic(const std::string& name, bool loop = true);
    void PlayMusic(int index);  // S%04d.MFA
    void StopMusic();           // 0x00066067
    // 키보드 인터럽트가 마지막으로 누른 키 (0x00071520) 를 지우고, 아무 키나 눌릴 때까지 기다린다
    void WaitAnyKey();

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
    std::atomic<std::uint32_t> cheats_{0};
    std::atomic<bool> orb_gift_{false};
    std::optional<formats::ImageBank> common_;
    std::optional<formats::LeImage> original_exe_;
    std::map<std::uint32_t, std::uint32_t> original_at_;  // 문구 주소 -> 이 판에서 찾은 주소
    const formats::LeImage& OriginalExe();
    std::uint32_t LocateOriginalString(std::uint32_t addr);
    std::vector<std::uint8_t> items_, weapons_, magic_;
    int music_output_volume_ = 127;
    std::array<audio::Pcm, 16> sfx_{};
    std::uint32_t rand_state_ = 1;
};

}  // namespace protocoss::game

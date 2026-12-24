// FM 음악 (MFA) 재생기. 원본 사운드 드라이버 (PROTOCOS.EXE 0x00065F94 ~ 0x00066AB6) 를 옮겼다.
//
// 원본은 AdLib 카드 (OPL2, 포트 0x388) 에 직접 레지스터를 쓰고, 타이머 인터럽트 (PIT) 를 음악 속도로 바꿔
// 인터럽트마다 이벤트를 진행한다. 여기서는 OPL2 를 ymfm 으로 흉내 내고, 오디오 스레드가 샘플을 만들 때
// PIT 의 시간 흐름을 샘플 단위로 따라가 같은 순간에 이벤트를 처리한다.
//
// 스레드: 게임 스레드가 Play/Stop/SetVolume 을 부르고, 오디오 스레드가 Render 를 부른다. 둘은 내부 잠금으로 나뉜다.
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>

#include "core/formats/mfa.h"

namespace protocoss::audio {

class OplMusic {
public:
    OplMusic();
    ~OplMusic();
    OplMusic(const OplMusic&) = delete;
    OplMusic& operator=(const OplMusic&) = delete;

    // OPL2 의 출력 샘플률 (3579545 Hz / 72)
    static int SampleRate();

    // 0x000612CA: 지금 곡을 멈추고 새 곡을 처음부터. loop 면 끝나서 처음으로 돌아가고 (본 게임은 언제나),
    // 아니면 끝에서 멈춘다 (엔딩의 END.MFA).
    void Play(formats::Mfa song, bool loop = true);
    // 0x00066067: 모든 음을 끈다
    void Stop();
    // 0x00066368: 전체 음량 0~127
    void SetVolume(int volume);
    bool Playing() const;

    // 오디오 스레드: 모노 16비트 샘플 n 개를 더한다 (out 에 이미 있는 값에 섞는다)
    void Render(std::int32_t* out, int n);

private:
    struct Chip;

    // 드라이버 (원본 이름은 AdLib SDK 의 것과 비슷하다)
    void Write(int reg, int value);
    void Reset();                       // 0x00066484
    void SetMode(int percussive);       // 0x00066530
    void LoadDefaultTimbres();          // 0x0006684F
    void SetTimbre(int voice, const std::uint8_t* timbre);  // 0x00066600
    void SetOperator(int slot, const std::uint8_t* op);     // 0x000668C0
    void ApplyVolume(int voice);        // 0x00066914
    void ScaleLevel(int slot, int volume);  // 0x00066976
    void SetFrequency(int voice);       // 0x000669B0
    void NoteOn(int voice, int note);   // 0x00066665
    void NoteOff(int voice);            // 0x00066726
    void SetPitch(int voice, int bend); // 0x000667A7
    void SetVoiceVolume(int voice, int volume);  // 0x000667CA
    void SetMaster(int volume);         // 0x000665D5
    void AllNotesOff();                 // 0x000665ED
    void WriteRhythm();                 // 0x00066A84

    // 시퀀서
    int ReadVlq();                      // 0x0006633D
    int Step();                         // 0x00066194
    void OnTimer();                     // 0x0006509F (타이머 인터럽트)

    std::unique_ptr<Chip> chip_;
    mutable std::mutex mutex_;

    // 드라이버 상태
    int mode_ = 0;            // 0x00077180: 1 이면 타악기 모드 (6음 + 타악기 5)
    int voices_ = 9;          // 0x00077188
    int pitch_voices_ = 9;    // 0x0007718C
    int note_[9]{};           // 0x0007701C
    int keyon_[9]{};          // 0x00077048
    int b0_[9]{};             // 0x00077074
    int bend_[9]{};           // 0x00076FF0
    int connection_[11]{};    // 0x00077130
    int ksl_[0x16]{};         // 0x000770A0 (연산자 칸마다)
    int level_[0x16]{};       // 0x000770E8
    int volume_[11]{};        // 0x00077194
    int master_ = 0x7F;       // 0x00077190
    int rhythm_bits_ = 0;     // 0x00077184

    // 시퀀서 상태
    std::optional<formats::Mfa> song_;
    std::size_t pos_ = 0;     // 0x00076E94
    std::uint32_t delay_ = 1; // 0x00072248
    bool enabled_ = false;    // 0x00072238
    bool loop_ = true;        // 0x00076EA4
    std::uint16_t divisor_ = 0;  // 0x00072246 (0 이면 65536)
    std::uint64_t pit_phase_ = 0;

    // 원본은 레지스터 하나를 쓸 때마다 상태 포트를 41번 읽어 기다린다 (약 42us). 그동안 칩이 돌아가므로
    // 음을 끄고 바로 켜도 칩이 끔을 알아챈다. 쓰기마다 칩 시간을 흘려 그 사이의 샘플을 모아 둔다.
    std::uint64_t write_phase_ = 0;
    std::deque<std::int32_t> pending_;
};

}  // namespace protocoss::audio

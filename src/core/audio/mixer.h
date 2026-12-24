// 효과음 (8비트 PCM, 11000Hz) 과 FM 음악을 섞어 내는 믹서. 출력은 OPL2 의 샘플률 (약 49716Hz) 이고,
// 효과음은 그 속도에 맞춰 늘려 섞는다. 게임 스레드가 Play 하고, SDL 오디오 스레드가 섞는다.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include <SDL3/SDL_audio.h>

#include "core/audio/opl_music.h"

namespace protocoss::audio {

using Pcm = std::shared_ptr<const std::vector<std::uint8_t>>;

class Mixer {
public:
    static constexpr int kChannels = 8;

    ~Mixer();

    // 오디오 장치를 연다. 실패해도 게임은 소리 없이 진행한다.
    bool Open();
    void Close();
    void SetPaused(bool paused);

    // 비어 있는 채널(없으면 가장 오래된 채널)에서 재생한다. volume: 0..256
    void Play(Pcm pcm, int volume = 256);

    // FM 음악 재생기 (장치를 열지 않아도 쓸 수 있다)
    OplMusic& Music() { return music_; }
    static int SampleRate() { return OplMusic::SampleRate(); }

    // 테스트용: 섞인 결과를 직접 뽑는다 (출력 샘플률).
    void Mix(std::int16_t* out, int samples);

private:
    struct Channel {
        Pcm pcm;
        std::uint64_t position = 0;  // 16.16 고정소수점 (원본 샘플 단위)
        int volume = 0;
        std::uint64_t started = 0;
    };

    static void SDLCALL Callback(void* userdata, SDL_AudioStream* stream, int additional, int total);

    std::mutex mutex_;
    std::array<Channel, kChannels> channels_{};
    std::uint64_t counter_ = 0;
    SDL_AudioStream* stream_ = nullptr;
    std::vector<std::int16_t> scratch_;
    std::vector<std::int32_t> sum_;
    OplMusic music_;
};

}  // namespace protocoss::audio

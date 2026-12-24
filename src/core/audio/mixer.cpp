#include "core/audio/mixer.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include "core/formats/eff.h"

namespace protocoss::audio {

Mixer::~Mixer() { Close(); }

bool Mixer::Open() {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("audio: init failed: %s", SDL_GetError());
        return false;
    }
    SDL_AudioSpec spec{SDL_AUDIO_S16, 1, SampleRate()};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Callback, this);
    if (!stream_) {
        SDL_Log("audio: open failed: %s", SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(stream_);
    return true;
}

void Mixer::Close() {
    if (stream_) {
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
}

void Mixer::SetPaused(bool paused) {
    if (!stream_) {
        return;
    }
    if (paused) {
        SDL_PauseAudioStreamDevice(stream_);
    } else {
        SDL_ResumeAudioStreamDevice(stream_);
    }
}

void Mixer::Play(Pcm pcm, int volume) {
    if (!pcm || pcm->empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    Channel* target = &channels_[0];
    for (Channel& c : channels_) {
        if (!c.pcm) {
            target = &c;
            break;
        }
        if (c.started < target->started) {
            target = &c;
        }
    }
    *target = Channel{std::move(pcm), 0, std::clamp(volume, 0, 256), ++counter_};
}

void Mixer::Mix(std::int16_t* out, int samples) {
    sum_.assign(static_cast<std::size_t>(samples), 0);
    music_.Render(sum_.data(), samples);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // 효과음 한 샘플이 출력 몇 샘플인지 (16.16)
        const std::uint64_t step = (static_cast<std::uint64_t>(formats::kEffSampleRate) << 16) / static_cast<std::uint64_t>(SampleRate());
        for (Channel& c : channels_) {
            for (int i = 0; i < samples && c.pcm; ++i) {
                const std::size_t at = static_cast<std::size_t>(c.position >> 16);
                const int s = static_cast<int>((*c.pcm)[at]) - 128;
                sum_[static_cast<std::size_t>(i)] += s * c.volume;  // 8비트 x 256 = 16비트 범위
                c.position += step;
                if ((c.position >> 16) >= c.pcm->size()) {
                    c.pcm.reset();
                }
            }
        }
    }
    for (int i = 0; i < samples; ++i) {
        out[i] = static_cast<std::int16_t>(std::clamp(sum_[static_cast<std::size_t>(i)], -32768, 32767));
    }
}

void SDLCALL Mixer::Callback(void* userdata, SDL_AudioStream* stream, int additional, int /*total*/) {
    auto* self = static_cast<Mixer*>(userdata);
    const int samples = additional / static_cast<int>(sizeof(std::int16_t));
    if (samples <= 0) {
        return;
    }
    self->scratch_.resize(static_cast<std::size_t>(samples));
    self->Mix(self->scratch_.data(), samples);
    SDL_PutAudioStreamData(stream, self->scratch_.data(), samples * static_cast<int>(sizeof(std::int16_t)));
}

}  // namespace protocoss::audio

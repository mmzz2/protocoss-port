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
    SDL_AudioSpec spec{SDL_AUDIO_S16, 1, formats::kEffSampleRate};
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
    std::lock_guard<std::mutex> lock(mutex_);
    for (int i = 0; i < samples; ++i) {
        int sum = 0;
        for (Channel& c : channels_) {
            if (!c.pcm) {
                continue;
            }
            const int s = static_cast<int>((*c.pcm)[c.position]) - 128;
            sum += s * c.volume;  // 8비트 x 256 = 16비트 범위
            if (++c.position >= c.pcm->size()) {
                c.pcm.reset();
            }
        }
        out[i] = static_cast<std::int16_t>(std::clamp(sum, -32768, 32767));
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

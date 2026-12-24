#include "core/audio/opl_music.h"

#include <algorithm>

#include "ymfm_opl.h"

namespace protocoss::audio {

namespace {

constexpr std::uint32_t kOplClock = 3579545;  // AdLib 카드의 수정 발진기
constexpr std::uint32_t kPitClock = 1193182;  // PC 타이머 (PIT) 입력
constexpr std::uint32_t kWriteMicros = 42;    // 레지스터 하나 쓰는 데 걸리는 시간 (0x00066AB6 의 포트 읽기 41번)

// 음성마다 모듈레이터·캐리어 연산자 칸 (레지스터 오프셋). [0] 멜로디 모드, [1] 타악기 모드. 0xFF 는 연산자 하나.
constexpr std::uint8_t kModSlot[2][11] = {
    {0x00, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x10, 0x11, 0x12, 0x03, 0x04},
    {0x00, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x10, 0x14, 0x12, 0x15, 0x11},
};
constexpr std::uint8_t kCarSlot[2][11] = {
    {0x03, 0x04, 0x05, 0x0B, 0x0C, 0x0D, 0x13, 0x14, 0x15, 0x00, 0x01},
    {0x03, 0x04, 0x05, 0x0B, 0x0C, 0x0D, 0x13, 0xFF, 0xFF, 0xFF, 0xFF},
};
// 반음마다 F-Number (옥타브 안)
constexpr int kFnum[12] = {0x157, 0x16B, 0x181, 0x198, 0x1B0, 0x1CA, 0x1E5, 0x202, 0x220, 0x241, 0x263, 0x287};
// 타악기 음성 6~10 의 0xBD 비트 (베이스 드럼, 스네어, 톰, 심벌, 하이햇)
constexpr int kRhythmBit[5] = {0x10, 0x08, 0x04, 0x02, 0x01};

// 드라이버의 기본 음색 (곡이 악기를 고르기 전). 순서는 AdLib 음색과 같다:
// KSL, MULTI, FB, AR, SL, EG, DR, RR, TL, AM, VIB, KSR, CON, 파형 (모듈레이터), 이어서 캐리어.
constexpr std::uint8_t kMelodic[28] = {0x01, 0x01, 0x03, 0x0F, 0x05, 0x00, 0x01, 0x03, 0x0F, 0x00, 0x00, 0x00, 0x01, 0x00,
                                       0x00, 0x01, 0x01, 0x0F, 0x07, 0x00, 0x02, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00};
constexpr std::uint8_t kBassDrum[28] = {0x00, 0x00, 0x00, 0x0A, 0x04, 0x00, 0x08, 0x0C, 0x0B, 0x00, 0x00, 0x00, 0x01, 0x00,
                                        0x00, 0x00, 0x0D, 0x04, 0x00, 0x06, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00};
constexpr std::uint8_t kSnare[14] = {0x00, 0x0C, 0x00, 0x0F, 0x0B, 0x00, 0x08, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr std::uint8_t kTom[14] = {0x00, 0x04, 0x00, 0x0F, 0x0B, 0x00, 0x07, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr std::uint8_t kCymbal[14] = {0x00, 0x01, 0x00, 0x0F, 0x0B, 0x00, 0x05, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr std::uint8_t kHiHat[14] = {0x00, 0x01, 0x00, 0x0F, 0x0B, 0x00, 0x07, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// 이벤트 명령 (위 4비트) 마다 따라오는 바이트 수 (0x00076E60)
constexpr int kArgBytes[5] = {0, 1, 1, 1, 2};

class Interface : public ymfm::ymfm_interface {};

}  // namespace

struct OplMusic::Chip {
    Interface intf;
    ymfm::ym3812 opl{intf};
};

OplMusic::OplMusic() : chip_(std::make_unique<Chip>()) {
    chip_->opl.reset();
    // 0x00065F94: 드라이버를 켜면 칩을 초기화하고 타악기 모드로 둔다
    Reset();
    SetMode(1);
}

OplMusic::~OplMusic() = default;

int OplMusic::SampleRate() { return static_cast<int>(kOplClock / 72); }

void OplMusic::Write(int reg, int value) {
    chip_->opl.write_address(static_cast<std::uint8_t>(reg));
    chip_->opl.write_data(static_cast<std::uint8_t>(value));
    write_phase_ += static_cast<std::uint64_t>(kWriteMicros) * static_cast<std::uint64_t>(SampleRate());
    ymfm::ym3812::output_data data;
    while (write_phase_ >= 1000000) {
        write_phase_ -= 1000000;
        chip_->opl.generate(&data, 1);
        if (pending_.size() < 0x10000) {
            pending_.push_back(data.data[0]);
        }
    }
}

void OplMusic::Reset() {
    for (int r = 0xF5; r != 1; --r) {
        Write(r, 0);
    }
    Write(4, 6);
    Write(1, 0x20);  // 파형 고르기 허용
    Write(8, 0);
    for (int v = 0; v < 9; ++v) {
        note_[v] = 0;
        bend_[v] = 0x2000;
        keyon_[v] = 0;
        b0_[v] = 0;
    }
    std::fill(std::begin(volume_), std::end(volume_), 0x7F);
    SetMode(0);
    SetMaster(0x7F);
}

void OplMusic::SetMode(int percussive) {
    rhythm_bits_ = 0;
    mode_ = percussive;
    if (percussive == 1) {
        voices_ = 11;
        pitch_voices_ = 7;
        note_[8] = 0x18;
        bend_[8] = 0x2000;
        note_[7] = 0x1F;
        bend_[7] = 0x2000;
        SetFrequency(7);
        SetFrequency(8);
    } else {
        voices_ = 9;
        pitch_voices_ = 9;
    }
    WriteRhythm();
    LoadDefaultTimbres();
}

void OplMusic::LoadDefaultTimbres() {
    int melodic = 9;
    if (mode_ == 1) {
        SetTimbre(6, kBassDrum);
        SetTimbre(7, kSnare);
        SetTimbre(8, kTom);
        SetTimbre(9, kCymbal);
        SetTimbre(10, kHiHat);
        melodic = 6;
    }
    for (int v = melodic - 1; v >= 0; --v) {
        SetTimbre(v, kMelodic);
    }
}

void OplMusic::WriteRhythm() { Write(0xBD, mode_ << 5 | rhythm_bits_); }  // 진폭·비브라토 깊이는 0

void OplMusic::SetOperator(int slot, const std::uint8_t* op) {
    Write(0x60 + slot, op[3] << 4 | op[6]);
    Write(0x80 + slot, op[4] << 4 | op[7]);
    Write(0x20 + slot, op[9] << 7 | op[10] << 6 | op[5] << 5 | op[11] << 4 | op[1]);
    Write(0xE0 + slot, op[13]);
    ksl_[slot] = op[0];
    level_[slot] = op[8];
}

void OplMusic::SetTimbre(int voice, const std::uint8_t* timbre) {
    if (voice >= voices_) {
        return;
    }
    const int car = kCarSlot[mode_][voice];
    SetOperator(kModSlot[mode_][voice], timbre);
    if (car != 0xFF) {
        connection_[voice] = timbre[12];
        Write(0xC0 + voice, timbre[2] << 1 | (timbre[12] ^ 1));
        SetOperator(car, timbre + 14);
    }
    ApplyVolume(voice);
}

void OplMusic::ScaleLevel(int slot, int volume) {
    const int scale = static_cast<int>(static_cast<unsigned>(master_ * volume) >> 7);
    const int level = 0x3F - (((0x3F - level_[slot]) * scale + 0x40) >> 7);
    Write(0x40 + slot, ksl_[slot] << 6 | level);
}

// FM 연결 (CON 1) 은 캐리어만, 더하기 연결은 두 연산자 모두 음량을 줄인다
void OplMusic::ApplyVolume(int voice) {
    const int mod = kModSlot[mode_][voice];
    const int car = kCarSlot[mode_][voice];
    if (car == 0xFF) {
        ScaleLevel(mod, volume_[voice]);
        return;
    }
    ScaleLevel(car, volume_[voice]);
    if (connection_[voice] != 1) {
        ScaleLevel(mod, volume_[voice]);
    } else {
        Write(0x40 + mod, ksl_[mod] << 6 | level_[mod]);
    }
}

// 원본은 음 높이 굽힘 값을 읽기만 하고 주파수에 넣지 않는다. 옥타브가 7 을 넘으면 키 비트까지 넘친다 (그대로 둔다).
void OplMusic::SetFrequency(int voice) {
    const int n = note_[voice];
    const int f = kFnum[n % 12];
    const int b0 = (f >> 8 | (n / 12) << 2 | keyon_[voice]) & 0xFF;
    b0_[voice] = b0;
    Write(0xA0 + voice, f & 0xFF);
    Write(0xB0 + voice, b0);
}

void OplMusic::NoteOn(int voice, int note) {
    if (voice >= voices_) {
        return;
    }
    const int n = note < 12 ? 0 : note - 12;
    if (mode_ == 1 && voice > 5) {
        if (voice == 6) {
            note_[6] = n;
            SetFrequency(6);
        } else if (voice == 8 && note_[8] != n) {
            note_[7] = n + 7;  // 스네어는 톰보다 5도 위
            note_[8] = n;
            SetFrequency(8);
            SetFrequency(7);
        }
        rhythm_bits_ |= kRhythmBit[voice - 6];
        WriteRhythm();
        return;
    }
    note_[voice] = n;
    keyon_[voice] = 0x20;
    SetFrequency(voice);
}

void OplMusic::NoteOff(int voice) {
    if (voice >= voices_) {
        return;
    }
    if (mode_ == 1 && voice > 5) {
        rhythm_bits_ &= ~kRhythmBit[voice - 6];
        WriteRhythm();
        return;
    }
    note_[voice] = 0;
    keyon_[voice] = 0;
    b0_[voice] &= ~0x20;
    Write(0xB0 + voice, b0_[voice]);
}

void OplMusic::SetPitch(int voice, int bend) {
    if (voice >= pitch_voices_) {
        return;
    }
    bend_[voice] = std::min(bend, 0x3FFF);
    SetFrequency(voice);
}

void OplMusic::SetVoiceVolume(int voice, int volume) {
    if (voice < voices_) {
        volume_[voice] = volume;
        ApplyVolume(voice);
    }
}

void OplMusic::SetMaster(int volume) {
    master_ = volume;
    for (int v = voices_ - 1; v >= 0; --v) {
        ApplyVolume(v);
    }
}

void OplMusic::AllNotesOff() {
    for (int v = voices_ - 1; v >= 0; --v) {
        NoteOff(v);
    }
}

// ---------------------------------------------------------------------------
// 시퀀서

int OplMusic::ReadVlq() {
    const auto& ev = song_->events;
    unsigned value = 0;
    while (pos_ < ev.size()) {
        const std::uint8_t b = ev[pos_++];
        value = value << 7 | (b & 0x7F);
        if ((b & 0x80) == 0) {
            return static_cast<int>(value);
        }
    }
    return static_cast<int>(value);
}

// 0x00066194: 시간값이 0 인 동안 이벤트를 처리하고 다음 시간값을 돌려준다
int OplMusic::Step() {
    const auto& ev = song_->events;
    for (int guard = 0; guard < 0x10000; ++guard) {
        if (pos_ >= ev.size()) {
            pos_ = 0;  // 끝 표시 없이 끝나면 처음으로 (원본은 끝 밖을 읽는다)
        } else {
            const int b = ev[pos_++];
            if ((b & 0x80) == 0) {
                const int cmd = b >> 4;
                const int voice = b & 0x0F;
                const std::size_t args = pos_;
                if (cmd < 5) {
                    pos_ += static_cast<std::size_t>(kArgBytes[cmd]);
                }
                const auto arg = [&](std::size_t k) { return args + k < ev.size() ? ev[args + k] : 0; };
                switch (cmd) {
                    case 0:
                        NoteOff(voice);
                        break;
                    case 1:
                        NoteOff(voice);
                        NoteOn(voice, arg(0));
                        break;
                    case 2:
                        SetVoiceVolume(voice, arg(0));
                        break;
                    case 3:
                        if (static_cast<std::size_t>(arg(0)) < song_->instruments.size()) {  // 원본은 표 밖도 읽는다
                            SetTimbre(voice, song_->instruments[arg(0)].data());
                        }
                        break;
                    case 4:
                        SetPitch(voice, arg(0) | arg(1) << 8);
                        break;
                    default:
                        break;  // 원본 표에 없는 명령 (나오지 않는다)
                }
            } else if (b == 0x80) {
                // 템포: 4분음표당 마이크로초. 타이머 나눗수 = (ms x 1194) / 4분음표당 틱 수
                std::uint32_t usec = 0;
                for (int k = 3; k >= 0; --k) {
                    usec = usec << 8 | (pos_ + static_cast<std::size_t>(k) < ev.size() ? ev[pos_ + static_cast<std::size_t>(k)] : 0);
                }
                pos_ += 4;
                divisor_ = static_cast<std::uint16_t>(usec / 1000 * 0x4AA / song_->ticks_per_beat);
            } else {
                // 끝 (0x0006627E): 되풀이하면 처음으로, 아니면 모든 음을 끄고 멈춘다
                if (!loop_) {
                    enabled_ = false;
                    AllNotesOff();
                    return 0x7FFFFFFF;
                }
                pos_ = 0;
            }
        }
        const int d = ReadVlq();
        if (d != 0) {
            return d;
        }
    }
    return 1;
}

void OplMusic::OnTimer() {
    if (!enabled_ || !song_) {
        return;
    }
    if (--delay_ != 0) {
        return;
    }
    delay_ = static_cast<std::uint32_t>(Step());
}

// ---------------------------------------------------------------------------

void OplMusic::Play(formats::Mfa song, bool loop) {
    std::lock_guard<std::mutex> lock(mutex_);
    loop_ = loop;
    if (song_) {
        enabled_ = false;
        AllNotesOff();
    }
    song_ = std::move(song);
    pos_ = 0;
    delay_ = static_cast<std::uint32_t>(ReadVlq() + 1);
    enabled_ = true;
}

void OplMusic::Stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    enabled_ = false;
    AllNotesOff();
}

void OplMusic::SetVolume(int volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    SetMaster(std::clamp(volume, 0, 0x7F));
}

bool OplMusic::Playing() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return enabled_;
}

void OplMusic::Render(std::int32_t* out, int n) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint64_t rate = static_cast<std::uint64_t>(SampleRate());
    ymfm::ym3812::output_data data;
    for (int i = 0; i < n; ++i) {
        // PIT 이 이 샘플 동안 몇 번 인터럽트를 내는지 따라간다
        pit_phase_ += kPitClock;
        const std::uint64_t period = (divisor_ == 0 ? 0x10000ULL : divisor_) * rate;
        while (pit_phase_ >= period) {
            pit_phase_ -= period;
            OnTimer();
        }
        if (!pending_.empty()) {  // 쓰는 동안 흘러간 샘플을 먼저 낸다
            out[i] += pending_.front();
            pending_.pop_front();
            continue;
        }
        chip_->opl.generate(&data, 1);
        out[i] += data.data[0];
    }
}

}  // namespace protocoss::audio

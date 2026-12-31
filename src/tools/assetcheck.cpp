// 엔진 검증 도구 (데스크톱 전용). tools/verify_engine.py 가 부른다.
//
//   protocoss-assetcheck crc <원본 폴더>
//       그림, VIS 프레임, 한글 글리프를 디코딩해 CRC32 를 한 줄씩 낸다. Python 디코더와 대조한다.
//   protocoss-assetcheck selftest
//       데이터 없이 도는 검사 (메뉴 키 반복, 지연 시간)
//   protocoss-assetcheck sweep <원본 폴더> <목록 파일> [출력 폴더]
//       목록의 줄마다 "지역 사건 인자 맵" 을 새 게임 상태(START.DAT)에서 하나씩 실행한다. 스페이스를
//       주기적으로 누르고, 귀선 수 상한을 넘으면 멈춘다(출력 폴더가 있으면 그때 화면을 남긴다).
//       엔진 오류(멈춤·잘못된 데이터)를 찾는 용도다.
//   protocoss-assetcheck sweep-battle <원본 폴더> <첫 무리> <끝 무리> [출력 폴더]
//       SAVE0 의 동료(체력을 크게 올린다)로 몬스터 무리마다 한 번씩 싸운다. 위 키(공격)와 엔터를 번갈아
//       누른다. 몬스터 행동·마법·연출에서 엔진 오류가 나는지 본다.
//   protocoss-assetcheck sweep-spell <원본 폴더> <무리> [출력 폴더]
//       마법 87개를 하나씩 첫 동료가 한 번, 몬스터가 한 번 쓰게 하고 그 무리와 싸운다.
//   protocoss-assetcheck cheat-battle <원본 폴더> start|save0 <무리> [마법] [출력 폴더]
//       치트 확인용: 새 게임(START.DAT) 또는 SAVE0 의 동료로, 체력을 올리지 않고 한 번 싸운다. 앞뒤의
//       돈·경험치·체력·마력을 적는다.
//   protocoss-assetcheck exe-strings <원본 폴더>
//       엔진이 실행 파일에서 읽는 문구를 이 판에서 모두 찾는지 (판본마다 주소가 조금 다르다)
//   protocoss-assetcheck summon-test <원본 폴더> <무리> <소환수 0~6> <레벨 1~5> [횟수] [출력 폴더] [keys]
//       SAVE0 에 소환수를 넣고 명령 차례마다 부른다 (출력 폴더에 6귀선마다 화면). keys 면 명령 메뉴를
//       실제 키로 지나 부른다 (마법 -> 소환 -> 고르기 -> 대상).
//   protocoss-assetcheck settings-screen <원본 폴더> <출력.ppm> [아래로 옮길 줄 수]
//       포트 설정 화면을 소프트웨어 렌더러로 그린다 (글자와 배치 확인)
//   protocoss-assetcheck gamepad
//       SDL 가상 게임패드로 앱의 게임패드 키 배치를 확인한다 (데이터 필요 없음)
//   protocoss-assetcheck title-input <원본 폴더>
//       타이틀에 키 입력을 넣어 메뉴 선택이 되는지 확인한다.
//   protocoss-assetcheck title <원본 폴더> <출력.ppm> [귀선 수]
//       타이틀 장면을 창 없이 돌려, 지정한 귀선 수가 지난 뒤의 화면을 PPM 으로 쓴다.
//   protocoss-assetcheck saves <원본 폴더>
//       START.DAT 와 SAVEn.DAT 를 읽어 다시 쓴 바이트가 원본과 같은지 본다.
//   protocoss-assetcheck menu <원본 폴더> <세이브 칸> <출력 폴더> <쓰기 폴더> <키 목록>
//       세이브를 불러와 필드에 들어간 뒤 키 목록대로 누른다. 's' 마다 화면을 PPM 으로 쓴다.
//       세이브 칸이 -1 이면 타이틀부터 게임 흐름 전체를 돈다.
//
// 환경 변수 PROTOCOSS_CHEATS=<비트 묶음> 을 주면 치트(game/cheats.h)를 켠 채로 돈다.
//
// 출력은 원본에서 나온 것이므로 work/ 아래에 둔다.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <atomic>
#include <thread>

#include "app/gamepad_input.h"
#include "app/settings_screen.h"
#include "core/audio/mixer.h"
#include "core/formats/font.h"
#include "core/formats/image_bank.h"
#include "core/formats/vis.h"
#include "core/fs/game_data.h"
#include "core/input/keyboard.h"
#include "core/system/retrace_clock.h"
#include "core/video/vga.h"
#include "core/formats/map.h"
#include "core/formats/mfa.h"
#include "core/formats/original_exe.h"
#include "game/battle.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_main.h"
#include "game/game_state.h"
#include "game/menu.h"
#include "game/menu_key.h"
#include "game/save_store.h"
#include "game/script_vm.h"
#include "game/scenes/ending.h"
#include "game/scenes/title.h"

namespace {

using namespace protocoss;

std::uint32_t Crc32(const std::uint8_t* data, std::size_t n, std::uint32_t crc = 0) {
    crc = ~crc;
    for (std::size_t i = 0; i < n; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

// 그림 CRC: u16 폭, u16 높이, 픽셀(투명은 0), 칠함 표시(0/1)
std::uint32_t BitmapCrc(const formats::Bitmap& b) {
    std::vector<std::uint8_t> buf = {static_cast<std::uint8_t>(b.width & 0xFF), static_cast<std::uint8_t>(b.width >> 8),
                                     static_cast<std::uint8_t>(b.height & 0xFF), static_cast<std::uint8_t>(b.height >> 8)};
    buf.insert(buf.end(), b.pixels.begin(), b.pixels.end());
    buf.insert(buf.end(), b.opaque.begin(), b.opaque.end());
    return Crc32(buf.data(), buf.size());
}

void CheckBank(const fs::GameData& data, const char* path, const char* kind, bool headered) {
    auto file = data.Read(path);
    if (!file) {
        std::printf("MISSING %s\n", path);
        return;
    }
    std::optional<formats::ImageBank> bank;
    const std::string k = kind;
    if (k == "counted") {
        bank = formats::ImageBank::FromCounted(std::move(*file));
    } else if (k == "set") {
        bank = formats::ImageBank::FromSet(std::move(*file));
    } else {
        bank = formats::ImageBank::FromSingle(std::move(*file));
    }
    if (!bank) {
        std::printf("BROKEN %s\n", path);
        return;
    }
    for (std::size_t i = 0; i < bank->Count(); ++i) {
        if (bank->ItemSize(i) == 0) {
            continue;
        }
        auto bmp = formats::DecodePlanar(bank->Item(i), bank->ItemSize(i), headered);
        if (bmp) {
            std::printf("IMG %s %zu %08x\n", path, i, BitmapCrc(*bmp));
        } else {
            std::printf("IMG %s %zu FAIL\n", path, i);
        }
    }
}

// MFA 를 OPL2 로 seconds 초 동안 연주해 16비트 모노 WAV 로 쓴다 (귀로 원본 녹음과 비교한다)
// 치트 비트 묶음 (game/cheats.h). 환경 변수 PROTOCOSS_CHEATS 로 준다: 치트를 켠 채로 같은 검사를 돌린다.
std::uint32_t CheatsFromEnv() {
    const char* v = SDL_getenv("PROTOCOSS_CHEATS");
    return v ? static_cast<std::uint32_t>(std::strtoul(v, nullptr, 0)) : 0;
}

int CommandMusic(const fs::GameData& data, const std::string& name, const std::string& out_path, int seconds) {
    auto file = data.Read("S&W/" + name);
    auto song = file ? formats::Mfa::Parse(*file) : std::nullopt;
    if (!song) {
        std::printf("MUSIC FAIL %s\n", name.c_str());
        return 1;
    }
    std::printf("MUSIC %s: %zu instruments, %zu event bytes, %u ticks per beat\n", name.c_str(), song->instruments.size(),
                song->events.size(), song->ticks_per_beat);
    audio::Mixer mixer;  // 장치는 열지 않는다
    mixer.Music().SetVolume(0x7F);
    mixer.Music().Play(std::move(*song));
    const int rate = audio::Mixer::SampleRate();
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(rate) * static_cast<std::size_t>(seconds));
    mixer.Mix(pcm.data(), static_cast<int>(pcm.size()));
    int peak = 0;
    for (const std::int16_t s : pcm) {
        peak = std::max(peak, std::abs(static_cast<int>(s)));
    }
    std::vector<std::uint8_t> wav(44 + pcm.size() * 2);
    const auto put32 = [&](std::size_t at, std::uint32_t v) {
        for (int k = 0; k < 4; ++k) wav[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v >> (8 * k));
    };
    const auto put16 = [&](std::size_t at, std::uint16_t v) {
        wav[at] = static_cast<std::uint8_t>(v);
        wav[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    std::memcpy(wav.data(), "RIFF", 4);
    put32(4, static_cast<std::uint32_t>(wav.size() - 8));
    std::memcpy(wav.data() + 8, "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, static_cast<std::uint32_t>(rate));
    put32(28, static_cast<std::uint32_t>(rate * 2));
    put16(32, 2);
    put16(34, 16);
    std::memcpy(wav.data() + 36, "data", 4);
    put32(40, static_cast<std::uint32_t>(pcm.size() * 2));
    std::memcpy(wav.data() + 44, pcm.data(), pcm.size() * 2);
    if (!SDL_SaveFile(out_path.c_str(), wav.data(), wav.size())) {
        std::printf("MUSIC FAIL write\n");
        return 1;
    }
    std::printf("MUSIC wrote %d s, peak %d\n", seconds, peak);
    return 0;
}

int CommandCrc(const fs::GameData& data) {
    struct Bank { const char* path; const char* kind; bool headered; };
    static constexpr Bank kBanks[] = {
        {"GRP/COMMON.IMG", "counted", false}, {"GRP/IMENU.IMG", "counted", false},
        {"GRP/STATMENU.IMG", "counted", false}, {"GRP/SLEEP.IMG", "counted", false},
        {"GRP/PRESS.IMG", "set", false}, {"GRP/TIMETL.IMG", "single", true},
        {"GRP/MONSTER.SPR", "counted", true}, {"GRP/EFFECT.SPR", "counted", true},
        {"GRP/BAT-MENU.SPR", "counted", true}, {"GRP/SMALL.SPR", "counted", true},
        {"GRP/EXTRA.SPR", "set", false},
    };
    for (const Bank& b : kBanks) {
        CheckBank(data, b.path, b.kind, b.headered);
    }

    static const char* kVis[] = {"GRP/OPEN.VIS", "GRP/PRO2.VIS", "GRP/PRO6.VIS", "GRP/38.VIS",
                                 "GRP/64A.VIS", "GRP/MEDIL05.VIS", "GRP/SSTAR5.VIS", "GRP/#2.VIS"};
    for (const char* path : kVis) {
        auto file = data.Read(path);
        auto vis = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
        if (!vis) {
            std::printf("VIS %s FAIL\n", path);
            continue;
        }
        std::vector<std::uint8_t> screen(formats::Vis::kScreenBytes, 0);
        std::uint32_t crc = 0;
        int frames = 0;
        while (vis->NextFrame(screen.data())) {
            crc = Crc32(screen.data(), screen.size(), crc);
            ++frames;
        }
        std::printf("VIS %s %d %08x%s\n", path, frames, crc, vis->Truncated() ? " truncated" : "");
    }

    auto hangul = data.Read("HANGUL.FNT");
    auto english = data.Read("ENGLISH.FNT");
    auto font = (hangul && english) ? formats::Font::Load(std::move(*hangul), std::move(*english)) : std::nullopt;
    if (font) {
        std::uint32_t crc = 0;
        for (int hi = 0x88; hi <= 0xD3; ++hi) {
            for (int lo = 0x41; lo <= 0xFE; ++lo) {
                if (lo > 0x7E && lo < 0x81) {
                    continue;
                }
                const auto g = font->Hangul(static_cast<std::uint8_t>(hi), static_cast<std::uint8_t>(lo));
                crc = Crc32(g.data(), g.size(), crc);
            }
        }
        std::printf("FONT hangul %08x\n", crc);
    } else {
        std::printf("FONT hangul FAIL\n");
    }
    return 0;
}

struct StopCapture {};

int CommandTitle(const fs::GameData& data, const char* out_path, int retraces) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;  // 열지 않는다 (소리 없음)
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    std::vector<std::uint8_t> screen(video::kVisibleWidth * video::kVisibleHeight);
    std::array<std::uint8_t, 768> dac{};
    clock.SetPresenter([&] {
        vga.CaptureVisible(screen.data());
        dac = vga.Dac();
        if (clock.Retraces() >= static_cast<std::uint64_t>(retraces)) {
            throw StopCapture{};
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    try {
        engine.Init();
        game::RunTitle(engine);
    } catch (const StopCapture&) {
    }
    std::string ppm = "P6\n" + std::to_string(video::kVisibleWidth) + " " + std::to_string(video::kVisibleHeight) + "\n255\n";
    for (std::uint8_t c : screen) {
        for (int k = 0; k < 3; ++k) {
            const std::uint8_t v = dac[c * 3 + k];
            ppm += static_cast<char>((v << 2) | (v >> 4));
        }
    }
    if (!SDL_SaveFile(out_path, ppm.data(), ppm.size())) {
        std::fprintf(stderr, "cannot write %s: %s\n", out_path, SDL_GetError());
        return 1;
    }
    std::printf("TITLE %s after %d retraces\n", out_path, retraces);
    return 0;
}

// 데이터 없이 도는 검사: 메뉴 키 반복 규칙 (0x000148B4)
int CommandSelfTest() {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        if (!ok) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    input::Keyboard kb;
    game::MenuKey keys;
    kb.Press(input::scan::kUp);
    std::vector<int> hits;
    for (int poll = 1; poll <= 40; ++poll) {
        if (keys.Poll(kb) == 0x48) {
            hits.push_back(poll);
        }
    }
    // 처음 한 번, 14번 더 기다린 뒤, 그다음은 9번마다
    expect(hits == std::vector<int>({1, 15, 24, 33}), "held key repeat timing");
    kb.Release(input::scan::kUp);
    expect(keys.Poll(kb) == 0, "release stops repeat");
    kb.Press(input::scan::kSpace);
    kb.Release(input::scan::kSpace);  // 떼어도 남는다 (게임이 읽고 지운다)
    expect(keys.Poll(kb) == 0x39, "space latch survives release");
    expect(keys.Poll(kb) == 0, "space latch cleared after read");
    kb.Press(input::scan::kEnter);
    kb.Press(input::scan::kEsc);
    expect(keys.Poll(kb) == 1, "cancel overrides enter");

    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    clock.DelayTicks(2);
    const auto r = clock.Retraces();
    expect(r >= 4 && r <= 8, "two BIOS ticks take 4..8 retraces");

    // UTF-8 -> 조합형: 한글 음절 11172자가 글꼴의 자모 번호로 돌아오는가
    bool johab_ok = true;
    for (std::uint32_t s = 0; s < 11172 && johab_ok; ++s) {
        const std::uint32_t cp = 0xAC00 + s;
        const char utf8[4] = {static_cast<char>(0xE0 | (cp >> 12)), static_cast<char>(0x80 | ((cp >> 6) & 0x3F)),
                              static_cast<char>(0x80 | (cp & 0x3F)), 0};
        const std::string j = formats::Utf8ToJohab(utf8);
        if (j.size() != 2) {
            johab_ok = false;
            break;
        }
        const auto hi = static_cast<std::uint8_t>(j[0]);
        const auto lo = static_cast<std::uint8_t>(j[1]);
        johab_ok = formats::JohabChoIndex((hi >> 2) & 0x1F) == static_cast<int>(s / 588) + 1 &&
                   formats::JohabJungIndex(((hi & 3) << 3) | (lo >> 5)) == static_cast<int>(s / 28 % 21) + 1 &&
                   formats::JohabJongIndex(lo & 0x1F) == static_cast<int>(s % 28);
    }
    expect(johab_ok, "utf-8 to johab round trip");
    expect(formats::Utf8ToJohab("A1") == "A1", "utf-8 to johab keeps ascii");

    // 치트 무작위 전투 빈도: 1.0.2 까지의 "절반"(비트 3 하나)이 그대로 절반이고, 네 단계를 돈다
    const game::CheatInfo* encounter = nullptr;
    for (const auto& c : game::kCheatList) {
        if (c.bit == game::Cheat::kFewerBattles) encounter = &c;
    }
    expect(encounter && encounter->choices == 4, "encounter cheat has four levels");
    if (encounter) {
        expect(game::CheatValue(static_cast<std::uint32_t>(game::Cheat::kFewerBattles), *encounter) == 1, "old half setting reads as half");
        std::uint32_t bits = static_cast<std::uint32_t>(game::Cheat::kExpMoney);
        bool cycle_ok = true;
        for (int v = 0; v < 4; ++v) {
            bits = game::SetCheatValue(bits, *encounter, v);
            cycle_ok = cycle_ok && game::CheatValue(bits, *encounter) == v && game::EncounterLevel(bits) == v &&
                       (bits & static_cast<std::uint32_t>(game::Cheat::kExpMoney)) != 0 && (bits & ~game::kAllCheats) == 0;
        }
        expect(cycle_ok, "encounter levels set and read back");
    }

    std::printf(failures ? "SELFTEST FAILED (%d)\n" : "SELFTEST OK\n", failures);
    return failures ? 1 : 0;
}

// 타이틀에서 아래 키를 누른 뒤 스페이스를 누르면 CONTINUE 가 골라지는가
int CommandTitleInput(const fs::GameData& data) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    clock.SetPresenter([&] {
        const auto r = clock.Retraces();
        if (r == 200) {
            keyboard.Press(input::scan::kDown);
        } else if (r == 230) {
            keyboard.Release(input::scan::kDown);
        } else if (r == 400) {
            keyboard.Press(input::scan::kSpace);
        } else if (r > 5000) {
            throw StopCapture{};
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    try {
        engine.Init();
        const auto choice = game::RunTitle(engine);
        const bool ok = choice == game::TitleChoice::kContinue;
        std::printf("TITLE-INPUT %s (after %llu retraces)\n", ok ? "OK" : "FAIL wrong choice",
                    static_cast<unsigned long long>(clock.Retraces()));
        return ok ? 0 : 1;
    } catch (const StopCapture&) {
        std::printf("TITLE-INPUT FAIL no choice made\n");
        return 1;
    }
}

// 모든 지역의 모든 맵을 통째로 그려 CRC 를 낸다 (타일 그림을 플레인 순서에서 행 우선으로 풀어서).
int CommandMaps(const fs::GameData& data) {
    for (int area = 0; area < 6; ++area) {
        char name[64];
        auto read = [&](const char* fmt) {
            std::snprintf(name, sizeof(name), fmt, area);
            return data.Read(name);
        };
        auto mda = read("MAP/AREA%02d.MDA");
        auto sda = read("MAP/AREA%02d.SDA");
        auto map_file = read("MAP/AREA%02d.MAP");
        auto soc = read("MAP/AREA%02d.SOC");
        if (!mda || !sda || !map_file || !soc) {
            std::printf("AREA %d MISSING\n", area);
            continue;
        }
        auto maps = formats::ParseOffsetTable(*mda);
        auto sets = formats::ParseOffsetTable(*sda);
        for (std::size_t i = 0; maps && sets && i < maps->size(); ++i) {
            auto m = formats::MapRecord::Parse(*map_file, (*maps)[i]);
            auto ts = m ? formats::Tileset::Parse(*soc, (*sets)[static_cast<std::size_t>(m->Tileset())]) : std::nullopt;
            if (!ts) {
                std::printf("MAP %d %zu FAIL\n", area, i);
                continue;
            }
            const int w = m->width * 8;
            std::vector<std::uint8_t> img(static_cast<std::size_t>(w) * m->height * 8);
            for (int ty = 0; ty < m->height; ++ty) {
                for (int tx = 0; tx < m->width; ++tx) {
                    const std::uint8_t* t = ts->Tile(static_cast<int>(m->cells[static_cast<std::size_t>(ty) * m->width + tx] & 0xFFF));
                    for (int b = 0; b < 64; ++b) {
                        const int plane = b / 16, rest = b % 16, y = rest / 2, k = rest % 2;
                        img[static_cast<std::size_t>(ty * 8 + y) * w + tx * 8 + plane + 4 * k] = t[b];
                    }
                }
            }
            std::printf("MAP %d %zu %08x\n", area, i, Crc32(img.data(), img.size()));
        }
    }
    return 0;
}

int WritePpm(const char* path, const std::vector<std::uint8_t>& screen, const std::array<std::uint8_t, 768>& dac,
             int width = 320, int height = 200) {
    std::string ppm = "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    for (std::uint8_t c : screen) {
        for (int k = 0; k < 3; ++k) {
            const std::uint8_t v = dac[c * 3 + k];
            ppm += static_cast<char>((v << 2) | (v >> 4));
        }
    }
    return SDL_SaveFile(path, ppm.data(), ppm.size()) ? 0 : 1;
}

// 새 게임 흐름: START.DAT -> 지역 0 이벤트 0 -> 필드 진입. 스크립트가 끝난 뒤의 화면을 PPM 으로 쓴다.
int CommandNewGame(const fs::GameData& data, const char* out_path, const char* frames_dir = nullptr) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    // 지역 이름 표시가 키를 기다린다. 스페이스 등 게임 동작이 있는 키를 피해 'A' 를 잠깐 누른다.
    int frame = 0;
    clock.SetPresenter([&] {
        const auto r = clock.Retraces();
        // 지역 이름은 아무 키나, 대사는 스페이스를 기다린다.
        if (r % 300 == 200) keyboard.Press(0x1E);
        if (r % 300 == 205) keyboard.Release(0x1E);
        if (r % 40 == 20) keyboard.Press(input::scan::kSpace);
        if (r % 40 == 25) keyboard.Release(input::scan::kSpace);
        if (r > 20000) throw StopCapture{};
        if (frames_dir && frame % 4 == 0) {
            std::vector<std::uint8_t> buf(320 * 200 + 768);
            vga.CaptureVisible(buf.data());
            std::copy(vga.Dac().begin(), vga.Dac().end(), buf.begin() + 320 * 200);
            char name[32];
            std::snprintf(name, sizeof(name), "/%05d.raw", frame);
            SDL_SaveFile((std::string(frames_dir) + name).c_str(), buf.data(), buf.size());
        }
        ++frame;
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    auto state = game::GameState::Parse(engine.ReadOrThrow(".\\DATA\\start.dat"));
    if (!state) {
        std::printf("NEWGAME FAIL start.dat\n");
        return 1;
    }
    game::Field field(engine);
    game::ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    clock.SetTickHook([&field] { field.OnTimerTick(); });
    vm.LoadArea(0);
    state->Var(0) = 0;
    try {
        vm.Run(0);
    } catch (const StopCapture&) {
        std::printf("NEWGAME FAIL did not finish\n");
        return 1;
    }
    std::vector<std::uint8_t> screen(320 * 200);
    vga.CaptureVisible(screen.data());
    std::printf("NEWGAME area %d map %d after %llu retraces\n", field.Area(), field.MapIndex(),
                static_cast<unsigned long long>(clock.Retraces()));
    return WritePpm(out_path, screen, vga.Dac());
}

// 큰 맵을 방향키로 걸은 뒤, 조금씩 그려 온 배경이 처음부터 다시 그린 배경과 같은지 본다.
int CommandWalk(const fs::GameData& data, int area, int map) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    game::Field field(engine);
    clock.SetTickHook([&field] { field.OnTimerTick(); });
    field.LoadArea(area);
    field.DebugSetTileAnimation(false);
    game::FieldEntry entry;
    entry.map = map;
    entry.player_x = 0xA0;
    entry.player_y = 0x68;
    entry.frame = 8;
    field.Enter(entry);

    struct Leg { std::uint8_t key; int frames; };
    const Leg legs[] = {{input::scan::kRight, 300}, {input::scan::kDown, 240}, {input::scan::kLeft, 160},
                        {input::scan::kUp, 120},    {input::scan::kRight, 90}, {input::scan::kDown, 60}};
    int failures = 0;
    // 깨끗한 배경 페이지는 원본도 0xFFC0 에서 감싸는 복사 함수로만 다룬다. 그래서 같은 규칙으로 읽는다.
    auto capture_clean = [&](std::vector<std::uint8_t>& out) {
        const std::int64_t start = field.DebugCleanPage();
        out.resize(320 * 200);
        for (int y = 0; y < 200; ++y) {
            for (int x = 0; x < 320; ++x) {
                std::int64_t a = (start + y * 88 + x / 4) % video::kPageWrap;
                if (a < 0) a += video::kPageWrap;
                out[static_cast<std::size_t>(y) * 320 + x] = vga.At(static_cast<std::uint32_t>(a), x & 3);
            }
        }
    };
    for (const Leg& leg : legs) {
        keyboard.Press(leg.key);
        for (int i = 0; i < leg.frames; ++i) {
            field.Frame();
        }
        keyboard.Release(leg.key);
        for (int i = 0; i < 64 && !field.Aligned(); ++i) {
            field.Frame();
        }
        {
            // 보이는 화면도 남긴다 (눈으로 확인용)
            std::vector<std::uint8_t> shown(320 * 200);
            vga.CaptureVisible(shown.data());
            WritePpm(("work/verify/walk_" + std::to_string(&leg - legs) + ".ppm").c_str(), shown, vga.Dac());
        }
        std::vector<std::uint8_t> incremental, fresh;
        capture_clean(incremental);
        field.DebugRedraw();
        capture_clean(fresh);
        int diff = 0;
        for (std::size_t k = 0; k < fresh.size(); ++k) {
            diff += incremental[k] != fresh[k];
        }
        std::printf("WALK key %02X -> scroll (%d, %d) player (%d, %d): %d differing pixel(s)\n", leg.key,
                    field.ScrollX(), field.ScrollY(), field.PlayerX(), field.PlayerY(), diff);
        if (diff != 0) {
            const std::string base = "work/verify/walk_" + std::to_string(leg.key);
            SDL_SaveFile((base + "_inc.raw").c_str(), incremental.data(), incremental.size());
            SDL_SaveFile((base + "_fresh.raw").c_str(), fresh.data(), fresh.size());
        }
        failures += diff != 0;
    }
    return failures ? 1 : 0;
}

// 지역 0 의 이벤트 0 을 인자 param 으로 실행하며 매 프레임을 out_dir 에 쓴다 (대화창 확인용).
// 원본 스크립트를 그대로 돌리므로 검사 코드에 원본 대사가 들어가지 않는다.
int CommandEvent(const fs::GameData& data, int param, const std::string& out_dir) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    int frame = 0;
    clock.SetPresenter([&] {
        const auto r = clock.Retraces();
        if (r % 12 == 0) keyboard.Press(input::scan::kSpace);
        if (r % 12 == 6) keyboard.Release(input::scan::kSpace);
        std::vector<std::uint8_t> buf(320 * 200 + 768);
        vga.CaptureVisible(buf.data());
        std::copy(vga.Dac().begin(), vga.Dac().end(), buf.begin() + 320 * 200);
        char name[32];
        std::snprintf(name, sizeof(name), "/%05d.raw", frame++);
        SDL_SaveFile((out_dir + name).c_str(), buf.data(), buf.size());
        if (frame > 4000) {
            throw StopCapture{};
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    auto state = game::GameState::Parse(engine.ReadOrThrow(".\\DATA\\start.dat"));
    game::Field field(engine);
    game::ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    clock.SetTickHook([&field] { field.OnTimerTick(); });
    vm.LoadArea(0);
    game::FieldEntry entry;  // 오두막 안 (새 게임의 필드 진입과 같은 맵)
    entry.map = 2;
    entry.player_x = 96;
    entry.player_y = 56;
    entry.frame = 8;
    try {
        field.MoveTo(entry);
        state->Var(0) = 0;
        vm.Run(static_cast<std::uint16_t>(param));
    } catch (const StopCapture&) {
        std::printf("EVENT stopped after %d frames\n", frame);
        return 1;
    }
    std::printf("EVENT %d done after %d frames\n", param, frame);
    return 0;
}

// 획득 알림 세 종류(아이템, 돈, 빈 상자)를 띄우고 메시지가 다 들어온 화면을 쓴다 (눈으로 확인용).
int CommandNotice(const fs::GameData& data, const std::string& out_dir) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    std::uint64_t shown_at = 0;
    int shot = 0;
    clock.SetPresenter([&] {
        const auto r = clock.Retraces();
        if (shown_at && r == shown_at + 40) {
            std::vector<std::uint8_t> screen(320 * 200);
            vga.CaptureVisible(screen.data());
            WritePpm((out_dir + "/notice_" + std::to_string(shot++) + ".ppm").c_str(), screen, vga.Dac());
            keyboard.Press(input::scan::kSpace);
            keyboard.Release(input::scan::kSpace);
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    auto state = game::GameState::Parse(engine.ReadOrThrow(".\\DATA\\start.dat"));
    game::Field field(engine);
    field.SetState(&*state);
    field.LoadArea(0);
    game::FieldEntry entry;
    entry.map = 2;
    entry.player_x = 0xA0;
    entry.player_y = 0x68;
    entry.frame = 8;
    field.MoveTo(entry);
    const int kinds[3][3] = {{34, 1, 0}, {0, 150, 2}, {0, 0, 4}};
    for (const auto& k : kinds) {
        shown_at = clock.Retraces();
        field.GainNotice(k[0], k[1], k[2]);
    }
    std::printf("NOTICE %d screens, money now %d\n", shot, state->Mem32(0x7EA34));
    return shot == 3 ? 0 : 1;
}

// 원본 세이브를 읽어 그대로 다시 쓰면 같은 바이트가 나와야 한다 (검사 워드는 원본 값 그대로 넣는다).
int CommandSaves(const fs::GameData& data) {
    int failures = 0, checked = 0;
    for (int i = -1; i < game::SaveStore::kSlots; ++i) {
        const std::string name = i < 0 ? ".\\DATA\\start.dat" : ".\\DATA\\save" + std::to_string(i) + ".dat";
        auto file = data.Read(name);
        if (!file) {
            continue;
        }
        ++checked;
        const std::vector<std::uint8_t> original = *file;
        auto state = game::GameState::Parse(std::move(*file));
        if (!state || original.size() < game::kStateMinimumSize) {
            std::printf("SAVES FAIL %s does not parse\n", name.c_str());
            ++failures;
            continue;
        }
        const std::size_t c = game::kStateMinimumSize - 2;
        const auto check = static_cast<std::uint16_t>(original[c] | (original[c + 1] << 8));
        const auto again = state->Serialize(check ^ 0x7F7F);
        const bool same = again.size() == original.size() && std::equal(again.begin(), again.end(), original.begin());
        std::printf("SAVES %s: %zu bytes, area %u map %u, %s\n", name.c_str(), original.size(), state->Area(),
                    state->MapIndex(), same ? "same" : "DIFFERENT");
        failures += same ? 0 : 1;
    }
    std::printf("saves: %d file(s), %d mismatch(es)\n", checked, failures);
    return checked > 0 && failures == 0 ? 0 : 1;
}

// 세이브를 불러와 메뉴를 돌아본다. 키 목록은 쉼표로 나눈 낱말:
//   up down left right enter esc space a : 그 키를 3귀선 누른다 (뒤에 20귀선 쉰다). down30 처럼 붙인 수만큼 누른다
//   wN : N 귀선 쉰다,  s : 화면을 쓴다
int CommandMenu(const fs::GameData& data, int slot, const std::string& out_dir, const std::string& save_dir,
                const std::string& keys) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    std::vector<std::string> steps;
    for (std::size_t p = 0; p <= keys.size();) {
        const std::size_t q = keys.find(',', p);
        steps.push_back(keys.substr(p, q == std::string::npos ? std::string::npos : q - p));
        if (q == std::string::npos) break;
        p = q + 1;
    }
    // 첫 낱말이 "@shop3.0" / "@magic3" / "@inn3" 이면 필드에 들어간 뒤 그 상점을 바로 연다.
    // "@run1.5.39" 는 지역 1 을 열고 사건 5 를 인자 39 로 실행한다. "@run4.4.6+4.4.33" 처럼 + 로 이어 차례로 실행한다.
    std::string direct;
    if (!steps.empty() && !steps[0].empty() && steps[0][0] == '@') {
        direct = steps[0].substr(1);
        steps.erase(steps.begin());
    }
    std::size_t step = 0;
    std::uint64_t until = 0;
    std::uint8_t held = 0;
    int shot = 0;
    bool started = false;
    clock.SetPresenter([&] {
        if (!started) return;
        const auto r = clock.Retraces();
        if (r < until) return;
        if (held) {
            keyboard.Release(held);
            held = 0;
            until = r + 20;
            return;
        }
        if (step >= steps.size()) throw StopCapture{};
        const std::string t = steps[step++];
        struct Named { const char* first; std::uint8_t second; };
        static const Named kKeys[] = {
            {"up", input::scan::kUp},       {"down", input::scan::kDown}, {"left", input::scan::kLeft},
            {"right", input::scan::kRight}, {"enter", input::scan::kEnter}, {"esc", input::scan::kEsc},
            {"space", input::scan::kSpace}, {"a", 0x1E}};
        // "+down" / "-down": 누르기와 떼기만 (누른 채로 화면을 찍을 때)
        if (t.size() > 1 && (t[0] == '+' || t[0] == '-')) {
            for (const auto& k : kKeys) {
                if (t.compare(1, std::string::npos, k.first) == 0) {
                    if (t[0] == '+') {
                        keyboard.Press(k.second);
                    } else {
                        keyboard.Release(k.second);
                    }
                }
            }
            return;
        }
        for (const auto& k : kKeys) {
            const std::size_t n = std::strlen(k.first);
            if (t.compare(0, n, k.first) == 0 && (t.size() == n || std::isdigit(static_cast<unsigned char>(t[n])))) {
                keyboard.Press(k.second);
                held = k.second;
                until = r + (t.size() > n ? static_cast<std::uint64_t>(std::atoi(t.c_str() + n)) : 3);  // "down30" = 30귀선
                return;
            }
        }
        if (!t.empty() && t[0] == 'w') {
            until = r + static_cast<std::uint64_t>(std::atoi(t.c_str() + 1));
        } else if (t == "s") {
            char name[32];
            std::snprintf(name, sizeof(name), "/menu_%02d.ppm", shot++);
            if (vga.HiRes()) {
                std::vector<std::uint8_t> screen(vga.HiResPixels(), vga.HiResPixels() + 640 * 480);
                WritePpm((out_dir + name).c_str(), screen, vga.Dac(), 640, 480);
            } else {
                std::vector<std::uint8_t> screen(320 * 200);
                vga.CaptureVisible(screen.data());
                WritePpm((out_dir + name).c_str(), screen, vga.Dac());
            }
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    if (slot < 0) {
        // 타이틀부터 게임 흐름 전체 (CONTINUE 확인용)
        started = true;
        try {
            game::GameMain(engine, save_dir);
        } catch (const StopCapture&) {
        }
        std::printf("MENU %d screen(s) from title\n", shot);
        return 0;
    }
    engine.Init();
    const game::SaveStore store(save_dir, &data);
    auto file = store.Read(slot);
    auto state = file ? game::GameState::Parse(std::move(*file)) : std::nullopt;
    if (!state) {
        std::printf("MENU FAIL save %d\n", slot);
        return 1;
    }
    game::Field field(engine);
    game::ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    game::Menu menu(engine, field, *state, store);
    field.SetMenu([&] {
        const int event = menu.Run();
        if (event != -1) vm.Run(static_cast<std::uint16_t>(event));
    });
    game::Battle battle(engine, field, *state);
    const auto fight = [&](int group, int flag) {
        field.BeforeBattle();
        battle.Run(group, flag);
        field.AfterBattle(flag);
    };
    field.SetBattle(fight);
    vm.SetShops({[&](int number, int kind) { menu.Shop(number, kind); },
                 [&](int number) { menu.MagicShop(number); },
                 [&](int number) { return menu.Inn(number); },
                 fight});
    clock.SetTickHook([&field, &battle] {
        field.OnTimerTick();
        battle.Tick();
    });
    try {
        vm.LoadArea(static_cast<int>(state->Area()));
        game::FieldEntry entry;
        entry.map = static_cast<int>(state->MapIndex());
        entry.scroll_x = static_cast<int>(state->ScrollX());
        entry.scroll_y = static_cast<int>(state->ScrollY());
        entry.player_x = static_cast<int>(state->PlayerX());
        entry.player_y = static_cast<int>(state->PlayerY());
        entry.frame = state->Mem8(0x7E1FC);
        entry.layer = state->Mem8(0x7E1FB);
        entry.music = state->Var(4);
        started = true;
        field.Enter(entry);
        if (direct.rfind("shop", 0) == 0) {
            menu.Shop(std::atoi(direct.c_str() + 4), std::atoi(direct.c_str() + direct.find('.') + 1));
        } else if (direct.rfind("magic", 0) == 0) {
            menu.MagicShop(std::atoi(direct.c_str() + 5));
        } else if (direct.rfind("run", 0) == 0) {
            // "@run4.4.6+4.4.32": 사건을 차례로 실행한다 (앞 사건으로 맵에 들어간 뒤 그 맵의 사건)
            const char* p = direct.c_str() + 3;
            while (true) {
                char* end = nullptr;
                const int area = static_cast<int>(std::strtol(p, &end, 10));
                const int event = static_cast<int>(std::strtol(end + 1, &end, 10));
                const int param = static_cast<int>(std::strtol(end + 1, &end, 10));
                if (area != field.Area()) {
                    vm.LoadArea(area);
                }
                state->Var(0) = static_cast<std::uint16_t>(event);
                vm.Run(static_cast<std::uint16_t>(param));
                if (*end != '+') {
                    break;
                }
                p = end + 1;
            }
        } else if (direct == "ending") {
            game::RunEnding(engine);
            std::printf("MENU ending finished\n");
        } else if (direct.rfind("pspell", 0) == 0) {
            char* end = nullptr;
            const int group = static_cast<int>(std::strtol(direct.c_str() + 6, &end, 10));
            battle.ForcePartySpell(static_cast<int>(std::strtol(end + 1, &end, 10)));
            field.BeforeBattle();
            battle.Run(group, 0);
            field.AfterBattle(0);
        } else if (direct.rfind("mspell", 0) == 0) {
            char* end = nullptr;
            const int group = static_cast<int>(std::strtol(direct.c_str() + 6, &end, 10));
            battle.ForceMonsterSpell(static_cast<int>(std::strtol(end + 1, &end, 10)));
            field.BeforeBattle();
            battle.Run(group, 0);
            field.AfterBattle(0);
        } else if (direct.rfind("battle", 0) == 0) {
            const int group = std::atoi(direct.c_str() + 6);
            field.BeforeBattle();
            battle.Run(group, 0);
            field.AfterBattle(0);
            std::printf("MENU battle %d won\n", group);
        } else if (direct.rfind("inn", 0) == 0) {
            if (menu.Inn(std::atoi(direct.c_str() + 3))) {
                std::printf("MENU inn: slept\n");
                vm.Run(0);
            }
        }
        while (true) field.Frame();
    } catch (const StopCapture&) {
    } catch (const game::QuitToTitle&) {
        std::printf("MENU quit to title\n");
    } catch (const game::GameOver&) {
        std::printf("MENU game over\n");
    }
    std::printf("MENU %d screen(s), area %d map %d (state area %u)\n", shot, field.Area(), field.MapIndex(), state->Area());
    return 0;
}

// 사건 하나를 새 게임 상태에서 돌린다. 결과: OK, LIMIT(상한), TITLE, GAMEOVER, HALT, ERROR.
// HALT 는 원본도 오류로 멈추는 경우다 (없는 동료를 내보내는 등). 새 게임 상태에서 아무 사건이나 돌리므로 생긴다.
std::string SweepOne(const fs::GameData& data, int area, int event, int param, int map, std::uint64_t limit,
                     const std::string& out_dir) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    bool started = false;
    std::uint64_t release_at = 0;
    clock.SetPresenter([&] {
        if (!started) return;
        const auto r = clock.Retraces();
        if (r > limit) throw StopCapture{};
        if (r % 12 == 0) {
            keyboard.Press(input::scan::kSpace);
            release_at = r + 3;
        } else if (r == release_at) {
            keyboard.Release(input::scan::kSpace);
        }
        if (r % 40 == 0) {
            keyboard.ClearLastPressed();
            keyboard.Press(input::scan::kDown);  // 지역 이름 표시 등 "아무 키" 대기
        } else if (r % 40 == 3) {
            keyboard.Release(input::scan::kDown);
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    auto file = data.Read(".\\DATA\\START.DAT");
    auto state = file ? game::GameState::Parse(std::move(*file)) : std::nullopt;
    if (!state) return "ERROR no START.DAT";
    game::Field field(engine);
    game::ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    const game::SaveStore store("", &data);
    game::Menu menu(engine, field, *state, store);
    field.SetMenu([&] {
        const int ev = menu.Run();
        if (ev != -1) vm.Run(static_cast<std::uint16_t>(ev));
    });
    game::Battle battle(engine, field, *state);
    const auto fight = [&](int group, int flag) {
        field.BeforeBattle();
        battle.Run(group, flag);
        field.AfterBattle(flag);
    };
    field.SetBattle(fight);
    vm.SetShops({[&](int number, int kind) { menu.Shop(number, kind); },
                 [&](int number) { menu.MagicShop(number); },
                 [&](int number) { return menu.Inn(number); },
                 fight});
    clock.SetTickHook([&field, &battle] {
        field.OnTimerTick();
        battle.Tick();
    });
    try {
        vm.LoadArea(area);
        game::FieldEntry entry;
        entry.map = map;
        entry.player_x = 160;
        entry.player_y = 104;
        entry.frame = 8;
        entry.music = 0;
        started = true;
        field.Enter(entry);
        state->Var(0) = static_cast<std::uint16_t>(event);
        vm.Run(static_cast<std::uint16_t>(param));
        // 사건이 끝난 뒤 필드도 잠깐 돌린다 (사건이 남긴 상태로 그리기)
        for (int i = 0; i < 60; ++i) {
            field.Frame();
        }
    } catch (const StopCapture&) {
        if (!out_dir.empty()) {  // 어디서 멈췄는지 보도록 화면을 남긴다
            std::vector<std::uint8_t> screen(320 * 200);
            vga.CaptureVisible(screen.data());
            char name[64];
            std::snprintf(name, sizeof(name), "/sweep_%d_%d_%d.ppm", area, event, param);
            WritePpm((out_dir + name).c_str(), screen, vga.Dac());
        }
        return "LIMIT";
    } catch (const game::QuitToTitle&) {
        return "TITLE";
    } catch (const game::GameOver&) {
        return "GAMEOVER";
    } catch (const std::exception& e) {
        const std::string what = e.what();
        if (what.find("party member") != std::string::npos) {
            return "HALT " + what;  // JoinParty / LeaveParty: 원본도 멈춘다
        }
        return "ERROR " + what;
    }
    return "OK";
}

// 무리 하나와 싸운다. 결과: WON, LOST, LIMIT, EMPTY, ERROR
std::string SweepBattleOne(const fs::GameData& data, int group, std::uint64_t limit, const std::string& out_dir,
                           int party_spell = -1, int monster_spell = -1, bool boost_hp = true,
                           std::string* report = nullptr, bool new_game = false) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    clock.SetAutoAdvance(true);
    bool started = false;
    clock.SetPresenter([&] {
        if (!started) return;
        const auto r = clock.Retraces();
        if (r > limit) throw StopCapture{};
        switch (r % 24) {
            case 0: keyboard.Press(input::scan::kUp); break;      // 공격
            case 3: keyboard.Release(input::scan::kUp); break;
            case 12: keyboard.Press(input::scan::kEnter); break;  // 대상 고르기, 글 넘기기
            case 15: keyboard.Release(input::scan::kEnter); break;
            default: break;
        }
        if (r % 24 == 6) {
            keyboard.Press(input::scan::kSpace);
        } else if (r % 24 == 9) {
            keyboard.Release(input::scan::kSpace);
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    const char* save_dir = SDL_getenv("PROTOCOSS_SAVEDIR");  // 기기에서 꺼낸 세이브 등
    const game::SaveStore store(save_dir ? save_dir : "", &data);
    auto file = new_game ? data.Read(".\\DATA\\START.DAT") : store.Read(0);
    auto state = file ? game::GameState::Parse(std::move(*file)) : std::nullopt;
    if (!state) return "ERROR no save";
    // 동료 기록 0x0007EB10 + m x 0x99: +0x0A 파티에 있음, +0x0B 다음 레벨까지 경험치, +0x0F 체력, +0x13 마력,
    // +0x31 레벨. 치트 확인용으로 앞뒤 값을 적는다.
    const auto snapshot = [&](const char* tag) {
        if (!report) return;
        char line[160];
        std::snprintf(line, sizeof(line), "%s money=%u", tag, state->Mem32(0x7EA34));
        *report += line;
        for (int m = 0; m < 11; ++m) {
            const std::uint32_t base = 0x7EB10 + 0x99 * static_cast<std::uint32_t>(m);
            if (state->Mem8(base + 0x0A) != 1) continue;
            std::snprintf(line, sizeof(line), " [%d lv%d exp%d hp%d mp%d]", m, state->Mem8(base + 0x31),
                          static_cast<int>(state->Mem32(base + 0x0B)), state->Mem8(base + 0x0F) | (state->Mem8(base + 0x10) << 8),
                          state->Mem8(base + 0x13) | (state->Mem8(base + 0x14) << 8));
            *report += line;
        }
        *report += "\n";
    };
    for (int m = 0; m < 11 && boost_hp; ++m) {  // 동료 체력 9999 (+0x0F 체력, +0x11 최대)
        const std::uint32_t base = 0x7EB10 + 0x99 * static_cast<std::uint32_t>(m);
        if (state->Mem8(base + 0x0A) != 1) continue;
        for (std::uint32_t off : {0x0Fu, 0x11u}) {
            state->Mem8(base + off) = 9999 & 0xFF;
            state->Mem8(base + off + 1) = 9999 >> 8;
        }
    }
    game::Field field(engine);
    game::ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    game::Battle battle(engine, field, *state);
    if (party_spell >= 0) battle.ForcePartySpell(party_spell);
    if (monster_spell >= 0) battle.ForceMonsterSpell(monster_spell);
    clock.SetTickHook([&field, &battle] {
        field.OnTimerTick();
        battle.Tick();
    });
    std::string result = "WON";
    try {
        vm.LoadArea(static_cast<int>(state->Area()));
        game::FieldEntry entry;
        entry.map = static_cast<int>(state->MapIndex());
        entry.scroll_x = static_cast<int>(state->ScrollX());
        entry.scroll_y = static_cast<int>(state->ScrollY());
        entry.player_x = static_cast<int>(state->PlayerX());
        entry.player_y = static_cast<int>(state->PlayerY());
        entry.frame = state->Mem8(0x7E1FC);
        entry.music = state->Var(4);
        started = true;
        field.Enter(entry);
        if (!game::MonsterGroupExists(engine, group)) {
            return "EMPTY";  // 쓰지 않는 칸 (원본은 이 무리로 싸우면 DOS 로 나간다)
        }
        snapshot("before");
        const auto t0 = clock.Retraces();
        field.BeforeBattle();
        battle.Run(group, 0);
        field.AfterBattle(0);
        snapshot("after ");
        if (report) {
            *report += "retraces=" + std::to_string(clock.Retraces() - t0) + "\n";
        }
    } catch (const StopCapture&) {
        result = "LIMIT";
    } catch (const game::GameOver&) {
        result = "LOST";
    } catch (const std::exception& e) {
        return std::string("ERROR ") + e.what();
    }
    if (result == "LIMIT" && !out_dir.empty()) {
        std::vector<std::uint8_t> screen(320 * 200);
        vga.CaptureVisible(screen.data());
        char name[64];
        std::snprintf(name, sizeof(name), "/battle_%03d_%d_%d.ppm", group, party_spell, monster_spell);
        WritePpm((out_dir + name).c_str(), screen, vga.Dac());
    }
    return result;
}

// 실행 파일의 문구를 판본에 맞게 찾는지 (1996년 판과 2023년 수정판)
int CommandExeStrings(const fs::GameData& data) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    game::Engine engine(data, vga, keyboard, mixer, clock);
    std::string report;
    const bool ok = engine.CheckOriginalStrings(report);
    std::printf("%sEXE-STRINGS %s\n", report.c_str(), ok ? "OK" : "FAILED");
    return ok ? 0 : 1;
}

// 포트 설정 화면을 소프트웨어 렌더러로 그려 PPM 으로 쓴다 (커서를 아래로 down 번 옮기고 그 줄을 켠다)
int CommandSettingsScreen(const fs::GameData& data, const char* out_path, int down) {
    auto hangul = data.Read("HANGUL.FNT");
    auto english = data.Read("ENGLISH.FNT");
    if (!hangul || !english) {
        std::fprintf(stderr, "font files not found\n");
        return 1;
    }
    SDL_Surface* surface = SDL_CreateSurface(320, 240, SDL_PIXELFORMAT_XRGB8888);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!renderer) {
        std::fprintf(stderr, "renderer: %s\n", SDL_GetError());
        return 1;
    }
    app::SettingsScreen screen;
    screen.SetFont(formats::Font::Load(std::move(*hangul), std::move(*english)));
    app::Settings values;
    values.cheats = static_cast<std::uint32_t>(game::Cheat::kExpMoney) | static_cast<std::uint32_t>(game::Cheat::kFast);
    screen.Open(values);
    SDL_Event ev{};
    ev.type = SDL_EVENT_KEY_DOWN;
    ev.key.scancode = SDL_SCANCODE_DOWN;
    for (int k = 0; k < down; ++k) {
        screen.HandleEvent(renderer, ev);
    }
    ev.key.scancode = SDL_SCANCODE_RETURN;
    screen.HandleEvent(renderer, ev);
    SDL_SetRenderDrawColor(renderer, 60, 90, 60, 255);  // 게임 화면 자리
    SDL_RenderClear(renderer);
    screen.Render(renderer);
    SDL_RenderPresent(renderer);
    std::vector<std::uint8_t> rgb;
    for (int y = 0; y < 240; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(surface->pixels) + y * surface->pitch);
        for (int x = 0; x < 320; ++x) {
            rgb.push_back(static_cast<std::uint8_t>(row[x] >> 16));
            rgb.push_back(static_cast<std::uint8_t>(row[x] >> 8));
            rgb.push_back(static_cast<std::uint8_t>(row[x]));
        }
    }
    std::printf("cheats after toggle: 0x%x, touch %d, orb gift %d\n", screen.Values().cheats, screen.Values().touch_mode,
                screen.GiftRequested() ? 1 : 0);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    const std::string header = "P6\n320 240\n255\n";
    rgb.insert(rgb.begin(), header.begin(), header.end());
    return SDL_SaveFile(out_path, rgb.data(), rgb.size()) ? 0 : 1;
}

// 소환수 확인: SAVE0 에 소환수 kind 를 level 로 넣고, 첫 차례마다 부르게 하며 화면을 남긴다
int CommandSummonTest(const fs::GameData& data, int group, int kind, int level, int times, const std::string& out_dir,
                      bool by_keys) {
    video::Vga vga;
    input::Keyboard keyboard;
    audio::Mixer mixer;
    system::RetraceClock clock;
    // PROTOCOSS_REALTIME 이 있으면 앱처럼 다른 스레드가 실제 시간(약 70Hz)으로 시계를 돌린다
    const bool realtime = SDL_getenv("PROTOCOSS_REALTIME") != nullptr;
    clock.SetAutoAdvance(!realtime);
    std::atomic<bool> stop_clock{false};
    std::thread ticker;
    if (realtime) {
        ticker = std::thread([&] {
            const Uint64 start = SDL_GetPerformanceCounter();
            std::uint64_t done = 0;
            while (!stop_clock) {
                const double sec = static_cast<double>(SDL_GetPerformanceCounter() - start) / static_cast<double>(SDL_GetPerformanceFrequency());
                const auto want = static_cast<std::uint64_t>(sec * system::kVgaRefreshHz);
                if (want > done) {
                    clock.Advance(want - done);
                    done = want;
                }
                SDL_Delay(2);
            }
        });
    }
    struct StopTicker {
        std::atomic<bool>& stop;
        std::thread& t;
        system::RetraceClock& c;
        ~StopTicker() {
            stop = true;
            c.RequestQuit();
            if (t.joinable()) t.join();
        }
    } stop_ticker{stop_clock, ticker, clock};
    int shot = 0;
    bool started = false;
    const char* slow_env = SDL_getenv("PROTOCOSS_SLOW");  // 프레임마다 이만큼 (ms) 늦춘다: 느린 기기 흉내
    const int slow_ms = slow_env ? std::atoi(slow_env) : 0;
    clock.SetPresenter([&] {
        if (slow_ms > 0) SDL_Delay(static_cast<Uint32>(slow_ms));
        if (!started) return;
        const auto r = clock.Retraces();
        if (r > 200000) throw StopCapture{};
        if (!out_dir.empty() && r % 6 == 0) {
            std::vector<std::uint8_t> screen(320 * 200);
            vga.CaptureVisible(screen.data());
            char name[64];
            std::snprintf(name, sizeof(name), "/s%05d.ppm", shot++);
            WritePpm((out_dir + name).c_str(), screen, vga.Dac());
        }
        if (by_keys) {
            // 실제 명령: 마법(오른쪽) -> 소환(아래) -> 고르기(엔터) -> 대상(엔터), 그사이 스페이스로 글을 넘긴다
            // PROTOCOSS_SUMMON_RIGHT=n 이면 소환 목록에서 오른쪽으로 n 칸 옮겨 고른다
            static const int right = SDL_getenv("PROTOCOSS_SUMMON_RIGHT") ? std::atoi(SDL_getenv("PROTOCOSS_SUMMON_RIGHT")) : 0;
            std::vector<std::uint8_t> seq = {input::scan::kRight, input::scan::kDown};
            for (int k = 0; k < right; ++k) seq.push_back(input::scan::kRight);
            seq.insert(seq.end(), {input::scan::kEnter, input::scan::kEnter, input::scan::kSpace});
            const std::uint64_t cycle = 30 * seq.size();
            const auto phase = r % cycle;
            const std::uint8_t key = seq[static_cast<std::size_t>(phase / 30)];
            if (phase % 30 == 0) keyboard.Press(key);
            if (phase % 30 == 6) keyboard.Release(key);
        } else {
            if (r % 24 == 0) keyboard.Press(input::scan::kSpace);
            if (r % 24 == 6) keyboard.Release(input::scan::kSpace);
        }
    });
    game::Engine engine(data, vga, keyboard, mixer, clock);
    engine.SetCheats(CheatsFromEnv());
    engine.Init();
    // PROTOCOSS_SAVEDIR 가 있으면 그 폴더의 save0.dat (기기에서 꺼낸 세이브 등)
    const char* save_dir = SDL_getenv("PROTOCOSS_SAVEDIR");
    const game::SaveStore store(save_dir ? save_dir : "", &data);
    auto file = store.Read(0);
    auto state = file ? game::GameState::Parse(std::move(*file)) : std::nullopt;
    if (!state) return 1;
    for (int m = 0; m < 11; ++m) {  // 동료 체력 9999 (지지 않게)
        const std::uint32_t base = 0x7EB10 + 0x99 * static_cast<std::uint32_t>(m);
        if (state->Mem8(base + 0x0A) != 1) continue;
        for (std::uint32_t off : {0x0Fu, 0x11u}) {
            state->Mem8(base + off) = 9999 & 0xFF;
            state->Mem8(base + off + 1) = 9999 >> 8;
        }
    }
    game::GainSummon(engine, *state, kind, level);
    game::Field field(engine);
    game::ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    game::Battle battle(engine, field, *state);
    clock.SetTickHook([&field, &battle] {
        field.OnTimerTick();
        battle.Tick();
    });
    try {
        vm.LoadArea(static_cast<int>(state->Area()));
        game::FieldEntry entry;
        entry.map = static_cast<int>(state->MapIndex());
        entry.scroll_x = static_cast<int>(state->ScrollX());
        entry.scroll_y = static_cast<int>(state->ScrollY());
        entry.player_x = static_cast<int>(state->PlayerX());
        entry.player_y = static_cast<int>(state->PlayerY());
        entry.music = state->Var(4);
        started = true;
        field.Enter(entry);
        for (int t = 0; t < times; ++t) {
            state->SetMem16(0x80AFC + 0x2E * static_cast<std::uint32_t>(kind) + 0x26, 999);  // 기운
            // PROTOCOSS_MONSTER_SPELL=n 이면 소환 대신 몬스터가 첫 차례에 마법 n 을 쓴다 (몬스터 마법 연출 확인)
            if (const char* ms = SDL_getenv("PROTOCOSS_MONSTER_SPELL")) {
                battle.ForceMonsterSpell(std::atoi(ms));
            } else if (!by_keys) {
                battle.ForceSummon(kind, SDL_getenv("PROTOCOSS_SUMMON_WAIT") ? std::atoi(SDL_getenv("PROTOCOSS_SUMMON_WAIT")) : 0);
            }
            // PROTOCOSS_FIRST_SPELL=n 이면 첫 차례에 구슬 마법 n 을 먼저 쓴다 (예: 63 아이롤토스)
            if (t == 0 && SDL_getenv("PROTOCOSS_FIRST_SPELL")) battle.ForcePartySpell(std::atoi(SDL_getenv("PROTOCOSS_FIRST_SPELL")));
            field.BeforeBattle();
            battle.Run(group, 0);
            field.AfterBattle(0);
            std::printf("SUMMON run %d done (level now %d)\n", t, state->Mem8(0x80AFC + 0x2E * static_cast<std::uint32_t>(kind) + 0x24));
        }
    } catch (const StopCapture&) {
        std::printf("SUMMON limit\n");
    } catch (const std::exception& e) {
        std::printf("SUMMON ERROR %s\n", e.what());
        return 1;
    }
    std::printf("SUMMON %d screen(s)\n", shot);
    return 0;
}

// 치트 확인: 원래 체력으로 한 무리와 싸우고 앞뒤의 돈·경험치·체력·마력을 적는다 (PROTOCOSS_CHEATS 로 치트)
int CommandCheatBattle(const fs::GameData& data, bool new_game, int group, int party_spell, const std::string& out_dir) {
    std::string report;
    const std::string r = SweepBattleOne(data, group, 60000, out_dir, party_spell, -1, false, &report, new_game);
    std::printf("%s%s\n", report.c_str(), r.c_str());
    return r.rfind("ERROR", 0) == 0 ? 1 : 0;
}

int CommandSweepBattle(const fs::GameData& data, int first, int last, const std::string& out_dir) {
    int errors = 0;
    for (int g = first; g <= last; ++g) {
        const std::string r = SweepBattleOne(data, g, 30000, out_dir);
        errors += r.rfind("ERROR", 0) == 0 ? 1 : 0;
        std::printf("BATTLE %d: %s\n", g, r.c_str());
        std::fflush(stdout);
    }
    std::printf("BATTLE %d group(s), %d error(s)\n", last - first + 1, errors);
    return errors == 0 ? 0 : 1;
}

// 마법마다 한 번은 첫 동료가, 한 번은 몬스터가 쓰게 한다 (두 효과 함수표 0x00071DF4, 0x00071C98 전부)
int CommandSweepSpell(const fs::GameData& data, int group, const std::string& out_dir) {
    int errors = 0;
    for (int spell = 0; spell < 87; ++spell) {
        const std::string a = SweepBattleOne(data, group, 30000, out_dir, spell, -1);
        const std::string b = SweepBattleOne(data, group, 30000, out_dir, -1, spell);
        errors += (a.rfind("ERROR", 0) == 0) + (b.rfind("ERROR", 0) == 0);
        std::printf("SPELL %d: party %s, monster %s\n", spell, a.c_str(), b.c_str());
        std::fflush(stdout);
    }
    std::printf("SPELL 87 spell(s), %d error(s)\n", errors);
    return errors == 0 ? 0 : 1;
}

int CommandSweep(const fs::GameData& data, const std::string& list, const std::string& out_dir) {
    std::size_t size = 0;
    void* p = SDL_LoadFile(list.c_str(), &size);
    if (!p) {
        std::printf("SWEEP FAIL list\n");
        return 1;
    }
    const std::string text(static_cast<const char*>(p), size);
    SDL_free(p);
    int errors = 0;
    int runs = 0;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const char* c = line.c_str();
        char* e = nullptr;
        int v[4] = {};
        bool ok = true;
        for (int& x : v) {
            x = static_cast<int>(std::strtol(c, &e, 10));
            ok = ok && e != c;
            c = e;
        }
        if (!ok) continue;
        const int area = v[0], event = v[1], param = v[2], map = v[3];
        const std::string r = SweepOne(data, area, event, param, map, 8000, out_dir);
        ++runs;
        errors += r.rfind("ERROR", 0) == 0 ? 1 : 0;
        std::printf("SWEEP %d %d %d map %d: %s\n", area, event, param, map, r.c_str());
        std::fflush(stdout);
    }
    std::printf("SWEEP %d run(s), %d error(s)\n", runs, errors);
    return errors == 0 ? 0 : 1;
}

// SDL 가상 게임패드를 붙여 단추·스틱이 원본 키로 바뀌는지 본다.
int CommandGamepad() {
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        std::printf("GAMEPAD FAIL init: %s\n", SDL_GetError());
        return 1;
    }
    input::Keyboard keyboard;
    int failures = 0;
    {
        app::GamepadInput pad(keyboard);
        const auto pump = [&] {
            SDL_UpdateJoysticks();
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                pad.HandleEvent(e);
            }
            pad.Update();
        };
        const auto check = [&](const char* what, bool ok) {
            std::printf("  %-34s %s\n", what, ok ? "ok" : "FAIL");
            failures += ok ? 0 : 1;
        };
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "protocoss virtual pad";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        SDL_Joystick* joy = id ? SDL_OpenJoystick(id) : nullptr;
        if (!joy) {
            std::printf("GAMEPAD FAIL virtual joystick: %s\n", SDL_GetError());
            SDL_Quit();
            return 1;
        }
        pump();
        check("connected", pad.Connected());
        check("not in use before input", !pad.InUse());
        const auto button = [&](SDL_GamepadButton b, bool down) {
            SDL_SetJoystickVirtualButton(joy, b, down);
            pump();
        };
        const auto wait_hold = [&] {
            SDL_Delay(130);  // 최소 유지 시간이 지나도록
            pump();
        };
        button(SDL_GAMEPAD_BUTTON_SOUTH, true);
        check("A -> space", keyboard.Take(input::scan::kSpace));
        check("in use after input", pad.InUse());
        button(SDL_GAMEPAD_BUTTON_SOUTH, false);
        wait_hold();
        button(SDL_GAMEPAD_BUTTON_EAST, true);
        check("B -> esc", keyboard.Take(input::scan::kEsc));
        button(SDL_GAMEPAD_BUTTON_EAST, false);
        wait_hold();
        button(SDL_GAMEPAD_BUTTON_WEST, true);
        check("X -> enter", keyboard.Take(input::scan::kEnter));
        button(SDL_GAMEPAD_BUTTON_WEST, false);
        wait_hold();
        button(SDL_GAMEPAD_BUTTON_NORTH, true);
        check("Y -> nothing", keyboard.LastPressed() == input::scan::kEnter);
        button(SDL_GAMEPAD_BUTTON_NORTH, false);
        wait_hold();
        button(SDL_GAMEPAD_BUTTON_START, true);  // Start 는 앱이 설정 화면에 쓴다
        check("start -> nothing", keyboard.LastPressed() == input::scan::kEnter);
        button(SDL_GAMEPAD_BUTTON_START, false);
        wait_hold();
        button(SDL_GAMEPAD_BUTTON_BACK, true);  // Select (Android 뒤로 가기)
        check("select/back -> esc", keyboard.Take(input::scan::kEsc));
        button(SDL_GAMEPAD_BUTTON_BACK, false);
        const struct { SDL_GamepadButton b; std::uint8_t code; const char* name; } dirs[] = {
            {SDL_GAMEPAD_BUTTON_DPAD_UP, input::scan::kUp, "dpad up -> up"},
            {SDL_GAMEPAD_BUTTON_DPAD_DOWN, input::scan::kDown, "dpad down -> down"},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT, input::scan::kLeft, "dpad left -> left"},
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, input::scan::kRight, "dpad right -> right"},
        };
        for (const auto& d : dirs) {
            button(d.b, true);
            const bool down = keyboard.Down(d.code);
            button(d.b, false);
            const bool held = keyboard.Down(d.code);  // 최소 유지 시간 동안은 남는다
            wait_hold();
            check(d.name, down && held && !keyboard.Down(d.code));
        }
        const struct { SDL_GamepadAxis axis; Sint16 v; std::uint8_t code; const char* name; } sticks[] = {
            {SDL_GAMEPAD_AXIS_LEFTX, -30000, input::scan::kLeft, "stick left -> left"},
            {SDL_GAMEPAD_AXIS_LEFTX, 30000, input::scan::kRight, "stick right -> right"},
            {SDL_GAMEPAD_AXIS_LEFTY, -30000, input::scan::kUp, "stick up -> up"},
            {SDL_GAMEPAD_AXIS_LEFTY, 30000, input::scan::kDown, "stick down -> down"},
        };
        for (const auto& st : sticks) {
            SDL_SetJoystickVirtualAxis(joy, st.axis, st.v);
            pump();
            const bool down = keyboard.Down(st.code);
            SDL_SetJoystickVirtualAxis(joy, st.axis, static_cast<Sint16>(st.v / 2));  // 누름과 뗌 사이: 그대로
            pump();
            wait_hold();
            const bool kept = keyboard.Down(st.code);
            SDL_SetJoystickVirtualAxis(joy, st.axis, 0);
            pump();
            wait_hold();
            check(st.name, down && kept && !keyboard.Down(st.code));
        }
        SDL_CloseJoystick(joy);
        SDL_DetachVirtualJoystick(id);
        pump();
        check("disconnected", !pad.Connected() && !pad.InUse());
    }
    SDL_Quit();
    std::printf("GAMEPAD %s\n", failures == 0 ? "OK" : "FAIL");
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "selftest") {
        return CommandSelfTest();
    }
    if (argc >= 2 && std::string(argv[1]) == "gamepad") {
        return CommandGamepad();
    }
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s selftest | crc <game> | title <game> <out.ppm> [retraces] | title-input <game>\n", argv[0]);
        return 2;
    }
    std::string root = argv[2];
    if (!root.empty() && root.back() != '/' && root.back() != '\\') {
        root += '/';
    }
    fs::GameData data({fs::DataSource::kDirectory, root});
    const std::string cmd = argv[1];
    if (cmd == "sweep-spell" && argc >= 4) {
        return CommandSweepSpell(data, std::atoi(argv[3]), argc >= 5 ? argv[4] : "");
    }
    if (cmd == "exe-strings") {
        return CommandExeStrings(data);
    }
    if (cmd == "settings-screen" && argc >= 4) {
        return CommandSettingsScreen(data, argv[3], argc >= 5 ? std::atoi(argv[4]) : 0);
    }
    if (cmd == "summon-test" && argc >= 6) {
        return CommandSummonTest(data, std::atoi(argv[3]), std::atoi(argv[4]), std::atoi(argv[5]),
                                 argc >= 7 ? std::atoi(argv[6]) : 1, argc >= 8 ? argv[7] : "",
                                 argc >= 9 && std::string(argv[8]) == "keys");
    }
    if (cmd == "cheat-battle" && argc >= 5) {
        return CommandCheatBattle(data, std::string(argv[3]) == "start", std::atoi(argv[4]), argc >= 6 ? std::atoi(argv[5]) : -1,
                                  argc >= 7 ? argv[6] : "");
    }
    if (cmd == "sweep-battle" && argc >= 5) {
        return CommandSweepBattle(data, std::atoi(argv[3]), std::atoi(argv[4]), argc >= 6 ? argv[5] : "");
    }
    if (cmd == "sweep" && argc >= 4) {
        return CommandSweep(data, argv[3], argc >= 5 ? argv[4] : "");
    }
    if (cmd == "crc") {
        return CommandCrc(data);
    }
    if (cmd == "walk" && argc >= 5) {
        return CommandWalk(data, std::atoi(argv[3]), std::atoi(argv[4]));
    }
    if (cmd == "event" && argc >= 5) {
        return CommandEvent(data, std::atoi(argv[3]), argv[4]);
    }
    if (cmd == "exe" && argc >= 4) {  // PROTOCOS.FNT 를 C++ 로 풀어 쓴다 (Python 추출기와 대조)
        auto fnt = data.Read("PROTOCOS.FNT");
        auto exe = fnt ? formats::ExtractArchiveEntry(*fnt, "PROTOCOS.EXE") : std::nullopt;
        if (!exe || !SDL_SaveFile(argv[3], exe->data(), exe->size())) {
            std::printf("EXE FAIL\n");
            return 1;
        }
        std::printf("EXE %zu bytes\n", exe->size());
        return 0;
    }
    if (cmd == "notice" && argc >= 4) {
        return CommandNotice(data, argv[3]);
    }
    if (cmd == "saves") {
        return CommandSaves(data);
    }
    if (cmd == "menu" && argc >= 7) {
        std::string save_dir = argv[5];
        if (!save_dir.empty() && save_dir.back() != '/') save_dir += '/';
        return CommandMenu(data, std::atoi(argv[3]), argv[4], save_dir, argv[6]);
    }
    if (cmd == "music" && argc >= 5) {
        return CommandMusic(data, argv[3], argv[4], argc >= 6 ? std::atoi(argv[5]) : 30);
    }
    if (cmd == "maps") {
        return CommandMaps(data);
    }
    if (cmd == "newgame" && argc >= 4) {
        return CommandNewGame(data, argv[3], argc >= 5 ? argv[4] : nullptr);
    }
    if (cmd == "title-input") {
        return CommandTitleInput(data);
    }
    if (cmd == "title" && argc >= 4) {
        return CommandTitle(data, argv[3], argc >= 5 ? std::atoi(argv[4]) : 300);
    }
    std::fprintf(stderr, "unknown command\n");
    return 2;
}

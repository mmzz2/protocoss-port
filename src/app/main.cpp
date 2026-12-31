// 앱 진입점. SDL3 콜백 방식이라 데스크톱과 Android가 같은 흐름으로 돈다.
//
// 메인 스레드: SDL 이벤트, 가상 귀선 시계(약 70Hz), 화면 그리기
// 게임 스레드: 원본과 같은 흐름의 게임 로직 (game::GameMain). 귀선을 기다릴 때 화면을 내보낸다.
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "app/gamepad_input.h"
#include "app/settings.h"
#include "app/settings_screen.h"
#include "app/touch_overlay.h"
#include "core/audio/mixer.h"
#include "core/fs/data_locator.h"
#include "core/fs/game_data.h"
#include "core/gfx/framebuffer.h"
#include "core/input/keyboard.h"
#include "core/input/sdl_keymap.h"
#include "core/system/retrace_clock.h"
#include "core/video/vga.h"
#include "game/cheats.h"
#include "game/engine.h"
#include "game/game_main.h"

namespace {

using protocoss::gfx::kScreenHeight;
using protocoss::gfx::kScreenWidth;

// 원본 DOS 화면은 320x200을 4:3 모니터에 늘려 보여 줬다 (픽셀 비율 1:1.2).
constexpr int kLogicalWidth = 320;
constexpr int kLogicalHeight = 240;
// 한 번에 따라잡는 귀선 수 상한 (창을 끌거나 멈췄다 돌아왔을 때 몰아서 돌지 않게)
constexpr double kMaxCatchUpRetraces = 8.0;

struct App {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* screen = nullptr;

    std::unique_ptr<protocoss::fs::GameData> data;
    std::string save_dir;
    protocoss::video::Vga vga;
    protocoss::input::Keyboard keyboard;
    protocoss::audio::Mixer mixer;
    protocoss::system::RetraceClock clock;
    std::unique_ptr<protocoss::game::Engine> engine;
    std::thread game_thread;
    std::atomic<bool> game_finished{false};
    std::string game_error;

    // 게임 스레드가 내보낸 화면
    std::mutex front_mutex;
    protocoss::gfx::Framebuffer front;
    std::array<std::uint8_t, 768> front_dac{};

    std::unique_ptr<protocoss::app::TouchOverlay> touch;
    std::unique_ptr<protocoss::app::GamepadInput> gamepad;
    protocoss::app::Settings settings;
    protocoss::app::SettingsScreen settings_screen;

    Uint64 last_counter = 0;
    double retrace_accumulator = 0.0;
    bool paused = false;
};

void Present(App& app) {
    std::lock_guard<std::mutex> lock(app.front_mutex);
    if (app.vga.HiRes()) {
        app.front.Resize(protocoss::video::Vga::kHiResWidth, protocoss::video::Vga::kHiResHeight);
        std::copy_n(app.vga.HiResPixels(), app.front.Width() * app.front.Height(), app.front.Pixels());
    } else {
        app.front.Resize(kScreenWidth, kScreenHeight);
        app.vga.CaptureVisible(app.front.Pixels());
    }
    app.front_dac = app.vga.Dac();
}

void StartGame(App& app) {
    app.engine = std::make_unique<protocoss::game::Engine>(*app.data, app.vga, app.keyboard, app.mixer, app.clock);
    app.engine->SetCheats(app.settings.cheats);
    app.clock.SetPresenter([&app] { Present(app); });
    app.game_thread = std::thread([&app] {
        try {
            protocoss::game::GameMain(*app.engine, app.save_dir);
        } catch (const protocoss::system::QuitRequested&) {
            // 정상 종료
        } catch (const std::exception& e) {
            app.game_error = e.what();
            SDL_Log("game: %s", e.what());
        }
        app.game_finished = true;
    });
}

void Render(App& app) {
    void* pixels = nullptr;
    int pitch = 0;
    {
        // 화면 크기가 바뀌면 (엔딩의 640x480) 텍스처를 다시 만든다. 둘 다 4:3 이라 표시 영역은 같다.
        std::lock_guard<std::mutex> lock(app.front_mutex);
        float tw = 0, th = 0;
        SDL_GetTextureSize(app.screen, &tw, &th);
        if (static_cast<int>(tw) != app.front.Width() || static_cast<int>(th) != app.front.Height()) {
            SDL_DestroyTexture(app.screen);
            app.screen = SDL_CreateTexture(app.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                           app.front.Width(), app.front.Height());
            SDL_SetTextureScaleMode(app.screen, SDL_SCALEMODE_NEAREST);
        }
    }
    if (app.screen && SDL_LockTexture(app.screen, nullptr, &pixels, &pitch)) {
        std::lock_guard<std::mutex> lock(app.front_mutex);
        protocoss::gfx::Palette palette;
        palette.LoadVga6(app.front_dac.data());
        app.front.ConvertToXrgb8888(palette, pixels, pitch);
        SDL_UnlockTexture(app.screen);
    }
    SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
    SDL_RenderClear(app.renderer);
    SDL_RenderTexture(app.renderer, app.screen, nullptr, nullptr);
    if (app.touch && !(app.gamepad && app.gamepad->InUse())) {
        // 터치 조작은 창 좌표로 (양옆 여백까지) 그린다. 게임패드로 조작하는 동안은 감춘다.
        SDL_SetRenderLogicalPresentation(app.renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        app.touch->Render(app.renderer);
        SDL_SetRenderLogicalPresentation(app.renderer, kLogicalWidth, kLogicalHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    }
    app.settings_screen.Render(app.renderer);
    SDL_RenderPresent(app.renderer);
}

void ResetClock(App& app) {
    app.last_counter = SDL_GetPerformanceCounter();
    app.retrace_accumulator = 0.0;
}

void ReleaseInputs(App& app) {
    app.keyboard.ReleaseAll();
    if (app.touch) {
        app.touch->ReleaseAll();
    }
    if (app.gamepad) {
        app.gamepad->ReleaseAll();
    }
}

void SetPaused(App& app, bool paused) {
    app.paused = paused;
    app.mixer.SetPaused(paused || app.settings_screen.IsOpen());
    ReleaseInputs(app);
    ResetClock(app);
}

// 설정 화면의 값을 바로 쓴다 (치트는 게임 스레드가 다음에 읽을 때부터)
void ApplySettings(App& app, const protocoss::app::Settings& values) {
    app.settings = values;
    if (app.touch) {
        app.touch->SetMode(static_cast<protocoss::app::TouchMode>(values.touch_mode));
    }
    if (app.engine) {
        app.engine->SetCheats(values.cheats);
    }
}

// 포트 설정 화면을 연다. 열려 있는 동안 게임 시계와 소리를 멈춘다.
void OpenSettings(App& app) {
    if (!app.settings_screen.Available() || app.settings_screen.IsOpen()) {
        return;
    }
    ReleaseInputs(app);
    app.settings_screen.Open(app.settings, app.engine && app.engine->OrbGiftPending());
    app.mixer.SetPaused(true);
}

void CloseSettings(App& app) {
    app.settings_screen.Close();
    ApplySettings(app, app.settings_screen.Values());
    if (app.engine && app.settings_screen.GiftRequested()) {
        app.engine->RequestOrbGift();
    }
    app.settings.Save(app.save_dir);
    ReleaseInputs(app);
    app.mixer.SetPaused(app.paused);
    ResetClock(app);
}

bool IsInputEvent(Uint32 type) {
    switch (type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            return true;
        default:
            return false;
    }
}

}  // namespace

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    SDL_SetAppMetadata("Protocoss", PROTOCOSS_VERSION, "protocoss-port");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  // 뒤로 가기는 앱을 닫지 않고 Esc 로 보낸다

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_Log("protocoss %s (%s edition), SDL %d.%d.%d", PROTOCOSS_VERSION, PROTOCOSS_EDITION,
            SDL_VERSIONNUM_MAJOR(SDL_GetVersion()), SDL_VERSIONNUM_MINOR(SDL_GetVersion()),
            SDL_VERSIONNUM_MICRO(SDL_GetVersion()));

    auto* app = new App;
    *appstate = app;

    const auto location = protocoss::fs::LocateGameData(argc, argv);
    SDL_Log("data: source=%s root=%s", protocoss::fs::ToString(location.source), location.root.c_str());
    app->data = std::make_unique<protocoss::fs::GameData>(location);

    // 세이브: --saves <폴더> 가 있으면 그곳, 없으면 SDL 의 앱 전용 쓰기 폴더 (Android 는 앱 내부 저장소)
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--saves") {
            app->save_dir = argv[i + 1];
            if (!app->save_dir.empty() && app->save_dir.back() != '/' && app->save_dir.back() != '\\') {
                app->save_dir += '/';
            }
        }
    }
    if (app->save_dir.empty()) {
        if (char* pref = SDL_GetPrefPath("protocoss-port", "protocoss")) {
            app->save_dir = pref;
            SDL_free(pref);
        }
    }

#if defined(SDL_PLATFORM_ANDROID)
    const SDL_WindowFlags window_flags = SDL_WINDOW_FULLSCREEN;
    const int window_w = 0;
    const int window_h = 0;
#else
    const SDL_WindowFlags window_flags = SDL_WINDOW_RESIZABLE;
    const int window_w = kLogicalWidth * 3;
    const int window_h = kLogicalHeight * 3;
#endif
    if (!SDL_CreateWindowAndRenderer("Protocoss", window_w, window_h, window_flags, &app->window,
                                     &app->renderer)) {
        SDL_Log("SDL_CreateWindowAndRenderer failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_SetRenderVSync(app->renderer, 1);
    SDL_SetRenderLogicalPresentation(app->renderer, kLogicalWidth, kLogicalHeight,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    app->screen = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                    kScreenWidth, kScreenHeight);
    if (!app->screen) {
        SDL_Log("SDL_CreateTexture failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_SetTextureScaleMode(app->screen, SDL_SCALEMODE_NEAREST);

    app->settings = protocoss::app::Settings::Load(app->save_dir);
    app->touch = std::make_unique<protocoss::app::TouchOverlay>(app->keyboard);
    app->touch->SetMode(static_cast<protocoss::app::TouchMode>(app->settings.touch_mode));
#if defined(SDL_PLATFORM_ANDROID)
    app->touch->SetActive(true);  // 휴대 기기는 처음부터 보인다. 데스크톱은 손가락이 닿으면 보인다.
#endif
    app->gamepad = std::make_unique<protocoss::app::GamepadInput>(app->keyboard);
    if (app->data->Valid()) {
        // 설정 화면의 글자는 원본 글꼴로 그린다 (게임 데이터가 있어야 화면을 연다)
        auto hangul = app->data->Read("HANGUL.FNT");
        auto english = app->data->Read("ENGLISH.FNT");
        if (hangul && english) {
            app->settings_screen.SetFont(protocoss::formats::Font::Load(std::move(*hangul), std::move(*english)));
        }
    }

    app->mixer.Open();
    if (app->data->Valid()) {
        StartGame(*app);
    } else {
        // 공개판의 데이터 가져오기 화면은 9단계에서 만든다. 그때까지는 검은 화면.
        SDL_Log("data: original game data not found; see docs/BUILD.md");
    }
    ResetClock(*app);
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto& app = *static_cast<App*>(appstate);
    // 설정 화면이 열려 있으면 입력은 그쪽으로만 간다
    if (app.settings_screen.IsOpen() && IsInputEvent(event->type)) {
        if (app.settings_screen.HandleEvent(app.renderer, *event)) {
            ApplySettings(app, app.settings_screen.Values());
        }
        if (!app.settings_screen.IsOpen()) {
            CloseSettings(app);
        }
        return SDL_APP_CONTINUE;
    }
    if ((event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_F1 && !event->key.repeat) ||
        (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event->gbutton.button == SDL_GAMEPAD_BUTTON_START)) {
        OpenSettings(app);
        return SDL_APP_CONTINUE;
    }
    switch (event->type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_TERMINATING:
            return SDL_APP_SUCCESS;
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            SetPaused(app, true);
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            SetPaused(app, false);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            app.keyboard.ReleaseAll();
            if (app.touch) {
                app.touch->ReleaseAll();
            }
            if (app.gamepad) {
                app.gamepad->ReleaseAll();
            }
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (app.gamepad) {
                const bool was = app.gamepad->InUse();
                app.gamepad->HandleEvent(*event);
                if (!was && app.gamepad->InUse() && app.touch) {
                    app.touch->ReleaseAll();  // 터치 조작을 감추므로 눌린 손가락도 뗀다
                }
            }
            break;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (app.gamepad && event->type == SDL_EVENT_FINGER_DOWN) {
                app.gamepad->StopUsing();  // 화면을 만지면 터치 조작을 다시 보인다
            }
            if (app.touch && app.touch->HandleEvent(app.renderer, *event)) {
                if (app.settings_screen.Available()) {
                    OpenSettings(app);
                } else {
                    // 글꼴이 없으면 (게임 데이터 없음) 예전처럼 표시 방식만 돌린다
                    app.touch->SetMode(static_cast<protocoss::app::TouchMode>((static_cast<int>(app.touch->Mode()) + 1) % 3));
                    app.settings.touch_mode = static_cast<int>(app.touch->Mode());
                    app.settings.Save(app.save_dir);
                }
            }
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const std::uint8_t code = protocoss::input::ToDosScancode(event->key.scancode);
            if (code != 0) {
                if (event->type == SDL_EVENT_KEY_DOWN) {
                    app.keyboard.Press(code);
                } else {
                    app.keyboard.Release(code);
                }
            }
            break;
        }
        default:
            break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto& app = *static_cast<App*>(appstate);
    if (app.game_finished && !app.game_error.empty()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Protocoss", app.game_error.c_str(), app.window);
        return SDL_APP_FAILURE;
    }
    if (app.game_finished) {
        return SDL_APP_SUCCESS;  // 타이틀에서 Esc (뒤로 가기): 앱을 끝낸다
    }
    if (app.paused) {
        SDL_Delay(50);
        return SDL_APP_CONTINUE;
    }

    if (app.settings_screen.IsOpen()) {
        // 설정 화면: 게임 시계를 멈추고 화면만 그린다
        ResetClock(app);
        Render(app);
        return SDL_APP_CONTINUE;
    }

    // 게임 메뉴의 치트 칸에서 바꾼 값을 설정 파일에 남긴다
    if (app.engine && app.engine->Cheats() != app.settings.cheats) {
        app.settings.cheats = app.engine->Cheats();
        app.settings.Save(app.save_dir);
    }

    // 치트 "게임 속도 2배"는 귀선 시계를 두 배로 돌린다 (게임 로직, 음악 박자가 함께 빨라진다)
    const double speed = app.engine && app.engine->CheatOn(protocoss::game::Cheat::kFast) ? 2.0 : 1.0;
    const Uint64 now = SDL_GetPerformanceCounter();
    app.retrace_accumulator += static_cast<double>(now - app.last_counter) /
                               static_cast<double>(SDL_GetPerformanceFrequency()) *
                               protocoss::system::kVgaRefreshHz * speed;
    app.last_counter = now;
    if (app.retrace_accumulator > kMaxCatchUpRetraces * speed) {
        app.retrace_accumulator = kMaxCatchUpRetraces * speed;
    }
    const auto retraces = static_cast<std::uint64_t>(app.retrace_accumulator);
    app.retrace_accumulator -= static_cast<double>(retraces);
    app.clock.Advance(retraces);

    if (app.gamepad) {
        app.gamepad->Update();
    }
    Render(app);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult /*result*/) {
    auto* app = static_cast<App*>(appstate);
    if (!app) {
        return;
    }
    app->clock.RequestQuit();
    if (app->game_thread.joinable()) {
        app->game_thread.join();
    }
    app->mixer.Close();
    app->gamepad.reset();
    SDL_DestroyTexture(app->screen);
    SDL_DestroyRenderer(app->renderer);
    SDL_DestroyWindow(app->window);
    delete app;
}

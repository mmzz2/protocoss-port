// 앱 진입점. SDL3 콜백 방식을 써서 데스크톱과 Android가 같은 흐름으로 돈다.
//
// 0단계: 창(또는 전체 화면)을 열고 320x200 화면을 4:3 비율로 레터박스해 그린다. 아직 게임 로직은 없다.
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "core/fs/data_locator.h"
#include "core/gfx/framebuffer.h"

namespace {

using protocoss::gfx::kScreenHeight;
using protocoss::gfx::kScreenWidth;

// 원본 DOS 화면은 320x200을 4:3 모니터에 늘려 보여 줬다 (픽셀 비율 1:1.2).
constexpr int kLogicalWidth = 320;
constexpr int kLogicalHeight = 240;

// 로직 갱신 주기. 원본 타이머 주기를 확인하기 전까지 쓰는 임시 값이다 (docs/01-game-analysis.md 6절).
constexpr double kTickHz = 70.0;
constexpr int kMaxTicksPerFrame = 8;

struct App {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* screen = nullptr;
    protocoss::gfx::Framebuffer framebuffer;
    protocoss::gfx::Palette palette;
    protocoss::fs::DataLocation data;
    Uint64 last_counter = 0;
    double tick_accumulator = 0.0;
    bool paused = false;
};

void Tick(App& app) {
    // 1단계부터 게임 상태 갱신이 들어간다.
    app.framebuffer.Clear(0);
}

void Render(App& app) {
    void* pixels = nullptr;
    int pitch = 0;
    if (SDL_LockTexture(app.screen, nullptr, &pixels, &pitch)) {
        app.framebuffer.ConvertToXrgb8888(app.palette, pixels, pitch);
        SDL_UnlockTexture(app.screen);
    }
    SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
    SDL_RenderClear(app.renderer);
    SDL_RenderTexture(app.renderer, app.screen, nullptr, nullptr);
    SDL_RenderPresent(app.renderer);
}

void ResetClock(App& app) {
    app.last_counter = SDL_GetPerformanceCounter();
    app.tick_accumulator = 0.0;
}

}  // namespace

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    SDL_SetAppMetadata("Protocoss", PROTOCOSS_VERSION, "protocoss-port");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_Log("protocoss %s (%s edition), SDL %d.%d.%d", PROTOCOSS_VERSION, PROTOCOSS_EDITION,
            SDL_VERSIONNUM_MAJOR(SDL_GetVersion()), SDL_VERSIONNUM_MINOR(SDL_GetVersion()),
            SDL_VERSIONNUM_MICRO(SDL_GetVersion()));

    auto* app = new App;
    *appstate = app;

    app->data = protocoss::fs::LocateGameData(argc, argv);
    SDL_Log("data: source=%s root=%s", protocoss::fs::ToString(app->data.source),
            app->data.root.c_str());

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

    app->screen = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_XRGB8888,
                                    SDL_TEXTUREACCESS_STREAMING, kScreenWidth, kScreenHeight);
    if (!app->screen) {
        SDL_Log("SDL_CreateTexture failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_SetTextureScaleMode(app->screen, SDL_SCALEMODE_NEAREST);

    ResetClock(*app);
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto& app = *static_cast<App*>(appstate);
    switch (event->type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_TERMINATING:
            return SDL_APP_SUCCESS;
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            app.paused = true;
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            app.paused = false;
            ResetClock(app);
            break;
        default:
            break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto& app = *static_cast<App*>(appstate);
    if (app.paused) {
        SDL_Delay(50);
        return SDL_APP_CONTINUE;
    }

    const Uint64 now = SDL_GetPerformanceCounter();
    app.tick_accumulator += static_cast<double>(now - app.last_counter) /
                            static_cast<double>(SDL_GetPerformanceFrequency());
    app.last_counter = now;

    const double tick_seconds = 1.0 / kTickHz;
    int ticks = 0;
    while (app.tick_accumulator >= tick_seconds && ticks < kMaxTicksPerFrame) {
        Tick(app);
        app.tick_accumulator -= tick_seconds;
        ++ticks;
    }
    if (ticks == kMaxTicksPerFrame) {
        app.tick_accumulator = 0.0;  // 너무 밀렸으면 따라잡지 않고 버린다.
    }

    Render(app);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult /*result*/) {
    auto* app = static_cast<App*>(appstate);
    if (!app) {
        return;
    }
    SDL_DestroyTexture(app->screen);
    SDL_DestroyRenderer(app->renderer);
    SDL_DestroyWindow(app->window);
    delete app;
}

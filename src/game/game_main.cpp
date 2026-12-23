#include "game/game_main.h"

#include <SDL3/SDL.h>

#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/scenes/title.h"
#include "game/script_vm.h"

namespace protocoss::game {

namespace {

// NEW START (원본 main 0x000103C4 의 해당 부분)
void NewGame(Engine& engine) {
    // 64단계에 걸쳐 BIOS 틱마다 한 단계씩 어두워진다.
    for (int step = 64; step >= 0; --step) {
        engine.SetDacFraction(step, 64);
        engine.Delay(1);
    }
    // 원본은 여기서 PROLOGUE.EXE 를 실행한다 (8단계에서 옮긴다). 프롤로그가 화면을 덮어쓰므로
    // 포트는 대신 VRAM 을 비워, 이어지는 페이드에서 타이틀이 다시 비치지 않게 한다.
    SDL_Log("new game: prologue is not implemented yet, skipped");
    engine.Vga().ClearVram();
    engine.faded_in = true;  // 원본도 여기서 0x00071660 을 1 로 둔다

    auto state = GameState::Parse(engine.ReadOrThrow(".\\DATA\\start.dat"));
    if (!state) {
        throw EngineError("broken START.DAT");
    }
    Field field(engine);
    ScriptVm vm(engine, field, *state);
    field.SetScript(&vm);
    field.SetState(&*state);
    engine.Clock().SetTickHook([&field] { field.OnTimerTick(); });
    struct ClearHook {
        Engine& e;
        ~ClearHook() { e.Clock().SetTickHook(nullptr); }
    } clear_hook{engine};

    vm.LoadArea(0);
    state->Var(0) = 0;
    vm.Run(0);

    // 메인 루프 (0x00013148). 원본은 여기서 끝나지 않는다. 메뉴(5단계)가 생기기 전까지는
    // Esc 를 누르면 (원본에 없는 동작으로) 타이틀로 돌아간다.
    SDL_Log("field: area %d map %d (Esc returns to title until the menu is ported)", field.Area(),
            field.MapIndex());
    while (!engine.Keyboard().Take(input::scan::kEsc)) {
        field.Frame();
    }
}

}  // namespace

void GameMain(Engine& engine) {
    engine.Init();
    while (true) {
        const TitleChoice choice = RunTitle(engine);
        if (choice == TitleChoice::kNewStart) {
            NewGame(engine);
        } else {
            // 원본은 불러오기 메뉴(0x0001D0A4)로 간다. 5단계에서 옮긴다.
            SDL_Log("title: continue is not implemented yet, back to title");
        }
    }
}

}  // namespace protocoss::game

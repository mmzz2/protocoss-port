#include "game/game_main.h"

#include <SDL3/SDL.h>

#include <optional>

#include "game/battle.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/menu.h"
#include "game/save_store.h"
#include "game/scenes/prologue.h"
#include "game/scenes/title.h"
#include "game/script_vm.h"

namespace protocoss::game {

namespace {

// 세이브에서 읽은 음량 단계 (변수 298, 299) 를 적용한다 (0x0001BB74 의 끝)
void ApplySavedVolume(Engine& engine, const GameState& state) {
    engine.volume_level[0] = static_cast<std::uint16_t>(state.Var(298) > 6 ? 6 : state.Var(298));
    engine.volume_level[1] = static_cast<std::uint16_t>(state.Var(299) > 6 ? 6 : state.Var(299));
    engine.ApplyVolumeLevels();
    engine.SetMusicVolume(engine.music_volume);
}

// 필드에 들어가 메인 루프를 돈다 (0x00013148). 메뉴의 끝내기로 QuitToTitle 이 나오면 돌아간다.
void Play(Engine& engine, const SaveStore& store, GameState& state, bool loaded) {
    Field field(engine);
    ScriptVm vm(engine, field, state);
    field.SetScript(&vm);
    field.SetState(&state);
    Menu menu(engine, field, state, store);
    field.SetMenu([&] {
        const int event = menu.Run();
        if (event != -1) {
            vm.Run(static_cast<std::uint16_t>(event));  // 0x00025304
        }
    });
    Battle battle(engine, field, state);
    const auto fight = [&](int group, int flag) {  // 0x000122B0
        field.BeforeBattle();
        battle.Run(group, flag);
        field.AfterBattle(flag);
    };
    field.SetBattle(fight);
    vm.SetShops({[&](int number, int kind) { menu.Shop(number, kind); },
                 [&](int number) { menu.MagicShop(number); },
                 [&](int number) { return menu.Inn(number); },
                 fight});
    engine.Clock().SetTickHook([&field, &battle] {
        field.OnTimerTick();
        battle.Tick();  // 0x0006155D (필드 타이머 인터럽트 끝)
    });
    struct ClearHook {
        Engine& e;
        ~ClearHook() { e.Clock().SetTickHook(nullptr); }
    } clear_hook{engine};

    if (loaded) {
        // CONTINUE (0x000103C4): 지역을 읽고 세이브의 자리로 들어간다
        vm.LoadArea(static_cast<int>(state.Area()));
        FieldEntry entry;
        entry.map = static_cast<int>(state.MapIndex());
        entry.scroll_x = static_cast<int>(state.ScrollX());
        entry.scroll_y = static_cast<int>(state.ScrollY());
        entry.player_x = static_cast<int>(state.PlayerX());
        entry.player_y = static_cast<int>(state.PlayerY());
        entry.frame = state.Mem8(0x7E1FC);
        entry.layer = state.Mem8(0x7E1FB);
        entry.music = state.Var(4);  // 0x0007E2A8
        field.Enter(entry);
    } else {
        vm.LoadArea(0);
        state.Var(0) = 0;
        vm.Run(0);
    }
    SDL_Log("field: area %d map %d", field.Area(), field.MapIndex());
    while (true) {
        field.Frame();
    }
}

// NEW START (원본 main 0x000103C4 의 해당 부분)
void NewGame(Engine& engine, const SaveStore& store) {
    // 64단계에 걸쳐 BIOS 틱마다 한 단계씩 어두워진다.
    for (int step = 64; step >= 0; --step) {
        engine.SetDacFraction(step, 64);
        engine.Delay(1);
    }
    // 원본은 여기서 PROLOGUE.EXE 를 실행한다 (0x000104DF). 끝나면 VRAM 을 비워 다음 페이드에 남지 않게 한다.
    RunPrologue(engine);
    engine.Vga().ClearVram();
    engine.faded_in = true;  // 원본도 여기서 0x00071660 을 1 로 둔다

    auto state = GameState::Parse(engine.ReadOrThrow(".\\DATA\\start.dat"));
    if (!state) {
        throw EngineError("broken START.DAT");
    }
    ApplySavedVolume(engine, *state);
    Play(engine, store, *state, false);
}

// CONTINUE: 세이브 칸 화면 (0x0001D0A4(1)). 취소하면 false.
bool Continue(Engine& engine, const SaveStore& store) {
    const int slot = SaveSlotScreen(engine, store, true, {});
    if (slot < 0) {
        return false;
    }
    auto file = store.Read(slot);
    auto state = file ? GameState::Parse(std::move(*file)) : std::nullopt;
    if (!state) {
        SDL_Log("continue: save %d is broken", slot);
        return false;
    }
    ApplySavedVolume(engine, *state);
    Play(engine, store, *state, true);
    return true;
}

}  // namespace

void GameMain(Engine& engine, const std::string& save_dir) {
    engine.Init();
    const SaveStore store(save_dir, &engine.Data());
    SDL_Log("saves: %s", save_dir.empty() ? "(none, read only)" : save_dir.c_str());
    while (true) {
        // 원본은 메뉴의 끝내기와 게임 오버에서 DOS 로 나가 음악도 함께 끝난다. 포트는 타이틀로 돌아오므로
        // 남은 곡(필드, 게임 오버)을 여기서 멈추고 메뉴가 줄인 음량을 되돌린다. 타이틀에는 음악이 없다.
        engine.StopMusic();
        engine.SetMusicVolume(engine.music_volume);
        try {
            const TitleChoice choice = RunTitle(engine);
            if (choice == TitleChoice::kQuit) {
                SDL_Log("title: quit");
                return;
            }
            if (choice == TitleChoice::kNewStart) {
                NewGame(engine, store);
            } else {
                Continue(engine, store);
            }
        } catch (const QuitToTitle&) {
            SDL_Log("menu: quit, back to title");
        } catch (const GameOver&) {
            SDL_Log("battle: game over, back to title");
        }
    }
}

}  // namespace protocoss::game

#include "game/game_main.h"

#include <SDL3/SDL.h>

#include "game/engine.h"
#include "game/scenes/title.h"

namespace protocoss::game {

void GameMain(Engine& engine) {
    engine.Init();
    while (true) {
        const TitleChoice choice = RunTitle(engine);
        // 원본은 NEW START 면 프롤로그 후 START.DAT 로, CONTINUE 면 불러오기 메뉴로 간다.
        // 아직 옮기지 않았으므로 타이틀로 돌아간다.
        SDL_Log("title: %s (not implemented yet, back to title)",
                choice == TitleChoice::kNewStart ? "new start" : "continue");
    }
}

}  // namespace protocoss::game

// 게임 스레드의 진입점 (원본 main 0x000103C4 에 해당).
#pragma once

namespace protocoss::game {

class Engine;

// 게임 흐름을 돈다. 끝내려면 RetraceClock::RequestQuit() 로 QuitRequested 를 던지게 한다.
void GameMain(Engine& engine);

}  // namespace protocoss::game

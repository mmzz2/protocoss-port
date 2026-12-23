// 게임 스레드의 진입점 (원본 main 0x000103C4 에 해당).
#pragma once

#include <string>

namespace protocoss::game {

class Engine;

// 게임 흐름을 돈다. 끝내려면 RetraceClock::RequestQuit() 로 QuitRequested 를 던지게 한다.
// save_dir: 세이브를 쓸 폴더 (끝에 '/', 비어 있으면 쓰지 않는다)
void GameMain(Engine& engine, const std::string& save_dir);

}  // namespace protocoss::game

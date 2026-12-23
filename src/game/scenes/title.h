// 타이틀 화면 (PROTOCOS.EXE 0x0001D674). NEW START 면 0, CONTINUE 면 1 을 돌려준다.
#pragma once

namespace protocoss::game {

class Engine;

enum class TitleChoice { kNewStart = 0, kContinue = 1 };

TitleChoice RunTitle(Engine& engine);

}  // namespace protocoss::game

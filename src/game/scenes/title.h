// 타이틀 화면 (PROTOCOS.EXE 0x0001D674). NEW START 면 0, CONTINUE 면 1 을 돌려준다.
// 포트는 Esc(Android 뒤로 가기)로 앱을 끝내는 kQuit 을 더한다 (원본 타이틀은 Esc 를 쓰지 않는다).
#pragma once

namespace protocoss::game {

class Engine;

enum class TitleChoice { kNewStart = 0, kContinue = 1, kQuit = 2 };

TitleChoice RunTitle(Engine& engine);

}  // namespace protocoss::game

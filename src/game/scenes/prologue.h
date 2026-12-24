// 프롤로그 (원본은 별도 실행 파일 PROLOGUE.EXE, main 0x000116D8). NEW START 에서 본 게임이 실행한다.
//
// 1. 파노라마 (GRP/PRO0.DAT) 가 오른쪽으로 흐르며 글자 화면 (GRP/TXT.VIS) 세 장이 끼어든다. 음악 S0000.
// 2. 장면 PRO1~PRO6.VIS 를 차례로 보인다 (페이드, 정해진 대기, 짧은 애니메이션).
// 3. 음악을 줄여 끈다.
// 주소는 PROLOGUE.EXE 를 평면화한 이미지 (기준 0x10000) 의 것이다. 형식은 docs/formats/cutscene.md.
#pragma once

namespace protocoss::game {

class Engine;

void RunPrologue(Engine& engine);

}  // namespace protocoss::game

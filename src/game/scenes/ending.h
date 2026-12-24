// 엔딩 (원본은 별도 실행 파일 ENDING.EXE, main 0x00011080). 본 게임은 스크립트 명령 0x07 에서 실행한 뒤 끝난다.
//
// SVGA 640x480 256색 화면에서
// 1. 동영상 GRP/END.MOV 를 음악 END.MFA (되풀이하지 않는다) 와 함께 튼다.
// 2. 음악 S0030 을 깔고 #0·#1·#2·#3·#5.VIS 를 사다리꼴로 기울여 왼쪽에 보이며, 오른쪽에서 제작진 글자가 올라간다.
//    글자가 다 올라가면 끝난다.
// 주소는 ENDING.EXE 를 평면화한 이미지 (기준 0x10000) 의 것이다. 형식은 docs/formats/cutscene.md.
#pragma once

namespace protocoss::game {

class Engine;

void RunEnding(Engine& engine);

}  // namespace protocoss::game

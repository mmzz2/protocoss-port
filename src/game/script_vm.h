// G&M 이벤트 스크립트 인터프리터 (PROTOCOS.EXE 0x00025304).
//
// 지역마다 스크립트 파일 하나(.\DATA\AREAnn.G&M)가 있고, 이벤트 번호(변수 0번)로 시작 위치를 고른다.
// 변수 1번은 이벤트 인자다. 명령 목록은 docs/formats/script.md.
// 아직 옮기지 않은 명령은 피연산자만 건너뛰고 로그를 남긴다.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <vector>

#include "core/formats/script.h"

namespace protocoss::game {

class Engine;
class Field;
class GameState;

// 0x00012688: 소환수 kind 를 레벨 level 로 얻는다 (SB_PARA.LST)
void GainSummon(Engine& e, GameState& state, int kind, int level);

class ScriptVm {
public:
    ScriptVm(Engine& engine, Field& field, GameState& state) : e_(engine), field_(field), state_(state) {}

    // 지역을 연다: 맵 색인과 스크립트 (0x0001E9B0, 0x00025AA8)
    void LoadArea(int area);

    // 변수 0번의 이벤트를 인자 param 으로 실행한다. 이벤트가 지역을 바꾸면(명령 0x01) 이어서 실행한다.
    void Run(std::uint16_t param);

    int Area() const { return area_; }

    // 상점 명령이 부르는 화면 (메뉴가 맡는다)
    struct Shops {
        std::function<void(int number, int kind)> shop;  // 0x10 (0x00029A1C)
        std::function<void(int number)> magic_shop;      // 0x0B (0x0002AA0C)
        std::function<bool(int number)> inn;             // 0x0C (0x0002B3CC): 잤으면 true
        std::function<void(int group, int flag)> battle; // 0x06 (0x000122B0)
    };
    void SetShops(Shops shops) { shops_ = std::move(shops); }

private:
    bool Step();  // 명령 하나. 스크립트가 끝나면 false
    std::uint16_t Word();
    std::uint16_t Value(std::uint16_t operand);  // 0x8000 이면 변수
    void SkipString();
    void Unimplemented(std::uint8_t op, const char* name);
    void JoinParty(int n);   // 0x0D
    void LeaveParty(int n);  // 0x13
    void CheckOrbs();        // 0x04
    void CheckK();           // 0x05
    bool AfterInn();         // 0x0C 에서 잠을 잔 뒤 (0x00025EC0)

    Engine& e_;
    Field& field_;
    GameState& state_;
    int area_ = -1;
    std::optional<formats::Script> script_;
    std::size_t ip_ = 0;
    std::vector<std::uint16_t> stack_;  // 0x0007E4F8
    bool change_pending_ = false;       // 0x000715B4
    int next_area_ = 0;
    std::set<std::uint8_t> reported_;
    Shops shops_;
};

}  // namespace protocoss::game

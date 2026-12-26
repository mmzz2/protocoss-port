// 필드: 지역·맵을 불러오고, 주인공과 인물을 움직이고, 화면을 그린다.
//
// 원본 필드 코드(PROTOCOS.EXE 0x0001DC00~0x00027200 부근)를 거의 그대로 옮겼다. 원본 전역 변수는
// 이름 있는 멤버로 바꾸고, 원래 주소를 주석에 남긴다. 좌표 단위:
//   칸(tile)   = 8픽셀. 맵 칸 좌표.
//   화면 좌표  = 가상 화면 좌표 (보이는 영역 원점 = (16, 16)).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/formats/image_bank.h"
#include "core/formats/map.h"

namespace protocoss::game {

class Engine;
class GameState;
class ScriptVm;

// enter_field / move_to_map 의 인자 (스크립트 명령 0x16, 0x02)
struct FieldEntry {
    int map = 0;
    int scroll_x = 0;   // 칸
    int scroll_y = 0;
    int player_x = 0;   // 화면 좌표 (0x0007E1E4)
    int player_y = 0;   // 0x0007E1E8
    int frame = 0;      // 0x0007E1FC: 걷기 프레임 (0~3 위, 4~7 오른쪽, 8~11 아래, 12~15 왼쪽)
    int layer = 0;      // 0x0007E1FB: 높이 층 (0~2)
    int music = 0;      // 0x0007E2A8: 배경 음악 번호 (S%04d.MFA)
};

// 맵 레코드의 인물 (0x36바이트, 0x0007157C)
struct Person {
    int sprite = 0;                 // +0x00 PEOPLE 번호
    int px = 0, py = 0;             // +0x04, +0x08 맵 픽셀 위치
    int drawn_x = 0, drawn_y = 0;   // +0x0C, +0x10 지난번에 그린 화면 위치 (배경 복원용)
    int tx = 0, ty = 0;             // +0x14, +0x18 목표 칸
    int min_x = 0, min_y = 0;       // +0x1C, +0x20 배회 범위
    int max_x = 0, max_y = 0;       // +0x24, +0x28
    int event = -1;                 // +0x2C 말을 걸면 실행할 스크립트 인자 (-1 = 없음)
    int dir = 0;                    // +0x30 방향 (1 위, 2 오른쪽, 4 아래, 8 왼쪽)
    int frame = 0;                  // +0x31 걷기 프레임
    int move = 0;                   // +0x32 0 = 서 있음, 1 = 제자리 걸음, 2 = 배회
    int speed = 0;                  // +0x33 픽셀/프레임
    int busy = 0;                   // +0x34 1 = 말하는 중, 2 = 주인공을 향해 섰음
    int layer = 0;                  // +0x35 높이 층
};

class Field {
public:
    explicit Field(Engine& engine);

    void SetScript(ScriptVm* vm) { vm_ = vm; }
    void SetState(GameState* state);

    // ---- 불러오기 ----
    void LoadArea(int area);                     // 0x0001E9B0 의 맵 부분 (MDA, SDA)
    void LoadMap(int map);                        // 0x0001E1BC + 인물 스프라이트 0x000235E4

    // ---- 진입 ----
    void Enter(const FieldEntry& entry);          // 0x0001F188 (스크립트 0x16)
    void MoveTo(const FieldEntry& entry);         // 0x0001EE50 (스크립트 0x02)
    // 전투 앞뒤 (0x000122B0). flag 는 스크립트 0x06 의 두 번째 피연산자: 0 이면 필드를 다시 그리며 밝아진다.
    void BeforeBattle();
    void AfterBattle(int flag);
    // 전투를 여는 함수 (무작위 전투가 부른다)
    void SetBattle(std::function<void(int group, int flag)> battle) { battle_ = std::move(battle); }
    void ShowLocationName(const std::string& johab);  // 0x0001EB30

    // ---- 스크립트 연출 (field_cutscene.cpp) ----
    void PlayVis(const std::string& name, int frame_ticks, int music, bool restore);  // 0x000134B8 (스크립트 0x1A)
    void Panorama();                                                                 // 0x00013994 (스크립트 0x1B)

    // ---- 자동 연출 (field_autoanim.cpp, 스크립트 0x00) ----
    void AutoAnimation(int index, bool fade, int music);

    // ---- 장면 효과 (field_events.cpp) ----
    void GainNotice(int index, int amount, int kind);  // 0x00012924 (스크립트 0x11)
    void SwapTilesAround();                             // 0x00012720 (스크립트 0x0F)
    void Door(int keep_blocked);                        // 0x00011CDC (스크립트 0x0A)

    // ---- 대화창 (field_dialogue.cpp) ----
    void Say(const std::string& johab);   // 0x0001F8B0 (스크립트 0x03)
    void OpenTextBox();                    // 0x000133E0 (스크립트 0x19)
    void CloseTextBox();                   // 0x000132A4 (스크립트 0x18)

    // ---- 메인 루프 한 바퀴 (0x00013148) ----
    void Frame();
    // 엔터를 눌렀을 때 부르는 메뉴 (game_main 이 넣는다, 0x00018DCC)
    void SetMenu(std::function<void()> menu) { menu_ = std::move(menu); }

    // ---- 메뉴가 쓰는 것 (menu*.cpp) ----
    // 세이브 직전에 필드 전역값을 상태에 넣는다 (0x0001C57C 가 전역에서 바로 쓰는 칸들)
    void StoreToState();
    int Speed() const { return speed_; }          // 0x0007E510
    void SetSpeed(int speed) { speed_ = speed; }
    void SetActive(bool on) { active_ = on; }     // 0x0007FD4C
    // 타이머가 4틱마다 세우는 플래그 (0x0007E044). 메뉴의 인물 걸음 그림이 쓴다.
    bool TakeTileTick();
    bool Blink() const { return blink_; }        // 0x0007F1A3: 타이머 틱마다 뒤집힌다 (상점 화살표)
    int PanPx() const { return pan_px_; }         // 0x0007E548
    // 주인공이 바라보는 칸에 조사 플래그(+2 의 0x04)가 있는지 (0x00016E78)
    bool FacingInspectCell() const;
    void DrawRowAt(int x, int y, int tile_x, int tile_y, std::uint32_t page) { DrawRow(x, y, tile_x, tile_y, page); }
    void DrawSpritesNow() { DrawSprites(); }
    void SetRestoreTarget(std::uint32_t page) { restore_to_ = page; }  // 0x0007E520
    formats::ImageBank PeopleSet(int index) { return LoadPeopleSet(index); }  // 0x00023778
    // 무작위 전투: 걸은 시간(타이머 틱)이 다 되면 (0x0007E042, 기준 0x00071570) 멈춰 선 칸의 무리와 싸운다.
    // 퇴치 향은 남은 전투 수 (0x00071576).
    int encounter_steps = 0;
    bool skip_encounter_ = false;  // 치트: 무작위 전투 절반 (field_loop.cpp)
    int encounter_base = 200;
    int encounter_ward = 0;

    // 타이머 인터럽트의 필드 부분 (0x0002BE54). BIOS 틱마다 부른다.
    void OnTimerTick();

    int Area() const { return area_; }
    int MapIndex() const { return map_index_; }
    const formats::MapRecord* Map() const { return map_ ? &*map_ : nullptr; }
    bool Active() const { return active_; }

    // ---- 검증용 (tools/verify_engine.py) ----
    void DebugSetTileAnimation(bool on) { tile_animation_ = on; }
    void DebugRedraw() { DrawScreen(scroll_x_, scroll_y_); }   // 지금 스크롤 위치에서 처음부터 다시 그린다
    bool Aligned() const { return step_ == 0 && sprite_move_ == 0; }
    std::int32_t DebugCleanPage() const;                       // 깨끗한 배경 페이지의 보이는 영역 시작 주소 (논리)
    int ScrollX() const { return scroll_x_; }
    int ScrollY() const { return scroll_y_; }
    int PlayerX() const { return player_x_; }
    int PlayerY() const { return player_y_; }

private:
    // ---- 그리기 모드: 원본의 함수 포인터 0x0007E054 / 0x0007E050 (필드 또는 자동 연출) ----
    void DrawCurrent();
    void RestoreCurrent();

    // ---- 자동 연출 ----
    struct Actor {                     // 0x000776F8 (30바이트)
        int slot = 0;                  // 그림 묶음 번호 (연출 파일 머리의 목록 순서)
        int tx = 0, ty = 0;            // 칸
        int px = 0, py = 0;            // 맵 픽셀
        int drawn_x = 0, drawn_y = 0;  // 지난번 그린 화면 위치
        int dir = 0, animate = 0, frame = 0, speed = 0, layer = 0;
    };
    void DrawActors();                 // 0x0001186C
    void RestoreActors();              // 0x00011468
    void StepActorFrames();            // 0x00011328
    void MoveActors(int scroll_dir);   // 0x00010810
    void WalkPlayerTo(int target_scroll_x, int target_scroll_y, int target_x, int target_y);  // 0x00011B20
    formats::ImageBank LoadPeopleSet(int index);  // 0x00023778

    // ---- 대화창 그리기 도우미 ----
    // 필드를 그대로 움직이면서 그 위에 덧그리는 한 프레임의 앞뒤 (원본의 0x0007E054 / 0x0007E050 호출 묶음)
    void OverlayBegin();
    void OverlayEnd(int restore_x, int restore_y, int restore_w, int restore_h);
    std::uint32_t DrawPage() const;
    void SlidePortrait(const std::string& name, int portrait, bool entering);  // 0x0001F73C / 0x0001F5E4

    // ---- 칸 ----
    std::uint32_t Cell(int index) const;          // 배열 밖은 0 (원본은 그대로 읽는다)
    std::uint8_t CellByte(int index, int byte) const { return static_cast<std::uint8_t>(Cell(index) >> (8 * byte)); }
    int Row(int y) const { return y * width_; }   // 0x00071564 의 줄 표
    bool BlockedOnLayer(int index, int layer) const;

    // ---- 그리기 ----
    void DrawScreen(int scroll_x, int scroll_y);  // 0x0001E014
    void DrawRow(int x, int y, int tile_x, int tile_y, std::uint32_t page);     // 0x0001F108
    void DrawColumn(int x, int y, int tile_x, int tile_y, std::uint32_t page);  // 0x0001F08C
    void DrawRowStrip(int y, int tile_y);         // 줄을 그리고 다른 두 페이지로 복사
    void DrawColumnStrip(int x, int tile_x);      // 열을 그리고 다른 두 페이지로 복사
    void DrawSprites();                           // 0x000243F0
    void DrawForeground(int x, int y, std::uint32_t page, int layer);  // 0x00020CE8
    void RestoreSprites();                        // 0x00022148
    void CollectAnimatedCells();                  // 0x0001DDA4
    void SwapAnimatedTiles();                     // 0x0001DEAC
    void DrawAnimatedCells();                     // 0x0001EFEC
    void UpdateTileAnimation();                   // 0x0001DD64
    void FlipPanned();                            // 메인 루프의 페이지 넘기기 + 0x0002C9D7
    void SetupPaletteCycles();                    // 0x0002BB40
    void FadeOutForMove();
    void AdoptMusicVar();  // 변수 4번(지금 음악)이 바뀌었으면 music_ 을 맞춘다
    void SetMusicNumber(int music);  // music_ 과 변수 4번을 함께 바꾼다 (원본은 변수 4번 하나)
    void ShowFrames(int frames);
    void PlacePlayer(const FieldEntry& entry);    // 0x00023224
    void LoadPeopleSprites();                     // 0x000235E4

    // ---- 주인공 ----
    int ReadDirection();                          // 0x000232B4
    void UpdateWalkFrame();                       // 0x0001F350
    void CheckStepTrigger();                      // 0x00020C10
    void CheckMove();                             // 0x00023154 (0x000210F4, 0x0001FD84)
    void CheckSlope();                            // 0x000210F4
    void CheckCollision();                        // 0x0001FD84
    void ChooseSpriteMove();                      // 0x00021A7C
    void SpriteMoveStep();                        // 0x00022300
    void CheckBob();                              // 0x00022E60
    void UpdatePlayer();                          // 0x000243A0
    void ScrollMove(int dir);                     // 0x00026674
    void ScrollUp();                              // 0x00027118
    void ScrollDown();                            // 0x00026324
    void ScrollRight();                           // 0x00026574
    void ScrollLeft();                            // 0x00026440
    void RotatePagesIfNeeded();                   // 0x000262A4
    void FinishScrollStep(int dir);               // 0x000269F8

    // ---- 인물 ----
    void UpdatePeople();                          // 0x00023DA4
    bool PersonBlocked(const Person& p) const;    // 0x00021698
    int FindPersonInFront();                      // 0x00021464
    bool WandererReachable(int x, int y, int index) const;  // 0x00021250
    bool TurnPersonToPlayer(int index);           // 0x00023804
    void TalkToPerson();                          // 0x0001F49C
    void CheckInspect();                          // 0x0001204C
    int FindTrigger(int x, int y) const;          // 0x00025738

    Engine& e_;
    ScriptVm* vm_ = nullptr;
    GameState* state_ = nullptr;
    bool active_ = false;  // 0x0007FD4C: 필드가 화면에 있음 (타이머가 팔레트를 돌린다)

    // 지역
    int area_ = -1;
    std::vector<std::uint32_t> map_offsets_, tileset_offsets_;
    std::vector<std::uint8_t> map_file_, soc_file_;
    std::vector<std::uint8_t> people_sda_, people_spr_;

    // 맵
    int map_index_ = -1;
    std::optional<formats::MapRecord> map_;
    std::optional<formats::Tileset> tileset_;
    std::vector<std::uint32_t> cells_;  // 0x00071560 (타일 교체로 바뀐다)
    int width_ = 0;                     // 0x0007D814
    std::vector<Person> people_;
    struct Trigger { int x1, y1, x2, y2, param; };  // 0x000715A0 (0x14바이트)
    std::vector<Trigger> triggers_;

    // 스크롤
    int scroll_x_ = 0, scroll_y_ = 0;            // 0x0007D7FC, 0x0007D800
    int max_scroll_x_ = 0, max_scroll_y_ = 0;    // 0x0007D804, 0x0007D808
    int last_scroll_x_ = 0, last_scroll_y_ = 0;  // 0x0007D80C, 0x0007D810
    int step_ = 0;       // 0x0007E512: 이번 칸에서 움직인 픽셀
    std::vector<std::int16_t> encounter_grid_;  // 0x0007156C: MAP/BATxyy.MAP, 칸마다 몬스터 무리 (-1 없음)
    bool encounter_on_ = false;  // 0x00071574
    int encounter_walk_ = 0;     // 0x00071518: 1 이면 타이머가 걸음을 센다
    std::function<void(int, int)> battle_;
    void CheckEncounter();       // 0x000124B4
    void EncounterSpin();        // 0x0001217C
    int moving_ = 0;     // 0x0007E514
    int speed_ = 1;      // 0x0007E510
    int pan_ = 0;        // 0x0007E516: 픽셀 패닝 레지스터 값 (픽셀 x 2)
    int pan_px_ = 0;     // 0x0007E548
    int sub_x_ = 0;      // 0x0007E52C: 칸 안의 가로 스크롤 픽셀
    int sub_y_ = 0;      // 0x0007E530
    std::uint32_t prev_shown_ = 0, prev_draw_ = 0, prev_clean_ = 0;   // 0x0007E524, 0x0007E538, 0x0007E54C
    std::uint32_t restore_from_ = 0, restore_to_ = 0, restore_src_ = 0;  // 0x0007E518, 0x0007E520, 0x0007E53C

    // 주인공
    int player_x_ = 0, player_y_ = 0;    // 0x0007E1E4, 0x0007E1E8
    int drawn_x_ = 0, drawn_y_ = 0;      // 0x0007E1EC, 0x0007E1F0
    int bob_ = 0;                        // 0x0007E1F4
    int dir_ = 0;                        // 0x0007E1F8
    int held_ = 0;                       // 0x0007E1F9
    int sprite_move_ = 0;                // 0x0007E1FA
    int layer_ = 0;                      // 0x0007E1FB
    int frame_ = 0;                      // 0x0007E1FC
    std::optional<formats::ImageBank> player_sprite_;      // 0x0007E1A4
    bool auto_mode_ = false;
    std::vector<Actor> actors_;
    std::vector<formats::ImageBank> actor_sprites_;        // 0x00071510
    std::vector<formats::ImageBank> person_sprites_;       // 0x00071578

    // 타이머가 세우는 플래그
    bool tick_walk_ = false;     // 0x0007E1DE
    bool tick_wander_ = false;   // 0x0007E1E2
    bool tick_tiles_ = false;    // 0x0007E044
    bool blink_ = false;         // 0x0007F1A3
    std::uint32_t timer_ = 0;    // 0x0007FD48

    // 타일 애니메이션: 화면에서 다시 그릴 칸 (0x0007C050)
    struct AnimatedCell { int x, y, tile; };
    std::vector<AnimatedCell> animated_;

    // 팔레트 순환 두 개 (맵 머리 +0x10~+0x15, 0x0007FD5C/0x0007FD6C)
    struct PaletteCycle {
        bool on = false;
        int first = 0, count = 0, delay = 0, phase = 0;
        std::uint32_t last = 0;
        std::vector<std::vector<std::uint8_t>> frames;
    };
    std::array<PaletteCycle, 2> cycles_{};

    int music_ = -1;  // 0x0007E2A8
    std::function<void()> menu_;
    bool tile_animation_ = true;  // 검증용
};

}  // namespace protocoss::game

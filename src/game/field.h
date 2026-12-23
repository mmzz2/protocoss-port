// 필드: 지역·맵·타일셋을 불러오고 화면에 그린다.
//
// 3a 단계 범위: 맵 불러오기, 화면 그리기, 필드 진입 연출(페이드). 주인공 이동·스크롤·인물·트리거는 3b 에서 옮긴다.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/formats/map.h"

namespace protocoss::game {

class Engine;

// enter_field / move_to_map 의 인자 (스크립트 명령 0x16, 0x02)
struct FieldEntry {
    int map = 0;
    int scroll_x = 0;   // 칸
    int scroll_y = 0;
    int player_x = 0;   // 0x0007E1E4
    int player_y = 0;   // 0x0007E1E8
    int facing = 0;     // 0x0007E1FC
    int arg7 = 0;       // 0x0007E1FB (의미 미확인)
    int music = 0;      // 0x0007E2A8: 배경 음악 번호 (S%04d.MFA)
};

class Field {
public:
    explicit Field(Engine& engine) : e_(engine) {}

    void LoadArea(int area);                     // 0x0001E9B0 의 맵 부분 (MDA, SDA)
    void LoadMap(int map);                        // 0x0001E1BC
    void DrawScreen(int scroll_x, int scroll_y);  // 0x0001E014

    // 0x0001F188 (스크립트 0x16): 음악이 바뀔 때만 어두워지고, 끝에 지역 이름을 낸다.
    void Enter(const FieldEntry& entry);
    // 0x0001EE50 (스크립트 0x02): 항상 어두워졌다 밝아진다.
    void MoveTo(const FieldEntry& entry);

    int Area() const { return area_; }
    int MapIndex() const { return map_index_; }
    const formats::MapRecord* Map() const { return map_ ? &*map_ : nullptr; }
    const formats::Tileset* Tiles() const { return tileset_ ? &*tileset_ : nullptr; }

private:
    void DrawRow(int x, int y, int tile_x, int tile_y, std::uint32_t page);  // 0x0001F108
    void PlacePlayer(const FieldEntry& entry);                               // 0x00023224
    void FadeOutForMove();                                                   // 64단계 페이드 아웃
    void ShowFrames(int frames);                                             // 진입 연출 프레임

    Engine& e_;
    int area_ = -1;
    std::vector<std::uint32_t> map_offsets_;
    std::vector<std::uint32_t> tileset_offsets_;
    std::vector<std::uint8_t> map_file_;
    std::vector<std::uint8_t> soc_file_;

    int map_index_ = -1;
    std::optional<formats::MapRecord> map_;
    std::optional<formats::Tileset> tileset_;
    int scroll_x_ = 0, scroll_y_ = 0;          // 0x0007D7FC, 0x0007D800
    int max_scroll_x_ = 0, max_scroll_y_ = 0;  // 0x0007D804, 0x0007D808

    int player_x_ = 0, player_y_ = 0, facing_ = 0, arg7_ = 0;
    int music_ = -1;  // 0x0007E2A8
};

}  // namespace protocoss::game

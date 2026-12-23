#include "game/field.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "core/video/vga.h"
#include "game/engine.h"

namespace protocoss::game {

namespace {

constexpr int kRowTiles = 42;   // 한 줄에 그리는 칸 (보이는 40칸 + 양옆 한 칸)
constexpr int kDrawRows = 27;   // 그리는 줄 (보이는 25줄 + 위아래 한 줄)

std::string AreaPath(const char* format, int area) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), format, area);
    return buf;
}

}  // namespace

void Field::LoadArea(int area) {
    auto mda = formats::ParseOffsetTable(e_.ReadOrThrow(AreaPath(".\\MAP\\AREA%02d.MDA", area)));
    auto sda = formats::ParseOffsetTable(e_.ReadOrThrow(AreaPath(".\\MAP\\AREA%02d.SDA", area)));
    if (!mda || !sda) {
        throw EngineError("broken area index " + std::to_string(area));
    }
    map_offsets_ = std::move(*mda);
    tileset_offsets_ = std::move(*sda);
    map_file_ = e_.ReadOrThrow(AreaPath(".\\MAP\\AREA%02d.MAP", area));
    soc_file_ = e_.ReadOrThrow(AreaPath(".\\MAP\\AREA%02d.SOC", area));
    area_ = area;
}

void Field::LoadMap(int map) {
    if (map < 0 || map >= static_cast<int>(map_offsets_.size())) {
        throw EngineError("map index out of range: " + std::to_string(map));
    }
    map_ = formats::MapRecord::Parse(map_file_, map_offsets_[static_cast<std::size_t>(map)]);
    if (!map_) {
        throw EngineError("broken map " + std::to_string(map));
    }
    map_index_ = map;
    max_scroll_x_ = map_->width - formats::MapRecord::kScreenCols;
    max_scroll_y_ = map_->height - formats::MapRecord::kScreenRows;

    const int ts = map_->Tileset();
    if (ts < 0 || ts >= static_cast<int>(tileset_offsets_.size())) {
        throw EngineError("tileset index out of range: " + std::to_string(ts));
    }
    tileset_ = formats::Tileset::Parse(soc_file_, tileset_offsets_[static_cast<std::size_t>(ts)]);
    if (!tileset_) {
        throw EngineError("broken tileset " + std::to_string(ts));
    }
    // 타일셋 팔레트가 페이드의 목표 팔레트가 된다 (0x0007FA40).
    e_.SetTargetPalette(tileset_->palette.data());
    // 3b: 전투 맵(BAT), 지역 효과음, 타일 애니메이션
}

void Field::DrawRow(int x, int y, int tile_x, int tile_y, std::uint32_t page) {
    for (int i = 0; i < kRowTiles; ++i) {
        const int tx = tile_x + i;
        // 맵 가장자리에서 원본은 배열 밖을 읽는다. 그 칸은 보이지 않는 여백이라 포트는 그리지 않는다.
        if (tx < 0 || tx >= map_->width || tile_y < 0 || tile_y >= map_->height) {
            continue;
        }
        const int tile = static_cast<int>(map_->cells[static_cast<std::size_t>(tile_y) * map_->width + tx] & 0xFFF);
        if (tile < formats::Tileset::kTiles) {
            video::DrawTile8(e_.Vga(), x + i * 8, y, tileset_->Tile(tile), page);
        }
    }
}

void Field::DrawScreen(int scroll_x, int scroll_y) {
    scroll_x_ = scroll_x;
    scroll_y_ = scroll_y;
    e_.ResetPages();
    for (int row = 0; row < kDrawRows; ++row) {
        DrawRow(8, row * 8 + 8, scroll_x - 1, scroll_y - 1 + row, e_.shown + e_.scroll);
    }
    video::CopyRectWrapSource(e_.Vga(), 8, 8, 0x150, 0xD8, e_.draw + e_.scroll, e_.shown + e_.scroll);
    video::CopyRectWrapDest(e_.Vga(), 8, 8, 0x150, 0xD8, e_.clean + e_.scroll, e_.shown + e_.scroll);
}

void Field::PlacePlayer(const FieldEntry& entry) {
    player_x_ = entry.player_x;
    player_y_ = entry.player_y;
    facing_ = entry.facing;
    arg7_ = entry.arg7;
}

void Field::FadeOutForMove() {
    // 0x0002B838 을 64 -> 0 으로. 원본은 귀선을 기다리지 않으므로 (2단계 FadeIn 과 같은 이유로) 8단계마다 한 번 기다린다.
    if (!e_.faded_in) {
        return;
    }
    for (int step = 64; step >= 0; --step) {
        e_.SetDacFraction(step, 64);
        if (step % 8 == 0) {
            e_.Clock().WaitRetrace();
        }
    }
    e_.faded_in = false;
}

void Field::ShowFrames(int frames) {
    for (int i = 0; i < frames; ++i) {
        // 3b: 인물 갱신(0x00023DA4)과 스프라이트 그리기(0x000243F0), 배경 복원(0x00022148)
        e_.Flip();
        if (!e_.faded_in) {
            e_.SetDacFraction(i, 64);
        }
    }
    e_.faded_in = true;
}

void Field::Enter(const FieldEntry& entry) {
    if (music_ < 0) {
        e_.FadeOut();  // 처음 들어갈 때 (0x0002B900)
    } else if (music_ != entry.music) {
        FadeOutForMove();
    }
    const bool music_changed = music_ != entry.music;
    music_ = entry.music;
    LoadMap(entry.map);
    PlacePlayer(entry);
    DrawScreen(entry.scroll_x, entry.scroll_y);
    if (music_changed) {
        SDL_Log("field: music S%04d.MFA (FM music is not implemented yet)", entry.music);
    }
    ShowFrames(64);
    // 3b/4: 지역 이름 표시 (0x0001EB30)
}

void Field::MoveTo(const FieldEntry& entry) {
    FadeOutForMove();
    const bool music_changed = music_ != entry.music;
    music_ = entry.music;
    LoadMap(entry.map);
    PlacePlayer(entry);
    DrawScreen(entry.scroll_x, entry.scroll_y);
    if (music_changed) {
        SDL_Log("field: music S%04d.MFA (FM music is not implemented yet)", entry.music);
    }
    ShowFrames(65);
}

}  // namespace protocoss::game

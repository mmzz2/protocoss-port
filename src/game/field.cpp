// 필드: 불러오기, 화면 그리기, 진입 연출, 지역 이름, 팔레트 순환, 타이머.
#include "game/field.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "core/formats/bytes.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/game_state.h"

namespace protocoss::game {

namespace {

constexpr int kRowTiles = 42;   // 한 줄에 그리는 칸 (보이는 40칸 + 양옆 한 칸)
constexpr int kDrawRows = 27;   // 그리는 줄 (보이는 25줄 + 위아래 한 줄)

std::string AreaPath(const char* format, int area) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), format, area);
    return buf;
}

int I32(const std::uint8_t* p) { return static_cast<int>(formats::ReadU32(p)); }

}  // namespace

Field::Field(Engine& engine) : e_(engine) {}

void Field::SetState(GameState* state) {
    state_ = state;
    // 이동 속도는 스크립트 변수 297번 (START.DAT 로더 0x0001BB74 가 0x0007E510 에 넣는다)
    if (state_ && state_->Var(297) > 0 && state_->Var(297) <= 8) {
        speed_ = state_->Var(297);
    }
}

std::uint32_t Field::Cell(int index) const {
    if (index < 0 || index >= static_cast<int>(cells_.size())) {
        return 0;  // 원본은 배열 밖을 그대로 읽는다. 맵 가장자리의 보이지 않는 칸에서만 생긴다.
    }
    return cells_[static_cast<std::size_t>(index)];
}

bool Field::BlockedOnLayer(int index, int layer) const {
    switch (layer) {
        case 0: return (CellByte(index, 1) & 0x10) != 0;
        case 1: return (CellByte(index, 2) & 0x20) != 0;
        case 2: return (CellByte(index, 3) & 0x01) != 0;
        default: return false;
    }
}

// ---------------------------------------------------------------------------
// 불러오기
// ---------------------------------------------------------------------------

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
    if (state_) {
        state_->SetMem32(0x7E03C, static_cast<std::uint32_t>(area));  // 원본은 지역을 바꿀 때 곧바로 쓴다
    }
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
    width_ = map_->width;
    max_scroll_x_ = map_->width - formats::MapRecord::kScreenCols;
    max_scroll_y_ = map_->height - formats::MapRecord::kScreenRows;
    cells_ = map_->cells;

    people_.clear();
    for (const auto& raw : map_->people) {
        Person p;
        p.sprite = I32(&raw[0x00]);
        p.px = I32(&raw[0x04]);
        p.py = I32(&raw[0x08]);
        p.drawn_x = I32(&raw[0x0C]);
        p.drawn_y = I32(&raw[0x10]);
        p.tx = I32(&raw[0x14]);
        p.ty = I32(&raw[0x18]);
        p.min_x = I32(&raw[0x1C]);
        p.min_y = I32(&raw[0x20]);
        p.max_x = I32(&raw[0x24]);
        p.max_y = I32(&raw[0x28]);
        p.event = I32(&raw[0x2C]);
        p.dir = raw[0x30];
        p.frame = raw[0x31];
        p.move = raw[0x32];
        p.speed = raw[0x33];
        p.busy = raw[0x34];
        p.layer = raw[0x35];
        people_.push_back(p);
    }
    triggers_.clear();
    for (const auto& raw : map_->triggers) {
        triggers_.push_back({I32(&raw[0]), I32(&raw[4]), I32(&raw[8]), I32(&raw[12]), I32(&raw[16])});
    }

    const int ts = map_->Tileset();
    if (ts < 0 || ts >= static_cast<int>(tileset_offsets_.size())) {
        throw EngineError("tileset index out of range: " + std::to_string(ts));
    }
    tileset_ = formats::Tileset::Parse(soc_file_, tileset_offsets_[static_cast<std::size_t>(ts)]);
    if (!tileset_) {
        throw EngineError("broken tileset " + std::to_string(ts));
    }
    e_.SetTargetPalette(tileset_->palette.data());  // 0x0007FA40
    e_.shade_tables = tileset_->extra.data();  // 0x0007F240
    e_.SelectShade(4);
    SetupPaletteCycles();
    animated_.clear();
    // 무작위 전투 칸 (0x0001E1BC 끝, 0x0001E100). 같은 맵이면 다시 읽지 않으므로 싸운 칸은 비어 있다.
    // 변수 3번에 읽은 맵 번호를 두고, 저장할 때 0xFFFF 로 지운다.
    if (map_->header.size() <= 0x24 || map_->header[0x24] == 0) {
        if (state_) {
            state_->Var(3) = 0xFFFF;
        }
        encounter_walk_ = 0;
        encounter_on_ = false;
        encounter_grid_.clear();
    } else if (!state_ || state_->Var(3) != map) {
        if (state_) {
            state_->Var(3) = static_cast<std::uint16_t>(map);
        }
        encounter_on_ = true;
        char path[32];
        std::snprintf(path, sizeof(path), ".\\MAP\\BAT%1d%02d.MAP", area_, map);
        const auto grid = e_.ReadOrThrow(path);
        encounter_grid_.resize(grid.size() / 2);
        for (std::size_t i = 0; i < encounter_grid_.size(); ++i) {
            encounter_grid_[i] = static_cast<std::int16_t>(grid[i * 2] | (grid[i * 2 + 1] << 8));
        }
    }
    // 아직 없음: 지역 효과음
}

formats::ImageBank Field::LoadPeopleSet(int index) {
    if (people_sda_.empty()) {
        people_sda_ = e_.ReadOrThrow(".\\GRP\\PEOPLE.SDA");
        people_spr_ = e_.ReadOrThrow(".\\GRP\\PEOPLE.SPR");
    }
    const std::size_t n = formats::ReadU32(people_sda_, 0);
    if (index < 0 || static_cast<std::size_t>(index) >= n) {
        throw EngineError("PEOPLE index out of range: " + std::to_string(index));
    }
    const std::uint32_t off = formats::ReadU32(people_sda_, 4 + 8 * static_cast<std::size_t>(index));
    const std::uint32_t size = formats::ReadU32(people_sda_, 8 + 8 * static_cast<std::size_t>(index));
    if (static_cast<std::size_t>(off) + size > people_spr_.size()) {
        throw EngineError("broken PEOPLE sprite " + std::to_string(index));
    }
    std::vector<std::uint8_t> chunk(people_spr_.begin() + off, people_spr_.begin() + off + size);
    auto bank = formats::ImageBank::FromSet(std::move(chunk), 12);
    if (!bank) {
        throw EngineError("broken PEOPLE sprite " + std::to_string(index));
    }
    return std::move(*bank);
}

void Field::LoadPeopleSprites() {
    // 주인공 그림은 스크립트 변수 5번 (0x0007E2AA)
    player_sprite_ = LoadPeopleSet(state_ ? state_->Var(5) : 0);
    person_sprites_.clear();
    for (const Person& p : people_) {
        person_sprites_.push_back(LoadPeopleSet(p.sprite));
    }
}

void Field::SetupPaletteCycles() {
    const auto& h = map_->header;
    const auto& pal = tileset_->palette;
    for (int k = 0; k < 2; ++k) {
        PaletteCycle& c = cycles_[static_cast<std::size_t>(k)];
        const int first = h[0x10 + 3 * k], last = h[0x11 + 3 * k], delay = h[0x12 + 3 * k];
        c = PaletteCycle{};
        if (first == 0) {
            continue;
        }
        c.on = true;
        c.first = first;
        c.count = last - first + 1;
        c.delay = delay;
        for (int f = 0; f < c.count; ++f) {
            std::vector<std::uint8_t> colors;
            int src = f + first;
            for (int i = 0; i < c.count; ++i) {
                colors.insert(colors.end(), pal.begin() + src * 3, pal.begin() + src * 3 + 3);
                if (++src > last) {
                    src = first;
                }
            }
            c.frames.push_back(std::move(colors));
        }
    }
}

// ---------------------------------------------------------------------------
// 타이머 (0x0002BE54 의 필드 부분)
// ---------------------------------------------------------------------------

void Field::OnTimerTick() {
    blink_ = !blink_;
    ++timer_;
    if (encounter_steps > 0 && encounter_walk_ == 1) {
        --encounter_steps;  // 0x0002BE7A
    }
    if ((timer_ & 3) == 0) {
        tick_tiles_ = true;
        tick_walk_ = true;
    }
    if (timer_ % 60 == 0) {
        tick_wander_ = true;
    }
    // 게임 시계 (0x0007B86C 시, 0x0007B874 분, 0x0007B864 초): 18틱마다 1초
    if (state_ && timer_ % 18 == 0) {
        std::int32_t sec = state_->Mem32(0x7B864) + 1;
        if (sec > 59) {
            sec = 0;
            std::int32_t min = state_->Mem32(0x7B874) + 1;
            if (min > 59) {
                min = 0;
                state_->SetMem32(0x7B86C, state_->Mem32(0x7B86C) + 1);
            }
            state_->SetMem32(0x7B874, min);
        }
        state_->SetMem32(0x7B864, sec);
    }
    if (!active_) {
        return;
    }
    // 팔레트 순환: 지연보다 오래 지났으면 다음 프레임 색을 DAC 에 쓴다 (0x0002C06C)
    for (int k = 1; k >= 0; --k) {
        PaletteCycle& c = cycles_[static_cast<std::size_t>(k)];
        if (!c.on || timer_ - c.last <= static_cast<std::uint32_t>(c.delay)) {
            continue;
        }
        c.last = timer_;
        const auto& colors = c.frames[static_cast<std::size_t>(c.phase)];
        for (int i = 0; i < c.count; ++i) {
            e_.Vga().SetDac(c.first + i, colors[i * 3], colors[i * 3 + 1], colors[i * 3 + 2]);
        }
        if (--c.phase < 0) {
            c.phase = c.count - 1;
        }
    }
}

// ---------------------------------------------------------------------------
// 그리기
// ---------------------------------------------------------------------------

void Field::DrawRow(int x, int y, int tile_x, int tile_y, std::uint32_t page) {
    const int row = Row(tile_y);
    for (int i = 0; i < kRowTiles; ++i) {
        if (tile_y < 0 || tile_y >= map_->height || tile_x + i < 0 || tile_x + i >= width_) {
            continue;  // 보이지 않는 여백 (원본은 배열 밖을 읽는다)
        }
        const int tile = static_cast<int>(Cell(row + tile_x + i) & 0xFFF);
        if (tile < formats::Tileset::kTiles) {
            video::DrawTile8(e_.Vga(), x + i * 8, y, tileset_->Tile(tile), page);
        }
    }
}

void Field::DrawColumn(int x, int y, int tile_x, int tile_y, std::uint32_t page) {
    for (int i = 0; i < kDrawRows; ++i) {
        const int ty = tile_y + i;
        if (ty < 0 || ty >= map_->height || tile_x < 0 || tile_x >= width_) {
            continue;
        }
        const int tile = static_cast<int>(Cell(Row(ty) + tile_x) & 0xFFF);
        if (tile < formats::Tileset::kTiles) {
            video::DrawTile8(e_.Vga(), x, y + i * 8, tileset_->Tile(tile), page);
        }
    }
}

void Field::DrawRowStrip(int y, int tile_y) {
    DrawRow(8, y, scroll_x_ - 1, tile_y, e_.shown + e_.scroll);
    video::CopyRectWrapSource(e_.Vga(), 8, y, 0x150, 8, e_.draw + e_.scroll, e_.shown + e_.scroll);
    video::CopyRectWrapDest(e_.Vga(), 8, y, 0x150, 8, e_.clean + e_.scroll, e_.shown + e_.scroll);
}

void Field::DrawColumnStrip(int x, int tile_x) {
    DrawColumn(x, 8, tile_x, scroll_y_ - 1, e_.shown + e_.scroll);
    video::CopyRectWrapSource(e_.Vga(), x, 8, 8, 0xD8, e_.draw + e_.scroll, e_.shown + e_.scroll);
    video::CopyRectWrapDest(e_.Vga(), x, 8, 8, 0xD8, e_.clean + e_.scroll, e_.shown + e_.scroll);
}

void Field::DrawScreen(int scroll_x, int scroll_y) {
    scroll_x_ = last_scroll_x_ = scroll_x;
    scroll_y_ = last_scroll_y_ = scroll_y;
    e_.ResetPages();
    step_ = moving_ = pan_ = 0;
    restore_from_ = restore_to_ = restore_src_ = 0;
    prev_shown_ = prev_draw_ = prev_clean_ = 0;
    for (int row = 0; row < kDrawRows; ++row) {
        DrawRow(8, row * 8 + 8, scroll_x - 1, scroll_y - 1 + row, e_.shown + e_.scroll);
    }
    video::CopyRectWrapSource(e_.Vga(), 8, 8, 0x150, 0xD8, e_.draw + e_.scroll, e_.shown + e_.scroll);
    video::CopyRectWrapDest(e_.Vga(), 8, 8, 0x150, 0xD8, e_.clean + e_.scroll, e_.shown + e_.scroll);
}

std::int32_t Field::DebugCleanPage() const {
    return e_.clean + e_.scroll + static_cast<std::int32_t>(video::kVisibleOrigin);
}

void Field::FlipPanned() {
    std::swap(e_.draw, e_.shown);
    e_.Vga().SetStartAddress(e_.shown + e_.scroll + video::kVisibleOrigin);
    e_.Vga().SetPanning(pan_ / 2);
    e_.Clock().WaitRetrace();
}

// ---------------------------------------------------------------------------
// 진입
// ---------------------------------------------------------------------------

void Field::PlacePlayer(const FieldEntry& entry) {
    player_x_ = entry.player_x;
    player_y_ = entry.player_y;
    dir_ = 0;
    layer_ = entry.layer;
    frame_ = entry.frame;
    drawn_x_ = drawn_y_ = 0;
    bob_ = 0;
    held_ = 0;
    sprite_move_ = 0;
    restore_from_ = restore_to_ = restore_src_ = 0;
}

void Field::FadeOutForMove() {
    // 0x0002B838 을 64 -> 0. 원본은 귀선을 기다리지 않으므로 8단계마다 한 번 기다린다 (03-engine.md 3절).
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
        UpdatePeople();
        DrawSprites();
        e_.Flip();
        RestoreSprites();
        if (!e_.faded_in) {
            e_.SetDacFraction(i, 64);
        }
    }
    e_.faded_in = true;
}

void Field::Enter(const FieldEntry& entry) {
    active_ = false;
    AdoptMusicVar();
    if (music_ < 0) {
        e_.FadeOut();  // 처음 들어갈 때 (0x0002B900)
    } else if (music_ != entry.music) {
        FadeOutForMove();
    }
    const bool music_changed = music_ != entry.music;
    SetMusicNumber(entry.music);
    LoadMap(entry.map);
    LoadPeopleSprites();
    PlacePlayer(entry);
    DrawScreen(entry.scroll_x, entry.scroll_y);
    if (music_changed) {
        e_.PlayMusic(entry.music);  // 0x0001EF44 / 0x0001F291
    }
    ShowFrames(64);
    if (state_) {
        ShowLocationName(state_->LocationNameRaw());
    }
    active_ = true;
    encounter_steps = encounter_base;  // 0x0001F339
}

void Field::BeforeBattle() {
    active_ = false;  // 0x0007FD4C
    // 음악은 전투가 곡을 바꿀 때 멈춘다 (0x000612CA)
}

void Field::AfterBattle(int flag) {
    if (flag == 0) {
        FieldEntry entry;
        entry.map = map_index_;
        entry.scroll_x = scroll_x_;
        entry.scroll_y = scroll_y_;
        entry.player_x = player_x_;
        entry.player_y = player_y_;
        entry.frame = frame_ & ~3;  // 걷기 프레임을 방향의 첫 프레임으로
        entry.layer = layer_;
        entry.music = music_;
        LoadMap(entry.map);           // 0x0001E1BC
        LoadPeopleSprites();          // 0x000235E4
        PlacePlayer(entry);           // 0x00023224
        DrawScreen(entry.scroll_x, entry.scroll_y);  // 0x0001E014
        e_.PlayMusic(music_);
        for (int i = 0; i < 0x20; ++i) {
            UpdatePeople();
            DrawSprites();
            e_.Flip();
            RestoreSprites();
            if (!e_.faded_in) {
                e_.SetDacFraction(i, 0x20);
            }
        }
        e_.faded_in = true;
        active_ = true;
    } else {
        active_ = false;
        if (state_) {
            state_->Var(4) = 0;  // 0x0007E2A8
        }
    }
    if (encounter_ward != 0 && --encounter_ward == 0) {
        // 0x00012114: 짐승 쫓는 향이 다하면 무작위 전투 걸음 수 기준을 걷기 속도에 맞게 되돌린다
        if (speed_ == 1) {
            encounter_base = 200;
        } else if (speed_ == 2) {
            encounter_base = 100;
        }
    }
    encounter_steps = encounter_base;  // 0x0007E042 = 0x00071570
}

// 원본은 지금 필드 음악을 변수 4번(0x0007E2A8)에 두고 맵을 옮길 때 그 값과 비교한다 (0x0001EF44).
// 보스 전투 뒤(0x0007E2A8 = 0)나 여관에서 잔 뒤처럼 다른 곳이 그 값을 바꾸면 포트의 music_ 도 따른다.
// 그러지 않으면 같은 곡 번호로 돌아올 때 전투·여관 음악이 그대로 남는다.
void Field::AdoptMusicVar() {
    if (state_ && music_ >= 0 && state_->Var(4) != music_) {
        music_ = state_->Var(4);
    }
}

void Field::SetMusicNumber(int music) {
    music_ = music;
    if (state_) {
        state_->Var(4) = static_cast<std::uint16_t>(music < 0 ? 0 : music);
    }
}

void Field::MoveTo(const FieldEntry& entry) {
    active_ = false;
    AdoptMusicVar();
    FadeOutForMove();
    const bool music_changed = music_ != entry.music;
    SetMusicNumber(entry.music);
    LoadMap(entry.map);
    LoadPeopleSprites();
    PlacePlayer(entry);
    DrawScreen(entry.scroll_x, entry.scroll_y);
    if (music_changed) {
        e_.PlayMusic(entry.music);  // 0x0001EF44 / 0x0001F291
    }
    ShowFrames(65);
    active_ = true;
}

// 지역 이름: 그늘진 띠 위로 오른쪽에서 미끄러져 들어와 가운데 서고, 키를 누르면 왼쪽으로 빠진다 (0x0001EB30).
void Field::ShowLocationName(const std::string& johab) {
    if (state_) {
        state_->SetLocationNameRaw(johab);  // sprintf(0x0007D818, "%s", name)
    }
    const int length = static_cast<int>(johab.size());
    const int center = 0xAF - length * 4;
    auto frame = [&](int x) {
        UpdatePeople();
        UpdateTileAnimation();
        DrawCurrent();
        video::RemapRect(e_.Vga(), 0x10, 0x14, 0x140, 0x14, e_.shade, e_.draw + e_.scroll);
        e_.DrawText(x, 0x17, johab, 0xFF, e_.draw + e_.scroll);
        e_.Flip();
        RestoreCurrent();
        video::CopyRectWrapSource(e_.Vga(), 0, 0x14, 0x160, 0x14, e_.draw + e_.scroll, e_.clean + e_.scroll);
    };
    for (int x = 0x14E;;) {
        x -= 0x10;
        const bool arrived = x < center;
        frame(arrived ? center : x);
        if (arrived) {
            break;
        }
    }
    e_.Keyboard().ClearLastPressed();
    while (e_.Keyboard().LastPressed() == 0) {
        frame(center);
    }
    int x = 0x1E;
    for (int i = 0; i < (length >> 1) + 1 + (center >> 4); ++i) {
        frame(x);
        x -= 0x10;
    }
    DrawCurrent();
    e_.Flip();
    RestoreCurrent();
    video::CopyRectWrapSource(e_.Vga(), 0, 0x14, 0x160, 0x14, e_.draw + e_.scroll, e_.clean + e_.scroll);
}

}  // namespace protocoss::game

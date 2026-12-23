// 필드: 인물, 스프라이트 그리기와 배경 복원, 타일 애니메이션, 조사·대화.
#include "game/field.h"

#include <algorithm>

#include "core/video/vga.h"
#include "game/engine.h"
#include "game/script_vm.h"

namespace protocoss::game {

namespace {

// 걷기 프레임(0~15) -> 스프라이트 12장 중 번호 (0x00071588)
constexpr int kFrameToSprite[16] = {0, 1, 0, 2, 3, 4, 3, 5, 6, 7, 6, 8, 9, 10, 9, 11};

}  // namespace

// ---------------------------------------------------------------------------
// 인물
// ---------------------------------------------------------------------------

// 0x00023DA4
void Field::UpdatePeople() {
    if (tick_wander_) {
        for (Person& p : people_) {
            if (p.move == 2 && p.busy == 0) {
                static constexpr int kDirs[4] = {1, 2, 4, 8};
                p.dir = kDirs[e_.Rand() & 3];
            }
        }
        tick_wander_ = false;
        tick_walk_ = false;
    }
    if (tick_walk_) {
        for (Person& p : people_) {
            if (p.move != 0 && p.busy != 2) {
                ++p.frame;
                switch (p.dir) {
                    case 1: if (p.frame > 3) p.frame = 0; break;
                    case 2: if (p.frame < 4 || p.frame > 7) p.frame = 4; break;
                    case 4: if (p.frame < 8 || p.frame > 11) p.frame = 8; break;
                    case 8: if (p.frame < 12 || p.frame > 15) p.frame = 12; break;
                    default: break;
                }
            }
            if (p.move == 2 && p.busy == 0) {
                // 범위 안이고 막히지 않았으면 한 칸 나아가고, 아니면 다음 방향으로 돈다.
                switch (p.dir) {
                    case 1:
                        if (p.min_y < p.ty && !PersonBlocked(p)) --p.ty;
                        else { p.dir = 2; p.frame = 4; }
                        break;
                    case 2:
                        if (p.tx < p.max_x && !PersonBlocked(p)) ++p.tx;
                        else { p.dir = 4; p.frame = 8; }
                        break;
                    case 4:
                        if (p.ty < p.max_y && !PersonBlocked(p)) ++p.ty;
                        else { p.dir = 8; p.frame = 12; }
                        break;
                    case 8:
                        if (p.min_x < p.tx && !PersonBlocked(p)) --p.tx;
                        else { p.dir = 1; p.frame = 0; }
                        break;
                    default:
                        break;
                }
            }
        }
        tick_walk_ = false;
    }
    // 픽셀 위치를 목표 칸으로 조금씩 옮긴다.
    for (Person& p : people_) {
        if (p.busy != 0) {
            continue;
        }
        if (p.px < p.tx * 8) p.px += p.speed;
        else if (p.tx * 8 < p.px) p.px -= p.speed;
        if (p.py < p.ty * 8) p.py += p.speed;
        else if (p.ty * 8 < p.py) p.py -= p.speed;
    }
}

// 0x00021698: 배회하는 인물의 앞이 막혔는가 (벽 또는 주인공)
bool Field::PersonBlocked(const Person& p) const {
    const int px = (player_x_ >> 3) + scroll_x_ - 2;
    const int py = (player_y_ >> 3) + scroll_y_ - 2;
    const int below = p.ty + 2;
    bool blocked = false;
    switch (p.dir) {
        case 1: case 4: {
            int idx = p.tx + Row(p.dir == 1 ? below - 1 : below + 1);
            for (int i = 0; i < 3; ++i, ++idx) {
                if (BlockedOnLayer(idx, p.layer)) blocked = true;
            }
            if (p.tx - 2 <= px && px <= p.tx + 2 && (p.dir == 1 ? p.ty - 1 : p.ty + 1) == py) blocked = true;
            break;
        }
        case 2:
            if (BlockedOnLayer(p.tx + Row(below) + 3, p.layer)) blocked = true;
            if (p.tx + 3 == px && p.ty == py) blocked = true;
            break;
        case 8:
            if (BlockedOnLayer(p.tx + Row(below) - 1, p.layer)) blocked = true;
            if (p.tx - 3 == px && p.ty == py) blocked = true;
            break;
        default:
            break;
    }
    return blocked;
}

// 0x00021464: 주인공이 바라보는 쪽, 같은 층에 있는 인물. 찾으면 주인공을 그쪽으로 돌린다.
int Field::FindPersonInFront() {
    const int ix = (player_x_ >> 3) + scroll_x_;
    const int iy = (player_y_ >> 3) + scroll_y_;
    int x1 = 0, x2 = 0, y1 = 0, y2 = 0, face = 0;
    if (frame_ < 4) { x1 = ix - 4; x2 = ix; y1 = iy - 6; y2 = iy - 3; face = 0; }
    else if (frame_ < 8) { x1 = ix + 1; x2 = ix + 4; y1 = iy - 4; y2 = iy; face = 4; }
    else if (frame_ < 12) { x1 = ix - 4; x2 = ix; y1 = iy - 1; y2 = iy + 2; face = 8; }
    else { x1 = ix - 8; x2 = ix - 5; y1 = iy - 4; y2 = iy; face = 12; }
    for (int i = 0; i < static_cast<int>(people_.size()); ++i) {
        const Person& p = people_[static_cast<std::size_t>(i)];
        if (x1 <= p.tx && p.tx <= x2 && y1 <= p.ty && p.ty <= y2 && p.layer == layer_) {
            if (p.move < 2) {
                frame_ = face;
                return i;
            }
            if (!WandererReachable(ix - 2, iy - 2, i)) {
                return -1;
            }
            frame_ = face;
            return i;
        }
    }
    return -1;
}

// 0x00021250: 주인공과 배회하는 인물 사이가 벽으로 막히지 않았는가
bool Field::WandererReachable(int x, int y, int index) const {
    const Person& p = people_[static_cast<std::size_t>(index)];
    int cx = 0, cy = 0, count = 0, stride = 0;
    if (frame_ < 4) { cx = x + 1; cy = y + 1; count = cy - p.ty - 1; stride = -width_; }
    else if (frame_ < 8) { cx = x + 3; cy = y + 2; count = p.tx - cx + 1; stride = 1; }
    else if (frame_ < 12) { cx = x + 1; count = p.ty - y; cy = y + 3; stride = width_; }
    else { cx = x - 1; cy = y + 2; count = cx - p.tx - 1; stride = -1; }
    int idx = cx + Row(cy);
    for (int i = 0; i < count; ++i, idx += stride) {
        if (BlockedOnLayer(idx, layer_)) {
            return false;
        }
    }
    return true;
}

// 0x00023804: 말을 걸면 인물이 주인공 앞으로 걸어와 마주 선다. 다 되면 true.
bool Field::TurnPersonToPlayer(int index) {
    Person& p = people_[static_cast<std::size_t>(index)];
    const int sx = p.px - last_scroll_x_ * 8 - sub_x_ + pan_px_ + 0x10;
    const int sy = p.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
    // 주인공 방향마다: 인물이 설 자리(dx, dy), 다 섰을 때 인물 프레임, 가로·세로 중 먼저 맞추는 축
    int face = 0, ox = 0, oy = 0;
    bool horizontal_first = true;
    if (frame_ < 4) { face = 8; ox = 0; oy = -8; horizontal_first = true; }
    else if (frame_ < 8) { face = 12; ox = 0x18; oy = 0; horizontal_first = false; }
    else if (frame_ < 12) { face = 0; ox = 0; oy = 8; horizontal_first = true; }
    else { face = 4; ox = -0x18; oy = 0; horizontal_first = false; }
    if (p.move == 0 || p.move == 1) {
        p.frame = face;
        p.busy = 2;
        return true;
    }
    const int tx = player_x_ + ox, ty = player_y_ + oy;
    auto step_x = [&]() {
        if (sx < tx) { ++p.px; p.dir = 2; return true; }
        if (tx < sx) { --p.px; p.dir = 8; return true; }
        return false;
    };
    auto step_y = [&]() {
        if (sy < ty) { ++p.py; p.dir = 4; return true; }
        if (ty < sy) { --p.py; p.dir = 1; return true; }
        return false;
    };
    const bool moved = horizontal_first ? (step_x() || step_y()) : (step_y() || step_x());
    if (moved) {
        return false;
    }
    p.frame = face;
    p.busy = 2;
    return true;
}

// 0x0001F49C: 앞의 인물에게 말을 건다.
void Field::TalkToPerson() {
    if (people_.empty()) {
        return;
    }
    const int i = FindPersonInFront();
    if (i < 0 || people_[static_cast<std::size_t>(i)].event == -1) {
        return;
    }
    Person& p = people_[static_cast<std::size_t>(i)];
    p.busy = 1;
    const int saved_dir = p.dir, saved_frame = p.frame;
    tick_walk_ = true;
    bool ready = false;
    while (!ready) {
        ready = TurnPersonToPlayer(i);
        UpdatePeople();
        UpdateTileAnimation();
        DrawSprites();
        e_.Flip();
        RestoreSprites();
    }
    if (vm_) {
        vm_->Run(static_cast<std::uint16_t>(people_[static_cast<std::size_t>(i)].event));
    }
    Person& q = people_[static_cast<std::size_t>(i)];
    q.busy = 0;
    q.dir = saved_dir;
    q.frame = saved_frame;
    q.tx = q.px >> 3;
    q.ty = q.py >> 3;
}

// 0x0001204C: 바라보는 칸이 조사 칸(+2 비트 0x04)이면 트리거 스크립트를 실행한다.
void Field::CheckInspect() {
    const int ix = (player_x_ >> 3) + scroll_x_;
    int x = ix - 1;
    int y = scroll_y_ + (player_y_ >> 3);
    if (frame_ == 0) --y;
    else if (frame_ == 4) x = ix + 1;
    else if (frame_ == 8) ++y;
    else if (frame_ == 12) x = ix - 3;
    if (CellByte(Row(y) + x, 2) & 0x04) {
        const int t = FindTrigger(x, y);
        if (t >= 0 && vm_) {
            vm_->Run(static_cast<std::uint16_t>(t));
        }
    }
}

// 0x00025738
int Field::FindTrigger(int x, int y) const {
    for (const Trigger& t : triggers_) {
        if (t.x1 <= x && x <= t.x2 && t.y1 <= y && y <= t.y2) {
            return t.param;
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// 스프라이트
// ---------------------------------------------------------------------------

// 0x000243F0: 주인공과 인물을 화면 y 순으로 그리고, 앞쪽 타일을 덮는다.
void Field::DrawSprites() {
    struct Entry { int y; int layer; int who; };  // who: 0 = 주인공, n = 인물 n-1
    std::vector<Entry> list;
    list.push_back({player_y_, layer_, 0});
    for (int i = 0; i < static_cast<int>(people_.size()); ++i) {
        const Person& p = people_[static_cast<std::size_t>(i)];
        list.push_back({p.py - last_scroll_y_ * 8 - sub_y_ + 0x10, p.layer, i + 1});
    }
    // 원본의 단순 교환 정렬 (같은 y 의 순서까지 같게)
    for (std::size_t i = 0; i < list.size(); ++i) {
        for (std::size_t j = i + 1; j < list.size(); ++j) {
            if (list[j].y < list[i].y) {
                std::swap(list[i], list[j]);
            }
        }
    }
    const std::uint32_t page = static_cast<std::uint32_t>(e_.draw + e_.scroll);
    for (const Entry& en : list) {
        if (en.who == 0) {
            video::DrawPlanarSprite(e_.Vga(), player_x_ + pan_px_, en.y + bob_,
                                    player_sprite_->Item(static_cast<std::size_t>(kFrameToSprite[frame_ & 15])), page);
            DrawForeground(player_x_, en.y, page, layer_);
            continue;
        }
        const int i = en.who - 1;
        const Person& p = people_[static_cast<std::size_t>(i)];
        const int x = p.px - last_scroll_x_ * 8 - sub_x_ + pan_px_ + 0x10;
        if (x > 0 && x < 0x148 && en.y > 0 && en.y < 0xD0) {
            video::DrawPlanarSprite(e_.Vga(), x, en.y,
                                    person_sprites_[static_cast<std::size_t>(i)].Item(static_cast<std::size_t>(kFrameToSprite[p.frame & 15])),
                                    page);
            DrawForeground(x, en.y, page, p.layer);
        }
    }
    prev_shown_ = static_cast<std::uint32_t>(e_.shown + e_.scroll);
    prev_draw_ = static_cast<std::uint32_t>(e_.draw + e_.scroll);
    prev_clean_ = static_cast<std::uint32_t>(e_.clean + e_.scroll);
}

// 0x00020CE8: 스프라이트 주변의 "앞에 있는" 타일(층별 비트)을 덮개 타일로 다시 그린다.
void Field::DrawForeground(int x, int y, std::uint32_t page, int layer) {
    int cx = ((x + sub_x_) >> 3) + last_scroll_x_ - 2;
    const int cy = ((y + sub_y_ + 0xF) >> 3) + last_scroll_y_ - 2;
    const int cols = cx == ((x + sub_x_ + 7) >> 3) + last_scroll_x_ - 2 ? 3 : 4;
    const int rows = cy == ((y + sub_y_ + 8) >> 3) + last_scroll_y_ - 2 ? 2 : 3;
    int row_start = cx + Row(cy);
    const int base_x = pan_px_ + (cx - last_scroll_x_) * 8;
    auto tile_image = [&](int idx) {
        return static_cast<int>(tileset_->attr_a[static_cast<std::size_t>(Cell(idx) & 0xFFF) % formats::Tileset::kTiles]);
    };
    auto draw = [&](int px, int py, int tile) {
        if (tile >= 0 && tile < formats::Tileset::kTiles) {
            video::DrawMaskedTile8(e_.Vga(), px, py, tileset_->Tile(tile), page);
        }
    };
    // 발밑 줄 (주인공보다 아래 줄): 층별 비트 (+1 0x40, +2 0x80, +3 0x04)
    int idx = row_start + width_;
    int px = base_x + (0x10 - sub_x_);
    int py = (cy - last_scroll_y_) * 8 + (0x18 - sub_y_);
    for (int i = 0; i < cols; ++i, ++idx, px += 8) {
        const bool on = layer == 0 ? (CellByte(idx, 1) & 0x40) : layer == 1 ? (CellByte(idx, 2) & 0x80) : (CellByte(idx, 3) & 0x04);
        if (on) {
            draw(px, py, tile_image(idx));
        }
    }
    // 위쪽 줄들: 층별 비트 (+1 0x20, +2 0x40, +3 0x02). 덮개 번호가 0 이면 그 칸 타일 자체를 다시 그린다.
    for (int r = 0; r < rows; ++r) {
        py -= 8;
        idx = row_start;
        px = base_x + 0x10 - sub_x_;
        for (int i = 0; i < cols; ++i, ++idx, px += 8) {
            const bool on = layer == 0 ? (CellByte(idx, 1) & 0x20) : layer == 1 ? (CellByte(idx, 2) & 0x40) : (CellByte(idx, 3) & 0x02);
            if (on) {
                int t = tile_image(idx);
                if (t == 0) {
                    t = static_cast<int>(Cell(idx) & 0xFFF);
                }
                draw(px, py, t);
            }
        }
        row_start -= width_;
    }
    (void)cx;
}

// 0x00022148: 지난번에 그린 스프라이트 자리를 깨끗한 배경으로 되돌린다.
void Field::RestoreSprites() {
    for (Person& p : people_) {
        if (p.drawn_x > 0 && p.drawn_x < 0x148 && p.drawn_y > 0 && p.drawn_y < 0xD0) {
            video::CopyRectWrapSource(e_.Vga(), p.drawn_x, p.drawn_y, 0x18, 0x18, restore_to_, restore_src_);
        }
        p.drawn_x = pan_px_ + (p.px - last_scroll_x_ * 8 - sub_x_) + 0x10;
        p.drawn_y = p.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
    }
    if (drawn_x_ > 0 && drawn_x_ < 0x148 && drawn_y_ > 0 && drawn_y_ < 0xD0) {
        video::CopyRectWrapSource(e_.Vga(), drawn_x_, drawn_y_, 0x18, 0x18, restore_to_, restore_src_);
    }
    drawn_x_ = player_x_ + pan_px_;
    drawn_y_ = player_y_ + bob_;
    restore_from_ = prev_shown_;
    restore_to_ = prev_draw_;
    restore_src_ = prev_clean_;
}

// ---------------------------------------------------------------------------
// 타일 애니메이션
// ---------------------------------------------------------------------------

// 0x0001DDA4: 화면 안의 애니메이션 칸(+2 비트 0x10)을 모은다.
void Field::CollectAnimatedCells() {
    animated_.clear();
    int row = last_scroll_y_ - 1;
    for (int j = 1; j < 0x1C; ++j, ++row) {
        int idx = last_scroll_x_ - 1 + Row(row);
        for (int i = 1; i < 0x2B; ++i, ++idx) {
            if (CellByte(idx, 2) & 0x10) {
                animated_.push_back({i << 3, j << 3, static_cast<int>(Cell(idx) & 0xFFF)});
            }
        }
    }
}

// 0x0001DEAC: 맵의 타일 애니메이션 범위 안 칸을 속성 B 가 가리키는 다음 타일로 바꾼다.
void Field::SwapAnimatedTiles() {
    for (const auto& rec : map_->anim_tiles) {
        const int x = rec[0] | (rec[1] << 8), y = rec[2] | (rec[3] << 8);
        const int w = rec[4] | (rec[5] << 8), h = rec[6] | (rec[7] << 8);
        for (int r = 0; r < h; ++r) {
            for (int c = 0; c < w; ++c) {
                const int idx = Row(y + r) + x + c;
                if (idx < 0 || idx >= static_cast<int>(cells_.size())) {
                    continue;
                }
                std::uint32_t& cell = cells_[static_cast<std::size_t>(idx)];
                const std::uint16_t next = tileset_->attr_b[(cell & 0xFFF) % formats::Tileset::kTiles];
                cell = (cell & 0xFFFFF000u) | (next & 0xFFFu);
            }
        }
    }
}

// 0x0001EFEC
void Field::DrawAnimatedCells() {
    const std::uint32_t page = static_cast<std::uint32_t>(e_.draw + e_.scroll);
    for (const AnimatedCell& c : animated_) {
        if (c.tile < formats::Tileset::kTiles) {
            video::DrawTile8(e_.Vga(), pan_px_ + c.x - sub_x_, c.y - sub_y_, tileset_->Tile(c.tile), page);
        }
    }
}

// 0x0001DD64
void Field::UpdateTileAnimation() {
    if (map_->anim_tiles.empty() || !tile_animation_) {
        return;
    }
    if (tick_tiles_) {
        SwapAnimatedTiles();
        tick_tiles_ = false;
    }
    CollectAnimatedCells();
    DrawAnimatedCells();
}

}  // namespace protocoss::game

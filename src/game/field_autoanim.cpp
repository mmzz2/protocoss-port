// 필드: 자동 연출 AUTOANI (스크립트 0x00, PROTOCOS.EXE 0x00010A54).
//
// 파일 .\DATA\autoani.nnn:
//   i32 지역, i32 맵, i32 스크롤 x, i32 스크롤 y, i32 그림 수 n, i32 x n (PEOPLE 그림 번호)
//   이어서 명령. '/' 는 구분자로 건너뛴다.
//     S 배우들 (배우마다 u8 그림 슬롯, i32 칸 x, i32 칸 y, u8 프레임) ... '/'
//     L u8 화면 이동 방향, u8 속도, (1바이트)
//     M 배우마다 u8 슬롯, 방향, 걷기 여부, 프레임, 속도, 층 ... (1바이트)
//     G 한 칸 진행: 화면을 L 방향으로 한 칸 스크롤하며 배우를 움직인다 (방향이 0이면 같은 시간 동안 배우만)
//     C u8  스크립트 인자로 지역 스크립트 실행
//     F u8  효과음
//     E     끝
// 연출 중에는 그리기·복원이 배우용(0x0001186C / 0x00011468)으로 바뀐다. 주인공은 배우 0 으로 그려진다.
#include <SDL3/SDL.h>

#include <cstdio>

#include "core/formats/bytes.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/script_vm.h"

namespace protocoss::game {

namespace {

constexpr int kFrameToSprite[16] = {0, 1, 0, 2, 3, 4, 3, 5, 6, 7, 6, 8, 9, 10, 9, 11};

}  // namespace

// ---------------------------------------------------------------------------
// 그리기 모드 (원본의 함수 포인터 0x0007E054 / 0x0007E050)
// ---------------------------------------------------------------------------

void Field::DrawCurrent() {
    if (auto_mode_) {
        DrawActors();
    } else {
        DrawSprites();
    }
}

void Field::RestoreCurrent() {
    if (auto_mode_) {
        RestoreActors();
    } else {
        RestoreSprites();
    }
}

// 0x0001186C: 인물과 배우를 그린다 (주인공은 그리지 않는다).
void Field::DrawActors() {
    if (actors_.empty() && people_.empty()) {
        return;
    }
    const std::uint32_t page = DrawPage();
    for (int i = 0; i < static_cast<int>(people_.size()); ++i) {
        const Person& p = people_[static_cast<std::size_t>(i)];
        const int x = p.px - last_scroll_x_ * 8 - sub_x_ + pan_px_ + 0x10;
        const int y = p.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
        if (x > 0 && x < 0x148 && y > 0 && y < 0xD0) {
            video::DrawPlanarSprite(e_.Vga(), x, y,
                                    person_sprites_[static_cast<std::size_t>(i)].Item(static_cast<std::size_t>(kFrameToSprite[p.frame & 15])),
                                    page);
            DrawForeground(x, y, page, p.layer);
        }
    }
    for (const Actor& a : actors_) {
        const int x = a.px - last_scroll_x_ * 8 - sub_x_ + pan_px_ + 0x10;
        const int y = a.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
        if (x > 0 && x < 0x148 && y > 0 && y < 0xD0 && a.slot < static_cast<int>(actor_sprites_.size())) {
            video::DrawPlanarSprite(e_.Vga(), x, y,
                                    actor_sprites_[static_cast<std::size_t>(a.slot)].Item(static_cast<std::size_t>(kFrameToSprite[a.frame & 15])),
                                    page);
            DrawForeground(x, y, page, a.layer);
        }
    }
    prev_shown_ = static_cast<std::uint32_t>(e_.shown + e_.scroll);
    prev_draw_ = static_cast<std::uint32_t>(e_.draw + e_.scroll);
    prev_clean_ = static_cast<std::uint32_t>(e_.clean + e_.scroll);
}

// 0x00011468
void Field::RestoreActors() {
    if (actors_.empty() && people_.empty()) {
        return;
    }
    for (Person& p : people_) {
        if (p.drawn_x > 0 && p.drawn_x < 0x148 && p.drawn_y > 0 && p.drawn_y < 0xD0) {
            video::CopyRectWrapSource(e_.Vga(), p.drawn_x, p.drawn_y, 0x18, 0x18, restore_to_, restore_src_);
        }
        p.drawn_x = pan_px_ + (p.px - last_scroll_x_ * 8 - sub_x_) + 0x10;
        p.drawn_y = p.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
    }
    for (Actor& a : actors_) {
        if (a.drawn_x > 0 && a.drawn_x < 0x148 && a.drawn_y > 0 && a.drawn_y < 0xD0) {
            video::CopyRectWrapSource(e_.Vga(), a.drawn_x, a.drawn_y, 0x18, 0x18, restore_to_, restore_src_);
        }
        a.drawn_x = a.px - last_scroll_x_ * 8 - sub_x_ + pan_px_ + 0x10;
        a.drawn_y = a.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
    }
    restore_from_ = prev_shown_;
    restore_to_ = prev_draw_;
    restore_src_ = prev_clean_;
}

// 0x00011328: 걷는 배우의 프레임을 한 단계 넘긴다.
void Field::StepActorFrames() {
    for (Actor& a : actors_) {
        if (a.animate != 1) {
            continue;
        }
        ++a.frame;
        switch (a.dir) {
            case 1: if (a.frame > 3) a.frame = 0; break;
            case 2: case 3: case 6: if (a.frame < 4 || a.frame > 7) a.frame = 4; break;
            case 4: if (a.frame < 8 || a.frame > 11) a.frame = 8; break;
            case 8: case 9: case 12: if (a.frame < 12 || a.frame > 15) a.frame = 12; break;
            default: break;
        }
    }
}

// 0x00010810: 배우를 방향대로 속도만큼 옮긴다. 화면이 멈춰 있으면(dir == 0) 한 칸 진행을 여기서 센다.
void Field::MoveActors(int scroll_dir) {
    for (Actor& a : actors_) {
        const int v = a.speed;
        switch (a.dir) {
            case 1: a.py -= v; break;
            case 2: a.px += v; break;
            case 3: a.px += v; a.py -= v; break;
            case 4: a.py += v; break;
            case 6: a.px += v; a.py += v; break;
            case 8: a.px -= v; break;
            case 9: a.px -= v; a.py -= v; break;
            case 12: a.px -= v; a.py += v; break;
            default: break;
        }
    }
    if (scroll_dir == 0) {
        step_ += speed_;
        if (step_ > 7) {
            step_ = 0;
            moving_ = 0;
            sub_x_ = 0;
            sub_y_ = 0;
            last_scroll_x_ = scroll_x_;
            last_scroll_y_ = scroll_y_;
        }
    }
}

// 0x00011B20: 주인공을 목표 스크롤·화면 위치까지 걸어가게 한다.
void Field::WalkPlayerTo(int target_scroll_x, int target_scroll_y, int target_x, int target_y) {
    for (bool walking = true; walking;) {
        held_ = dir_;
        if (step_ == 0) {
            if (last_scroll_x_ < target_scroll_x || player_x_ < target_x) dir_ = 2;
            else if (target_scroll_x < last_scroll_x_ || target_x < player_x_) dir_ = 8;
            else if (last_scroll_y_ < target_scroll_y || player_y_ < target_y) dir_ = 4;
            else if (target_scroll_y < last_scroll_y_ || target_y < player_y_) dir_ = 1;
            else {
                dir_ = 0;
                walking = false;
            }
            CheckMove();
            UpdateWalkFrame();
            ChooseSpriteMove();
        }
        if (sprite_move_ != 0) {
            SpriteMoveStep();
        }
        CheckBob();
        UpdatePeople();
        ScrollMove(dir_);
        UpdateTileAnimation();
        DrawSprites();
        FlipPanned();
        RestoreSprites();
    }
}

// 0x00010A54
void Field::AutoAnimation(int index, bool fade, int music) {
    const int saved_speed = speed_;
    AdoptMusicVar();
    const bool music_changed = music_ != music;
    SetMusicNumber(music);
    if (fade) {
        active_ = false;
        for (int step = 64; step >= 0; --step) {
            if (e_.faded_in) {
                e_.SetDacFraction(step, 64);
                if (step % 8 == 0) {
                    e_.Clock().WaitRetrace();  // 03-engine.md 3절과 같은 이유
                }
            }
        }
        e_.faded_in = false;
    }
    if (music_changed) {
        e_.PlayMusic(music);
    }

    char path[32];
    std::snprintf(path, sizeof(path), ".\\DATA\\autoani.%03d", index);
    const std::vector<std::uint8_t> file = e_.ReadOrThrow(path);
    if (file.size() < 20 || static_cast<int>(formats::ReadU32(file, 0)) != area_) {
        throw EngineError(std::string("AUTOANI area mismatch: ") + path);  // 원본도 여기서 멈춘다
    }
    const int map = static_cast<int>(formats::ReadU32(file, 4));
    const int scroll_x = static_cast<int>(formats::ReadU32(file, 8));
    const int scroll_y = static_cast<int>(formats::ReadU32(file, 12));
    const int set_count = static_cast<int>(formats::ReadU32(file, 16));
    std::size_t p = 20;
    std::vector<int> sets;
    for (int i = 0; i < set_count; ++i, p += 4) {
        sets.push_back(static_cast<int>(formats::ReadU32(file, p)));
    }
    actor_sprites_.clear();
    for (int s : sets) {
        actor_sprites_.push_back(LoadPeopleSet(s));
    }
    actors_.clear();
    auto byte = [&](std::size_t at) -> int { return at < file.size() ? file[at] : 0; };
    // 'S' 다음에서 시작, '/' 다음을 돌려준다. 원본은 배우 기록을 같은 칸에 덮어쓰기만 하고 나머지 값
    // (지난번에 그린 자리, 방향, 속도 등)은 그대로 둔다. 그래서 다음 프레임에 지난 자리가 지워진다.
    // 목록을 비우고 새로 만들면 그 자리가 사라져, 연출 도중 빠진 배우(환영의 숲에서 쓰러지는 로파니)가
    // 한쪽 페이지에 남아 깜빡였다.
    auto read_actors = [&]() {
        std::vector<Actor> old = std::move(actors_);
        actors_.clear();
        while (p < file.size() && file[p] != '/') {
            const std::size_t k = actors_.size();
            Actor a = k < old.size() ? old[k] : Actor{};
            a.slot = file[p];
            a.tx = static_cast<int>(formats::ReadU32(file, p + 1));
            a.ty = static_cast<int>(formats::ReadU32(file, p + 5));
            a.px = a.tx * 8;
            a.py = a.ty * 8;
            a.frame = file[p + 9];
            actors_.push_back(a);
            p += 10;
        }
        ++p;
    };
    auto read_moves = [&]() {  // 'M' 다음에서 시작
        for (Actor& a : actors_) {
            a.slot = byte(p);
            a.dir = byte(p + 1);
            a.animate = byte(p + 2);
            a.frame = byte(p + 3);
            a.speed = byte(p + 4);
            a.layer = byte(p + 5);
            p += 6;
        }
        ++p;
    };
    int scroll_dir = 0;  // local_14
    // 머리 뒤: '/' 하나, 그다음 S, L, M 이 순서대로 있을 수 있다.
    if (byte(p + 1) == 'S') {
        p += 2;
        read_actors();
    } else {
        ++p;
    }
    if (byte(p) == 'L') {
        scroll_dir = byte(p + 1);
        speed_ = byte(p + 2);
        p += 4;
    }
    if (byte(p) == 'M') {
        ++p;
        read_moves();
    }

    if (!fade) {
        // 주인공을 배우 0 자리까지 걸려 보내고, 배우 0 이 그 모습을 이어받는다.
        if (!actors_.empty()) {
            const int tx = actors_[0].px - scroll_x * 8 - sub_x_ + pan_px_ + 0x10;
            const int ty = actors_[0].py - scroll_y * 8 - sub_y_ + 0x10;
            WalkPlayerTo(scroll_x, scroll_y, tx, ty);
            actors_[0].drawn_x = tx;
            actors_[0].drawn_y = ty;
        }
        auto_mode_ = true;
    } else {
        LoadMap(map);
        LoadPeopleSprites();
        DrawScreen(scroll_x, scroll_y);
        auto_mode_ = true;
        StepActorFrames();
        UpdatePeople();
        UpdateTileAnimation();
        DrawCurrent();
        e_.Flip();
        RestoreCurrent();
        for (int step = 0; step <= 64; ++step) {
            if (!e_.faded_in) {
                e_.SetDacFraction(step, 64);
                if (step % 8 == 0) {
                    e_.Clock().WaitRetrace();
                }
            }
        }
        e_.faded_in = true;
        active_ = true;
    }

    for (bool running = true; running && p < file.size();) {
        const int op = file[p++];
        switch (op) {
            case 'C':
                if (vm_) {
                    vm_->Run(static_cast<std::uint16_t>(byte(p)));
                }
                ++p;
                break;
            case 'E':
                if (!fade && !actors_.empty()) {
                    const Actor& a = actors_[0];
                    player_x_ = a.px - last_scroll_x_ * 8 - sub_x_ + pan_px_ + 0x10;
                    player_y_ = a.py - last_scroll_y_ * 8 - sub_y_ + 0x10;
                    drawn_x_ = a.drawn_x;
                    drawn_y_ = a.drawn_y;
                    bob_ = 0;
                    dir_ = 0;
                    frame_ = a.frame;
                }
                running = false;
                break;
            case 'F':
                e_.PlaySfx(byte(p));
                ++p;
                break;
            case 'G':
                StepActorFrames();
                do {
                    UpdatePeople();
                    MoveActors(scroll_dir);
                    ScrollMove(scroll_dir);
                    UpdateTileAnimation();
                    DrawActors();
                    FlipPanned();
                    RestoreActors();
                } while (step_ != 0);
                ++p;  // 원본은 G 다음 한 바이트를 건너뛴다
                break;
            case 'L':
                scroll_dir = byte(p);
                speed_ = byte(p + 1);
                p += 3;
                break;
            case 'M':
                read_moves();
                break;
            case 'S':
                read_actors();
                break;
            default:
                break;  // '/' 구분자 등
        }
    }

    auto_mode_ = false;
    if (!fade) {
        DrawSprites();
        e_.Flip();
        RestoreActors();
    } else {
        active_ = false;
    }
    actors_.clear();
    actor_sprites_.clear();
    speed_ = saved_speed;
}

}  // namespace protocoss::game

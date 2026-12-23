// 필드: 주인공 입력, 충돌, 이동, 스크롤.
//
// 방향 값: 1 위, 2 오른쪽, 4 아래, 8 왼쪽, 3·6·9·12 는 비탈에서 생기는 대각선.
// 주인공이 화면 가운데(0xA0, 0x68)에 있고 맵이 더 움직일 수 있으면 화면이 스크롤하고,
// 그렇지 않으면(맵 가장자리) 주인공 스프라이트가 움직인다 (sprite_move_).
#include "game/field.h"

#include "core/input/keyboard.h"
#include "game/engine.h"
#include "game/script_vm.h"

namespace protocoss::game {

namespace {

constexpr int kCenterX = 0xA0;
constexpr int kCenterY = 0x68;
constexpr int kSfxStep = 6;
constexpr int kWrap = 0xFFC0;
constexpr int kRotateAt = 0xB2BF;

// 픽셀 패닝 값 (패닝 레지스터 값 = 픽셀 x 2). 칸 안의 진행(0~8)으로 고른다. (0x00026280, 0x00026292)
constexpr int kPanLeft1[9] = {6, 4, 2, 0, 6, 4, 2, 0, 6};
constexpr int kPanLeft2[9] = {4, 0, 0, 0, 4, 0, 0, 0, 4};
constexpr int kPanRight1[9] = {2, 4, 6, 0, 2, 4, 6, 0, 2};
constexpr int kPanRight2[9] = {4, 0, 0, 0, 4, 0, 0, 0, 4};

}  // namespace

// 0x000232B4: 방향키 넷 중 하나. 누르고 있던 키를 우선하고, 반대 방향을 함께 누르면 멈춘다.
int Field::ReadDirection() {
    auto& kb = e_.Keyboard();
    const bool up = kb.Down(input::scan::kUp), down = kb.Down(input::scan::kDown);
    const bool left = kb.Down(input::scan::kLeft), right = kb.Down(input::scan::kRight);
    int r = 0;
    // 누르고 있던 방향마다: (반대, 확인 순서 3개, 자신)
    auto follow = [&](bool opposite, bool k1, int v1, bool k2, int v2, bool self_key, int self) {
        if (opposite) {
            r = 0;
        } else if (k1) {
            r = v1;
        } else if (k2) {
            r = v2;
        } else if (self_key) {
            r = self;
        } else {
            held_ = 0;
            r = 0;
        }
        if (!self_key) {
            held_ = r;
        }
    };
    switch (held_) {
        case 0:
            r = up ? 1 : down ? 4 : left ? 8 : right ? 2 : 0;
            held_ = r;
            break;
        case 1: follow(down, left, 8, right, 2, up, 1); break;
        case 2: follow(left, up, 1, down, 4, right, 2); break;
        case 4: follow(up, left, 8, right, 2, down, 4); break;
        case 8: follow(right, up, 1, down, 4, left, 8); break;
        default: break;
    }
    return r;
}

// 0x0001F350: 걷기 프레임. 멈추면 그 방향의 첫 프레임으로.
void Field::UpdateWalkFrame() {
    if (dir_ == 0) {
        if (frame_ < 4) {
            frame_ = 0;
        } else if (frame_ < 8) {
            frame_ = 4;
        } else if (frame_ < 12) {
            frame_ = 8;
        } else if (frame_ < 16) {
            frame_ = 12;
        }
        return;
    }
    ++frame_;
    switch (dir_) {
        case 1:
            if (frame_ > 3) frame_ = 0;
            break;
        case 2: case 3: case 6:
            if (frame_ < 4 || frame_ > 7) frame_ = 4;
            break;
        case 4:
            if (frame_ < 8 || frame_ > 11) frame_ = 8;
            break;
        case 8: case 9: case 12:
            if (frame_ < 12 || frame_ > 15) frame_ = 12;
            break;
        default:
            break;
    }
}

// 0x00020C10: 가려는 칸에 발 트리거(칸 +2 비트 0x08)가 있으면 그 스크립트를 실행한다.
void Field::CheckStepTrigger() {
    const int ix = (player_x_ >> 3) + scroll_x_;
    int x = ix - 1;
    int y = scroll_y_ + (player_y_ >> 3);
    switch (dir_) {
        case 1: --y; break;
        case 2: x = ix + 1; break;
        case 4: ++y; break;
        case 8: x = ix - 3; break;
        default: break;
    }
    if (CellByte(Row(y) + x, 2) & 0x08) {
        const int t = FindTrigger(x, y);
        if (t >= 0 && vm_) {
            vm_->Run(static_cast<std::uint16_t>(t));
        }
    }
}

// 0x00023154
void Field::CheckMove() {
    CheckSlope();
    CheckCollision();
    switch (dir_) {
        case 1: if (player_y_ == 0x10) { dir_ = 0; frame_ = 0; } break;
        case 2: if (player_x_ == 0x138) { dir_ = 0; frame_ = 4; } break;
        case 4: if (player_y_ == 0xC0) { dir_ = 0; frame_ = 8; } break;
        case 8: if (player_x_ == 0x10) { dir_ = 0; frame_ = 12; } break;
        default: break;
    }
}

// 0x000210F4: 옆으로 가다 비탈 칸(+1 비트 0x80: 위로, +2 비트 0x01: 아래로)을 만나면 대각선으로 바꾼다.
void Field::CheckSlope() {
    const int ix = (player_x_ >> 3) + scroll_x_ - 1;
    const int iy = scroll_y_ + (player_y_ >> 3);
    if (dir_ == 2 || dir_ == 8) {
        const int idx = ix + Row(iy) + (dir_ == 2 ? 1 : -1);
        if (CellByte(idx, 1) & 0x80) {
            dir_ = dir_ == 2 ? 3 : 9;
            if (step_ == 0) e_.PlaySfx(kSfxStep);
        } else if (CellByte(idx, 2) & 0x01) {
            dir_ = dir_ == 2 ? 6 : 12;
            if (step_ == 0) e_.PlaySfx(kSfxStep);
        }
    }
}

// 0x0001FD84: 앞의 인물과 벽(높이 층별)을 확인한다.
void Field::CheckCollision() {
    const int ix = (player_x_ >> 3) + scroll_x_;
    const int base = ix - 2;
    const int iy = scroll_y_ + (player_y_ >> 3);

    for (const Person& p : people_) {
        switch (dir_) {
            case 1:
                if (ix - 4 <= p.tx && p.tx <= ix && iy - 3 == p.ty) { dir_ = 0; frame_ = 0; }
                break;
            case 2:
                if (ix + 1 == p.tx && iy - 2 == p.ty) { dir_ = 0; frame_ = 4; }
                break;
            case 4:
                if (ix - 4 <= p.tx && p.tx + 1 <= ix && iy - 1 == p.ty) { dir_ = 0; frame_ = 8; }
                break;
            case 8:
                if (ix - 5 == p.tx && iy - 2 == p.ty) { dir_ = 0; frame_ = 12; }
                break;
            default:
                break;
        }
    }

    auto blocks = [&](int idx, int layer) { return BlockedOnLayer(idx, layer); };
    auto trans = [&](int idx) { return (CellByte(idx, 3) & 0x08) != 0; };
    // 현재 층에서 다른 두 층을 원본의 순서대로 시도한다.
    auto other_layers = [&](int layer, int (&out)[2]) {
        if (layer == 0) { out[0] = 1; out[1] = 2; }
        else if (layer == 1) { out[0] = 0; out[1] = 2; }
        else { out[0] = 0; out[1] = 1; }
    };
    // 막힌 경우: target 칸이 다른 층을 허락하고 trans_idx 칸이 전환 칸이면 층을 바꾸고, 아니면 멈춘다.
    auto resolve = [&](int target, int trans_idx, int stop_frame) {
        int others[2];
        other_layers(layer_, others);
        for (int l : others) {
            if (blocks(target, l) && trans(trans_idx)) {
                layer_ = l;
                return;
            }
        }
        dir_ = 0;
        frame_ = stop_frame;
    };
    // 대각선: 막힘 확인 없이 층 전환만 한다.
    auto diagonal = [&](int target, int trans_idx) {
        int others[2];
        other_layers(layer_, others);
        for (int l : others) {
            if (blocks(target, l) && trans(trans_idx)) {
                layer_ = l;
                return;
            }
        }
    };

    if (layer_ > 2) {
        return;
    }
    switch (dir_) {
        case 1: case 4: {  // 위/아래: 앞줄 3칸을 차례로 본다. 층 판정은 현재 칸으로 한다.
            int ahead = base + Row(dir_ == 1 ? iy - 1 : iy + 1);
            const int current = base + Row(iy) + 1;
            for (int i = 0; i < 3; ++i, ++ahead) {
                if (blocks(ahead, layer_)) {
                    resolve(current, current, dir_ == 1 ? 0 : 8);
                    break;
                }
            }
            break;
        }
        case 2: {
            const int a = base + Row(iy) + 3, b = base + Row(iy) + 2;
            if (blocks(a, layer_)) resolve(a, b, 4);
            break;
        }
        case 8: {
            const int a = base + Row(iy) - 1, b = base + Row(iy);
            if (blocks(a, layer_)) resolve(a, b, 12);
            break;
        }
        case 3: case 6:
            diagonal(base + Row(iy) + 3, base + Row(iy) + 2);
            break;
        case 9: case 12:
            diagonal(base + Row(iy) - 1, base + Row(iy));
            break;
        default:
            break;
    }
}

// 0x00021A7C: 스크롤 대신 스프라이트를 움직여야 하는 경우를 고른다 (1~16).
void Field::ChooseSpriteMove() {
    const bool cx = player_x_ == kCenterX, cy = player_y_ == kCenterY;
    const int sx = scroll_x_, sy = scroll_y_, mx = max_scroll_x_, my = max_scroll_y_;
    switch (dir_) {
        case 1:
            if (!cy || sy == 0) sprite_move_ = 13;
            break;
        case 2:
            if (!cx || sx == mx) sprite_move_ = 14;
            break;
        case 4:
            if (!cy || sy == my) sprite_move_ = 15;
            break;
        case 8:
            if (!cx || sx == 0) sprite_move_ = 16;
            break;
        case 3:  // 오른쪽 위
            if (sy < 1 || mx <= sx || !cx || !cy) {
                if (sy >= 1 && sx == mx) {
                    sprite_move_ = cy ? 1 : 9;
                } else if (sy == 0 && sx < mx) {
                    sprite_move_ = cx ? 8 : 9;
                } else if (sy == 0 && sx == mx) {
                    if (player_y_ > 0x10 && player_x_ < 0x138) sprite_move_ = 9;
                } else if (sy > 0 && sx < mx) {
                    if (cx && !cy) sprite_move_ = 8;
                    else if (!cx && !cy) sprite_move_ = 9;
                    else if (!cx && cy) sprite_move_ = 1;
                }
            }
            break;
        case 6:  // 오른쪽 아래
            if (my <= sy || mx <= sx || !cx || !cy) {
                if (sy < my && sx == mx) {
                    sprite_move_ = cy ? 3 : 11;
                } else if (sy == my && sx < mx) {
                    sprite_move_ = cx ? 7 : 11;
                } else if (sy == my && sx == mx) {
                    if (player_y_ < 0xC0 && player_x_ < 0x138) sprite_move_ = 11;
                } else if (sy < my && sx < mx) {
                    if (cx && !cy) sprite_move_ = 7;
                    else if (!cx && !cy) sprite_move_ = 11;
                    else if (!cx && cy) sprite_move_ = 3;
                }
            }
            break;
        case 9:  // 왼쪽 위
            if (sy < 1 || sx < 1 || !cx || !cy) {
                if (sy >= 1 && sx == 0) {
                    sprite_move_ = cy ? 2 : 10;
                } else if (sy == 0 && sx > 0) {
                    sprite_move_ = cx ? 5 : 10;
                } else if (sy == 0 && sx == 0) {
                    if (player_y_ > 0x10 && player_x_ > 0x10) sprite_move_ = 10;
                } else if (sy > 0 && sx > 0) {
                    if (cx && !cy) sprite_move_ = 5;
                    else if (!cx && !cy) sprite_move_ = 10;
                    else if (!cx && cy) sprite_move_ = 2;
                }
            }
            break;
        case 12:  // 왼쪽 아래
            if (my <= sy || sx < 1 || !cx || !cy) {
                if (sy < my && sx == 0) {
                    sprite_move_ = cy ? 4 : 12;
                } else if (sy == my && sx > 0) {
                    sprite_move_ = cx ? 6 : 12;
                } else if (sy == my && sx == 0) {
                    if (player_y_ < 0xC0 && player_x_ > 0x10) sprite_move_ = 12;
                } else if (sy < my && sx > 0) {
                    if (cx && !cy) sprite_move_ = 6;
                    else if (!cx && !cy) sprite_move_ = 12;
                    else if (!cx && cy) sprite_move_ = 4;
                }
            }
            break;
        default:
            break;
    }
    if (sprite_move_ != 0) {
        dir_ = 0;
    }
}

// 0x00022300: 스프라이트 이동 한 프레임. 1~8 은 한 축을 스크롤하면서 다른 축으로 스프라이트를 움직인다.
void Field::SpriteMoveStep() {
    auto done = [&](bool reset_sub) {
        sprite_move_ = 0;
        step_ = 0;
        if (reset_sub) {
            sub_y_ = 0;
            sub_x_ = 0;
        }
        last_scroll_x_ = scroll_x_;
        last_scroll_y_ = scroll_y_;
    };
    const int v = speed_;
    switch (sprite_move_) {
        case 1: case 2:  // 위로 스크롤 + 오른쪽/왼쪽
            if (step_ == 0) --scroll_y_;
            ScrollUp();
            player_x_ += sprite_move_ == 1 ? v : -v;
            step_ += v;
            if (step_ == 8) { done(true); DrawRowStrip(8, scroll_y_ - 1); }
            break;
        case 3: case 4:  // 아래로 스크롤 + 오른쪽/왼쪽
            if (step_ == 0) ++scroll_y_;
            ScrollDown();
            player_x_ += sprite_move_ == 3 ? v : -v;
            step_ += v;
            if (step_ == 8) { done(true); DrawRowStrip(0xD8, scroll_y_ + 0x19); }
            break;
        case 5: case 6:  // 왼쪽 스크롤 + 위/아래
            if (step_ == 0) --scroll_x_;
            ScrollLeft();
            player_y_ += sprite_move_ == 5 ? -v : v;
            step_ += v;
            if (step_ == 8) { done(true); DrawColumnStrip(8, scroll_x_ - 1); }
            break;
        case 7: case 8:  // 오른쪽 스크롤 + 아래/위
            if (step_ == 0) ++scroll_x_;
            ScrollRight();
            player_y_ += sprite_move_ == 7 ? v : -v;
            step_ += v;
            if (step_ == 8) { done(true); DrawColumnStrip(0x150, scroll_x_ + 0x28); }
            break;
        case 9: player_x_ += v; player_y_ -= v; step_ += v; if (step_ == 8) done(false); break;
        case 10: player_x_ -= v; player_y_ -= v; step_ += v; if (step_ == 8) done(false); break;
        case 11: player_x_ += v; player_y_ += v; step_ += v; if (step_ == 8) done(false); break;
        case 12:
            player_x_ -= v; player_y_ += v; step_ += v;
            if (step_ == 8) { e_.PlaySfx(kSfxStep); done(false); }  // 원본도 이 경우에만 소리를 낸다
            break;
        case 13: player_y_ -= v; step_ += v; if (step_ == 8) done(false); break;
        case 14: player_x_ += v; step_ += v; if (step_ == 8) done(false); break;
        case 15: player_y_ += v; step_ += v; if (step_ == 8) done(false); break;
        case 16: player_x_ -= v; step_ += v; if (step_ == 8) done(false); break;
        default: break;
    }
}

// 0x00022E60: 계단 칸(+2 비트 0x02)에서 스프라이트를 2픽셀 들썩이고 발소리를 낸다.
void Field::CheckBob() {
    const int idx = (player_x_ >> 3) + scroll_x_ - 1 + Row(scroll_y_ + (player_y_ >> 3));
    const bool stair = (CellByte(idx, 2) & 0x02) != 0;
    auto bob = [&](int value) {
        if (stair) {
            bob_ = value;
            if (step_ == 1) e_.PlaySfx(kSfxStep);
        }
    };
    switch (dir_) {
        case 1: case 3: case 9: bob(-2); break;
        case 4: case 6: case 12: bob(2); break;
        default: break;
    }
    switch (sprite_move_) {
        case 1: case 2: case 5: case 8: case 9: case 10: case 13: bob(-2); break;
        case 3: case 4: case 6: case 7: case 11: case 12: case 15: bob(2); break;
        default: break;
    }
    if (step_ > 3) {
        bob_ = 0;
    }
}

// 0x000243A0
void Field::UpdatePlayer() {
    if (step_ == 0) {
        dir_ = ReadDirection();
        UpdateWalkFrame();
        CheckStepTrigger();
        CheckMove();
        ChooseSpriteMove();
    }
    if (sprite_move_ != 0) {
        SpriteMoveStep();
    }
    CheckBob();
}

// 0x00026674: 화면 스크롤 한 프레임.
void Field::ScrollMove(int dir) {
    if (step_ == 0) {
        bool ok = false;
        switch (dir) {
            case 1: ok = scroll_y_ > 0; if (ok) --scroll_y_; break;
            case 2: ok = scroll_x_ < max_scroll_x_; if (ok) ++scroll_x_; break;
            case 4: ok = scroll_y_ < max_scroll_y_; if (ok) ++scroll_y_; break;
            case 8: ok = scroll_x_ > 0; if (ok) --scroll_x_; break;
            case 3:
                ok = scroll_y_ > 0; if (ok) --scroll_y_;
                if (ok) { ok = scroll_x_ < max_scroll_x_; if (ok) ++scroll_x_; }
                break;
            case 6:
                ok = scroll_x_ < max_scroll_x_; if (ok) ++scroll_x_;
                if (ok) { ok = scroll_y_ < max_scroll_y_; if (ok) ++scroll_y_; }
                break;
            case 9:
                ok = scroll_x_ > 0; if (ok) --scroll_x_;
                if (ok) { ok = scroll_y_ >= 1; if (ok) --scroll_y_; }
                break;
            case 12:
                ok = scroll_y_ < max_scroll_y_; if (ok) ++scroll_y_;
                if (ok) { ok = scroll_x_ >= 1; if (ok) --scroll_x_; }
                break;
            default: break;
        }
        moving_ = ok ? 1 : 0;
    }
    if (!moving_) {
        return;
    }
    switch (dir) {
        case 1: ScrollUp(); break;
        case 2: ScrollRight(); break;
        case 3: ScrollUp(); ScrollRight(); break;
        case 4: ScrollDown(); break;
        case 6: ScrollRight(); ScrollDown(); break;
        case 8: ScrollLeft(); break;
        case 9: ScrollLeft(); ScrollUp(); break;
        case 12: ScrollDown(); ScrollLeft(); break;
        default: break;
    }
    step_ += speed_;
    if (step_ > 7) {
        step_ = 0;
        moving_ = 0;
        sub_x_ = 0;
        sub_y_ = 0;
        last_scroll_x_ = scroll_x_;
        last_scroll_y_ = scroll_y_;
        FinishScrollStep(dir);
    }
}

// 0x00027118: 페이지 시작을 줄 단위로 올린다 (원형 버퍼).
void Field::ScrollUp() {
    const int d = speed_ * 88;
    sub_y_ -= speed_;
    e_.shown -= d;
    e_.draw -= d;
    e_.clean -= d;
    if (e_.shown + e_.scroll < 1) e_.shown += kWrap;
    else if (e_.draw + e_.scroll < 1) e_.draw += kWrap;
    else if (e_.clean + e_.scroll < 1) e_.clean += kWrap;
    RotatePagesIfNeeded();
}

// 0x00026324
void Field::ScrollDown() {
    const int d = speed_ * 88;
    sub_y_ += speed_;
    e_.shown += d;
    e_.draw += d;
    e_.clean += d;
    if (e_.clean + e_.scroll > kWrap - 1) e_.clean -= kWrap;
    RotatePagesIfNeeded();
}

// 0x00026574: 픽셀 패닝을 바꾸다가 4픽셀이 차면 시작 주소를 1바이트 옮긴다.
void Field::ScrollRight() {
    if (speed_ == 2) {
        pan_ = kPanRight2[step_];
        if (pan_ == 0) ++e_.scroll;
    } else if (speed_ == 4) {
        pan_ = 0;
        ++e_.scroll;
    } else if (speed_ == 8) {
        pan_ = 0;
        e_.scroll += 2;
    } else {
        pan_ = kPanRight1[step_];
        if (pan_ == 0) ++e_.scroll;
    }
    sub_x_ += speed_;
    pan_px_ = pan_ >> 1;
    if (e_.clean + e_.scroll > kWrap - 1) e_.clean -= kWrap;
    RotatePagesIfNeeded();
}

// 0x00026440
void Field::ScrollLeft() {
    if (speed_ == 2) {
        pan_ = kPanLeft2[step_];
        if (pan_ == 4) --e_.scroll;
    } else if (speed_ == 4) {
        pan_ = 0;
        --e_.scroll;
    } else if (speed_ == 8) {
        pan_ = 0;
        e_.scroll -= 2;
    } else {
        pan_ = kPanLeft1[step_];
        if (pan_ == 6) --e_.scroll;
    }
    sub_x_ -= speed_;
    pan_px_ = pan_ >> 1;
    if (e_.shown + e_.scroll < 1) e_.shown += kWrap;
    else if (e_.draw + e_.scroll < 1) e_.draw += kWrap;
    else if (e_.clean + e_.scroll < 1) e_.clean += kWrap;
    RotatePagesIfNeeded();
}

// 0x000262A4: 페이지가 원형 버퍼 끝에 가까우면 깨끗한 배경 페이지와 역할을 바꾼다.
void Field::RotatePagesIfNeeded() {
    if (e_.draw + e_.scroll > kRotateAt) {
        std::swap(e_.draw, e_.clean);
        restore_src_ = restore_from_;
    }
    if (e_.shown + e_.scroll > kRotateAt) {
        std::swap(e_.shown, e_.clean);
    }
}

// 0x000269F8: 한 칸 스크롤이 끝나면 새로 드러난 줄·열을 그린다.
void Field::FinishScrollStep(int dir) {
    const bool top = dir == 1 || dir == 3 || dir == 9;
    const bool bottom = dir == 4 || dir == 6 || dir == 12;
    const bool right = dir == 2 || dir == 3 || dir == 6;
    const bool left = dir == 8 || dir == 9 || dir == 12;
    // 원본의 그리는 순서를 지킨다.
    if (dir == 6 || dir == 12) {
        if (right) DrawColumnStrip(0x150, scroll_x_ + 0x28);
        if (left) DrawColumnStrip(8, scroll_x_ - 1);
        DrawRowStrip(0xD8, scroll_y_ + 0x19);
        return;
    }
    if (top) DrawRowStrip(8, scroll_y_ - 1);
    if (bottom) DrawRowStrip(0xD8, scroll_y_ + 0x19);
    if (right) DrawColumnStrip(0x150, scroll_x_ + 0x28);
    if (left) DrawColumnStrip(8, scroll_x_ - 1);
}

}  // namespace protocoss::game

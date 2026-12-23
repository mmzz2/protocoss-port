#include "game/screen_warp.h"

#include <algorithm>
#include <cstdlib>

namespace protocoss::game {

namespace {

// 0x00024940(n, EDX, EBX, ECX, p5..p9) 는 [0]=EDX [4]=EBX [1]=ECX [5]=p5 [2]=p6 [6]=p7 [3]=p8 [7]=p9 에 넣는다.
// 아래 표는 그 결과를 [0]..[7] 순으로 적은 것이다.
constexpr int kShatter[4][8] = {  // 0x00024E94
    {0x40, 0xA0, 0x60, 0, 0x40, 0, 0x24, 100},
    {0xA0, 0xFF, 0x13F, 0xE0, 0, 0x40, 100, 0x24},
    {0, 0x60, 0xA0, 0x40, 100, 0xA4, 199, 0x87},
    {0xE0, 0x13F, 0xE1, 0xA0, 0xA4, 100, 0x87, 199},
};
constexpr int kWhole[4][8] = {  // 0x00024DE4
    {0, 0xA0, 0xA0, 0, 0, 0, 100, 100},
    {0xA0, 0x13F, 0x13F, 0xA0, 0, 0, 100, 100},
    {0, 0xA0, 0xA0, 0, 100, 100, 200, 200},
    {0xA0, 0x13F, 0x13F, 0xA0, 100, 100, 200, 200},
};

}  // namespace

void ScreenWarp::Grab(const video::Vga& vga, std::uint32_t page) {
    const int at[4][2] = {{0x10, 0x10}, {0xB0, 0x10}, {0x10, 0x74}, {0xB0, 0x74}};
    for (int n = 0; n < 4; ++n) {
        auto& px = q_[static_cast<std::size_t>(n)].pixels;
        for (int row = 0; row < 100; ++row) {
            for (int col = 0; col < 160; ++col) {
                const int x = at[n][0] + col;
                const int y = at[n][1] + row;
                px[static_cast<std::size_t>(row * 160 + col)] =
                    vga.At(page + static_cast<std::uint32_t>(y * 88 + (x >> 2)), x & 3);
            }
        }
    }
}

void ScreenWarp::SetShatter() {
    for (int n = 0; n < 4; ++n) {
        std::copy(kShatter[n], kShatter[n] + 8, q_[static_cast<std::size_t>(n)].v);
    }
}

void ScreenWarp::SetWhole() {
    for (int n = 0; n < 4; ++n) {
        std::copy(kWhole[n], kWhole[n] + 8, q_[static_cast<std::size_t>(n)].v);
    }
}

void ScreenWarp::RenderAll() {
    Render(0, 0);
    Render(1, 1);
    Render(2, 1);
    Render(3, 0);
}

// 0x000249C8: 조각 하나. 왼쪽 위 ([0],[4]) 에서 [3],[7] 로 가는 선을 따라 줄마다 기울고,
// 위 모서리 ([4]→[5]) 와 아래 모서리 ([7]→[6]) 사이를 세로로 늘인다. dir 1 이면 오른쪽으로 기운다.
// 너무 납작하면 (폭 0x3F 이상이고 높이 0x27 이하) 그리지 않고 false.
bool ScreenWarp::Render(int n, int dir) {
    const int* v = q_[static_cast<std::size_t>(n)].v;
    const auto& src = q_[static_cast<std::size_t>(n)].pixels;
    int w = (v[3] - v[0]) + 1;
    int h = (v[7] - v[4]) + 1;
    const int sx = w > 0 ? 1 : w == 0 ? 0 : -1;
    const int sy = h > 0 ? 1 : h == 0 ? 0 : -1;
    w = std::abs(w);
    h = std::abs(h);
    const int len = std::max(w, h);
    int ex = 0, ey = 0;
    int px = v[0], py = v[4];
    for (int k = 0; k <= len && k < 320; ++k) {
        path_x_[static_cast<std::size_t>(k)] = px;
        path_y_[static_cast<std::size_t>(k)] = py;
        ex += w;
        ey += h;
        if (len <= ex) {
            ex -= len;
            px += sx;
        }
        if (len <= ey) {
            ey -= len;
            py += sy;
        }
    }
    if (!(w < 0x3F || h > 0x27)) {
        return false;
    }
    const int step = dir == 1 ? 1 : -1;
    int x = v[0];
    int y = v[4];
    int height = v[7] - v[4];
    const int width = v[1] - v[0];
    const int top_d = v[5] - v[4];
    const int bottom_d = v[6] - v[7];
    const int src_w = (v[1] - v[0]) + 1;
    int src_col = 0;  // 원본은 16비트로 자른다
    int col_acc = 0, top_acc = 0, bottom_acc = 0;
    for (int c = 0; c < width; ++c) {
        int s = src_col & 0xFFFF;
        int rows = height;
        if (200 < y + height) {
            rows = 200 - y;
        }
        int at = y * 320 + x;
        int row_acc = 0;
        for (int r = 0; r < rows; ++r) {
            if (at >= 0 && at < 64000 && s >= 0 && s < 16000) {
                canvas_[static_cast<std::size_t>(at)] = src[static_cast<std::size_t>(s)];
            }
            if (height > 0) {
                for (; row_acc < 100; row_acc += height) {
                    s += 0xA0;
                }
            }
            row_acc -= 100;
            const std::size_t k = static_cast<std::size_t>(std::clamp(r, 0, 318));
            at += std::abs(path_x_[k + 1] - path_x_[k]) * step;
            if (path_y_[k + 1] != path_y_[k]) {
                at += 320;
            }
        }
        ++x;
        top_acc += std::abs(top_d);
        while (width <= top_acc) {
            top_acc -= width;
            if (top_d < 1) {
                --y;
                ++height;
            } else {
                ++y;
                --height;
            }
        }
        bottom_acc += std::abs(bottom_d);
        while (width <= bottom_acc) {
            bottom_acc -= width;
            if (bottom_d < 1) {
                --height;
            } else {
                ++height;
            }
        }
        if (src_w > 0) {
            for (; col_acc < 0xA0; col_acc += src_w) {
                ++src_col;
            }
        }
        col_acc -= 0xA0;
    }
    return true;
}

bool ScreenWarp::StepShatter(int d) {
    q_[0].v[0] -= d;
    if (q_[0].v[0] < 1) {
        return false;
    }
    q_[0].v[4] -= d;
    q_[0].v[2] += d;
    q_[0].v[6] += d;
    q_[1].v[1] += d;
    q_[1].v[5] -= d;
    q_[1].v[3] -= d;
    q_[1].v[7] += d;
    q_[2].v[1] += d;
    q_[2].v[5] -= d;
    q_[2].v[3] -= d;
    q_[2].v[7] += d;
    q_[3].v[0] -= d;
    q_[3].v[4] -= d;
    q_[3].v[2] += d;
    q_[3].v[6] += d;
    RenderAll();
    return 5 < q_[0].v[0];
}

bool ScreenWarp::StepShrink(int d) {
    q_[0].v[0] += d;
    q_[0].v[4] += d;
    q_[0].v[2] -= d;
    q_[0].v[6] -= d;
    q_[1].v[1] -= d;
    q_[1].v[5] += d;
    q_[1].v[3] += d;
    q_[1].v[7] -= d;
    q_[2].v[1] -= d;
    q_[2].v[5] += d;
    q_[2].v[3] += d;
    q_[2].v[7] -= d;
    q_[3].v[0] += d;
    q_[3].v[4] += d;
    q_[3].v[2] -= d;
    q_[3].v[6] -= d;
    Render(0, 0);
    Render(1, 1);
    Render(2, 1);
    return Render(3, 0);
}

void ScreenWarp::CopyTo(video::Vga& vga, std::uint32_t page) const {
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            vga.At(page + static_cast<std::uint32_t>((16 + y) * 88 + ((16 + x) >> 2)), (16 + x) & 3) =
                canvas_[static_cast<std::size_t>(y * 320 + x)];
        }
    }
}

}  // namespace protocoss::game

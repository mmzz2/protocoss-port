#include "game/scenes/ending.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "core/formats/amos_movie.h"
#include "core/formats/original_exe.h"
#include "core/formats/vis.h"
#include "core/input/keyboard.h"
#include "core/video/vga.h"
#include "game/engine.h"

namespace protocoss::game {

namespace {

constexpr int kW = video::Vga::kHiResWidth;
constexpr int kH = video::Vga::kHiResHeight;

// 제작진 글자: ENDING.EXE 데이터의 0x00020004 부터 NUL 로 끝나는 문자열 38개가 4바이트 정렬로 이어진다
// (포인터 표 0x00020620). 원본 문구는 저장소에 옮겨 적지 않고 사용자의 원본 실행 파일에서 읽는다.
constexpr std::uint32_t kCreditsAt = 0x20004;
constexpr int kCreditLines = 0x26;
constexpr int kCreditsX = 400;
constexpr int kCreditsStart = 480;   // 0x000206C0
constexpr int kCreditsEnd = -0x578;  // 이보다 올라가면 끝

// 건너뛰기: 원본에는 없다. Esc 를 누르면 엔딩을 끝낸다.
struct Skip {};

class Ending {
public:
    explicit Ending(Engine& e) : e_(e), vga_(e.Vga()) {}

    void Run() {
        vga_.SetHiRes(true);
        e_.ClearKeys();
        try {
            Play();
        } catch (const Skip&) {
            SDL_Log("ending: skipped");
        }
        e_.StopMusic();
        e_.ClearKeys();
        vga_.SetHiRes(false);
    }

private:
    void Play() {
        LoadCredits();
        Movie();
        e_.PlayMusic("S0030.MFA");  // 0x000203F0: 이번에는 되풀이한다
        std::array<std::uint8_t, 768> black{};
        SetPalette(black.data());
        std::fill(Screen(), Screen() + kW * kH, 0);
        Show();
        // 0x00011080 의 끝없는 되풀이. 글자가 다 올라가면 끝난다 (0x00010C84).
        static constexpr struct {
            const char* name;
            int wait;
        } kScenes[] = {{"#0.VIS", 1}, {"#1.VIS", 2}, {"#2.VIS", 1}, {"#3.VIS", 1}, {"#5.VIS", 0}};
        for (bool done = false; !done;) {
            for (const auto& s : kScenes) {
                if (Scene(s.name, s.wait)) {
                    done = true;
                    break;
                }
            }
        }
    }

    std::uint8_t* Screen() { return vga_.HiResPixels(); }

    // 원본은 SVGA 은행을 바꿔 가며 화면에 옮긴다 (0x000121C3). 포트는 귀선을 기다려 그대로 보인다.
    void Show() {
        e_.Clock().WaitRetrace();
        if (e_.Keyboard().Take(input::scan::kEsc)) {
            throw Skip{};
        }
    }

    void SetPalette(const std::uint8_t* pal) {
        for (int c = 0; c < 256; ++c) {
            vga_.SetDac(c, pal[c * 3], pal[c * 3 + 1], pal[c * 3 + 2]);
        }
    }

    // 0x00013ABC: BIOS 틱이 n - 1 만큼 지나기를 기다린다
    void WaitTicks(int n) {
        const std::uint32_t start = e_.Clock().BiosTicks();
        while (n > 1 && e_.Clock().BiosTicks() - start < static_cast<std::uint32_t>(n - 1)) {
            Show();
        }
    }

    void LoadCredits() {
        auto exe = e_.Data().Read("ENDING.EXE");
        auto image = exe ? formats::LeImage::Parse(std::move(*exe)) : std::nullopt;
        if (!image) {
            SDL_Log("ending: ENDING.EXE missing or broken, no credits");
            return;
        }
        std::uint32_t at = kCreditsAt;
        for (int k = 0; k < kCreditLines; ++k) {
            std::string line = image->String(at, 64);
            credits_.push_back(line);
            at += static_cast<std::uint32_t>((line.size() + 1 + 3) & ~std::size_t{3});
        }
    }

    // ---------------------------------------------------------------------------
    // 0x00010B9C: END.MOV

    void Movie() {
        auto file = e_.Data().Read(".\\GRP\\END.MOV");
        auto movie = file ? formats::AmosMovie::Parse(std::move(*file)) : std::nullopt;
        if (!movie) {
            SDL_Log("ending: END.MOV missing or broken");
            return;
        }
        e_.PlayMusic("END.MFA", false);
        std::array<std::uint8_t, 768> palette{};
        std::vector<std::uint8_t> frame(static_cast<std::size_t>(movie->Width()) * movie->Height(), 0);
        const int step = movie->FrameMs() * 0x12 / 1000;
        for (int k = 0; k < movie->FrameCount(); ++k) {
            bool changed = false;
            if (!movie->NextFrame(frame.data(), palette, changed)) {
                break;
            }
            if (changed) {
                SetPalette(palette.data());
            }
            const int w = std::min(movie->Width(), kW);
            for (int y = 0; y < std::min(movie->Height(), kH); ++y) {
                std::copy_n(frame.data() + static_cast<std::size_t>(y) * movie->Width(), w, Screen() + y * kW);
            }
            Show();
            WaitTicks((k >= 0xB4 ? 3 : 1) + step);  // 180 번째 프레임부터 느려진다
        }
    }

    // ---------------------------------------------------------------------------
    // VIS 장면 (0x000138A4)

    // 0x00012AAC: 320x200 그림을 왼쪽 변은 높이 200, 오른쪽 변은 y 40~160 인 사다리꼴 (너비 261) 로 줄여 옮긴다
    void Warp(const std::uint8_t* src) {
        constexpr int x0 = 0, x1 = 0x104, top0 = 0, top1 = 0x28, bottom0 = 0xA0, bottom1 = 200;
        constexpr int src_w = 0x140, src_h = 199;
        const int columns = x1 - x0 + 1;
        int x = x0;
        int top = top0;
        int height = bottom1 - top0;
        int err_top = 0, err_bottom = 0, err_src = 0;
        int src_col = 0;
        for (int c = 0; c < columns; ++c) {
            int s = src_col & 0xFFFF;
            int dst = top * 320 + x;
            int acc = 0;
            for (int r = 0; r < height; ++r) {
                if (dst >= 0 && dst < 64000 && s >= 0 && s < 64000) {
                    warped_[static_cast<std::size_t>(dst)] = src[s];
                }
                for (; acc < src_h; acc += height) {
                    s += src_w;
                }
                acc -= src_h;
                dst += 320;
            }
            ++x;
            err_top += std::abs(top1 - top0);
            while (columns <= err_top) {
                err_top -= columns;
                if (top1 - top0 < 1) {
                    --top;
                    ++height;
                } else {
                    ++top;
                    --height;
                }
            }
            err_bottom += std::abs(bottom0 - bottom1);
            while (columns <= err_bottom) {
                err_bottom -= columns;
                if (bottom0 - bottom1 < 1) {
                    --height;
                } else {
                    ++height;
                }
            }
            for (; err_src < src_w; err_src += x1 - x0 + 1) {
                ++src_col;
            }
            err_src -= src_w;
        }
    }

    // 0x000122C0: 320x200 을 화면 (40, 120) 에
    void PlacePanel() {
        for (int y = 0; y < 200; ++y) {
            std::copy_n(warped_.begin() + y * 320, 320, Screen() + (0x78 + y) * kW + 0x28);
        }
    }

    // 8x16 / 16x16 글자를 앞색 0xFF, 뒷색 0 으로 (0x000130C8). 화면 밖은 자른다.
    void Glyph(int x, int y, const std::uint8_t* bits, int width) {
        const int bytes = width / 8;
        for (int r = 0; r < 16; ++r) {
            const int py = y + r;
            if (py < 0 || py >= kH) continue;
            for (int c = 0; c < width; ++c) {
                const int px = x + c;
                if (px < 0 || px >= kW) continue;
                const bool on = (bits[r * bytes + c / 8] & (0x80 >> (c % 8))) != 0;
                Screen()[py * kW + px] = on ? 0xFF : 0;
            }
        }
    }
    void Text(int x, int y, const std::string& johab) {
        const auto& font = e_.GameFont();
        for (std::size_t i = 0; i < johab.size(); ++i) {
            const auto c = static_cast<std::uint8_t>(johab[i]);
            if (c < 0x80) {
                Glyph(x, y, font.Ascii(c), 8);
                x += 8;
            } else if (i + 1 < johab.size()) {
                const auto g = font.Hangul(c, static_cast<std::uint8_t>(johab[++i]));
                Glyph(x, y, g.data(), 16);
                x += 16;
            }
        }
    }

    // 0x00010D38: 제작진 글자를 한 번 그리고 3픽셀 올린다. 다 올라갔으면 true.
    bool Credits() {
        static const std::string kBlank(24, ' ');
        for (int k = 0; k < static_cast<int>(credits_.size()); ++k) {
            const int y = k * 0x28 + credits_y_;
            if (y > -32 && y < kH) {
                Text(kCreditsX, y, credits_[static_cast<std::size_t>(k)]);
                Text(kCreditsX, y + 0x10, kBlank);  // 아래에 남은 자국을 지운다
            }
        }
        const bool done = credits_y_ < kCreditsEnd;
        credits_y_ -= 3;
        return done;
    }

    bool Scene(const char* name, int wait) {
        auto file = e_.Data().Read(std::string(".\\GRP\\") + name);
        auto vis = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
        if (!vis) {
            SDL_Log("ending: %s missing or broken", name);
            return Credits();
        }
        std::vector<std::uint8_t> frame(formats::Vis::kScreenBytes, 0);
        vis->NextFrame(frame.data());
        std::fill(warped_.begin(), warped_.end(), 0);
        Warp(frame.data());
        PlacePanel();
        SetPalette(vis->Palette());
        Show();
        if (Credits()) {
            return true;
        }
        for (int k = 0; k < vis->FrameCount() - 1; ++k) {
            if (!vis->NextFrame(frame.data())) {
                break;
            }
            Warp(frame.data());
            PlacePanel();
            Show();
            if (Credits()) {
                return true;
            }
            // 원본은 은행을 바꿔 640x480 을 옮기는 시간만큼 걸린다. 포트는 한 장면에 적어도 BIOS 틱 하나를 쓴다.
            WaitTicks(std::max(wait, 2));
        }
        std::fill(warped_.begin(), warped_.end(), 0);
        PlacePanel();
        Show();
        return false;
    }

    Engine& e_;
    video::Vga& vga_;
    std::vector<std::string> credits_;
    int credits_y_ = kCreditsStart;
    std::array<std::uint8_t, 64000> warped_{};
};

}  // namespace

void RunEnding(Engine& engine) {
    Ending(engine).Run();
}

}  // namespace protocoss::game

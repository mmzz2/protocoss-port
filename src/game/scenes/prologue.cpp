#include "game/scenes/prologue.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

#include "core/formats/vis.h"
#include "core/input/keyboard.h"
#include "core/video/vga.h"
#include "game/engine.h"

namespace protocoss::game {

namespace {

constexpr int kStrip = 8;                   // 파노라마 띠 너비
constexpr int kStripBytes = kStrip * 200;   // 0x640: 플레인 4장 x 200줄 x 2바이트
constexpr int kStripCount = 0x45880 / kStripBytes;
constexpr int kScrollFrames = 0x41A;        // 0x00010560 의 장면 수
constexpr int kTextAt[3] = {346, 530, 730}; // 글자 화면이 끼어드는 장면 (0x00010220)

// 건너뛰기: 원본에는 없다. Esc, Enter, 스페이스 중 하나를 누르면 프롤로그를 끝낸다.
struct Skip {};

class Prologue {
public:
    explicit Prologue(Engine& e) : e_(e), screen_(formats::Vis::kScreenBytes, 0) {}

    void Run() {
        e_.ClearKeys();
        try {
            Play();
        } catch (const Skip&) {
            SDL_Log("prologue: skipped");
        }
        // 0x0001030C: 음악을 127 단계에 걸쳐 줄이고 끈다 (건너뛰면 바로)
        e_.StopMusic();
        e_.ClearKeys();
    }

private:
    // 대기 중에도 건너뛰기 키를 본다
    void Poll() {
        auto& kb = e_.Keyboard();
        if (kb.Take(input::scan::kEsc) || kb.Take(input::scan::kEnter) || kb.Take(input::scan::kSpace)) {
            throw Skip{};
        }
    }
    void Retrace() {
        e_.Clock().WaitRetrace();
        Poll();
    }
    void Delay(int ticks) {
        const std::uint32_t start = e_.Clock().BiosTicks();
        while (e_.Clock().BiosTicks() - start < static_cast<std::uint32_t>(ticks)) {
            Retrace();
        }
    }

    void Play() {
        // 0x00010374: 화면을 검게 (원본은 아직 비어 있는 팔레트로 어두워진다)
        std::array<std::uint8_t, 768> black{};
        e_.SetTargetPalette(black.data());
        e_.SetDacFraction(0, 1);
        Scroll();
        Pro1();
        Pro2();
        Pro3();
        Pro4();
        Pro5();
        Pro6();
        for (int v = 0x7F; v >= 0; --v) {
            e_.SetMusicVolume(v);
            Retrace();
        }
    }

    // 320x200 그림을 그리는 페이지에 깔고 보인다 (0x00011F9D + 페이지 바꾸기 + 0x00011D29)
    void Show(const std::uint8_t* pixels) {
        auto& vga = e_.Vga();
        const std::uint32_t page = e_.DrawAt();
        for (int y = 0; y < 200; ++y) {
            for (int x = 0; x < 320; ++x) {
                vga.At(page + static_cast<std::uint32_t>((16 + y) * video::kRowBytes + ((16 + x) >> 2)), (16 + x) & 3) =
                    pixels[y * 320 + x];
            }
        }
        e_.Flip();
        Poll();
    }

    // 팔레트 밝기 (0x000119E0 등). 원본은 단계마다 귀선을 기다린다.
    void Level(int step, int total) { e_.SetDacFraction(step, total); }
    void FadeIn(int total) {  // 0x00011770
        for (int s = 0; s <= total; ++s) {
            Level(s, total);
            Retrace();
        }
    }
    void FadeOut(int total) {  // 0x00011A8C
        for (int s = total; s >= 0; --s) {
            Level(s, total);
            Retrace();
        }
    }
    // 0x00011858: 하얀 화면에서 팔레트로
    void FadeFromWhite(int total) {
        const std::uint8_t* pal = e_.TargetPalette();
        for (int s = 0; s <= total; ++s) {
            for (int c = 0; c < 256; ++c) {
                std::uint8_t v[3];
                for (int k = 0; k < 3; ++k) {
                    const int inv = 0x3F - pal[c * 3 + k];
                    v[k] = static_cast<std::uint8_t>(0x3F - inv * s / total);
                }
                e_.Vga().SetDac(c, v[0], v[1], v[2]);
            }
            Retrace();
        }
    }
    void White() {  // 0x00011C14
        for (int c = 0; c < 256; ++c) {
            e_.Vga().SetDac(c, 0x3F, 0x3F, 0x3F);
        }
    }

    // ---------------------------------------------------------------------------
    // 0x00010560: 파노라마 스크롤과 글자 화면

    void Scroll() {
        auto file = e_.Data().Read(".\\GRP\\PRO0.DAT");
        if (!file || file->size() < static_cast<std::size_t>(kStripCount * kStripBytes + 768)) {
            SDL_Log("prologue: PRO0.DAT missing or broken");
            return;
        }
        // 띠마다 플레인 p, 줄 y 의 2바이트: 띠 안의 픽셀 x 는 플레인 x & 3, 바이트 x >> 2
        const int width = kStripCount * kStrip;
        std::vector<std::uint8_t> pano(static_cast<std::size_t>(width) * 200);
        for (int s = 0; s < kStripCount; ++s) {
            const std::uint8_t* strip = file->data() + s * kStripBytes;
            for (int p = 0; p < 4; ++p) {
                for (int y = 0; y < 200; ++y) {
                    for (int k = 0; k < 2; ++k) {
                        pano[static_cast<std::size_t>(y * width + s * kStrip + k * 4 + p)] = strip[p * 400 + y * 2 + k];
                    }
                }
            }
        }
        e_.SetTargetPalette(file->data() + kStripCount * kStripBytes);
        auto txt_file = e_.Data().Read(".\\GRP\\TXT.VIS");
        auto txt = txt_file ? formats::Vis::Parse(std::move(*txt_file)) : std::nullopt;
        std::vector<std::uint8_t> text(formats::Vis::kScreenBytes, 0);

        e_.SetMusicVolume(0x7F);
        e_.PlayMusic("S0000.MFA");
        const auto window = [&](int offset) {
            for (int y = 0; y < 200; ++y) {
                std::copy_n(pano.begin() + y * width + offset, 320, screen_.begin() + y * 320);
            }
            Show(screen_.data());
        };
        int level = 0x20;      // 지금 밝기 (0~32)
        bool brighten = true;  // 밝아지는 중
        std::size_t next = 0;
        for (int i = 0; i < kScrollFrames; ++i) {
            window(std::min(i + 1, width - 320));  // 한 장면에 1픽셀 (가로 패닝 2·4·6·0 과 시작 주소)
            if (next < 3 && kTextAt[next] <= i) {
                if (level < 0) {
                    // 어두워졌으면 글자 화면을 보인다 (원본은 파노라마 팔레트 그대로 그린다)
                    if (txt && txt->NextFrame(text.data())) {
                        Show(text.data());
                    }
                    FadeIn(0x20);
                    Delay(12 * 0x12);
                    FadeOut(0x20);
                    level = 0;
                    ++next;
                    brighten = true;
                } else {
                    Level(level, 0x20);
                    --level;
                }
            }
            if (brighten) {
                if (level < 0x21) {
                    Level(level, 0x20);
                    ++level;
                } else {
                    brighten = false;
                    level = 0x20;
                }
            }
        }
        FadeOut(0x20);
    }

    // ---------------------------------------------------------------------------
    // 장면 PRO1~PRO6 (0x0001098C ~ 0x00011434). 각 장면은 VIS 를 열고 그 팔레트를 쓴다.

    bool Open(const char* name) {
        auto file = e_.Data().Read(std::string(".\\GRP\\") + name);
        vis_ = file ? formats::Vis::Parse(std::move(*file)) : std::nullopt;
        if (!vis_) {
            SDL_Log("prologue: %s missing or broken", name);
            return false;
        }
        e_.SetTargetPalette(vis_->Palette());
        std::fill(screen_.begin(), screen_.end(), 0);
        return true;
    }
    // 0x0001229C: 다음 장면 (끝이면 처음으로)
    void Next() {
        if (!vis_->NextFrame(screen_.data())) {
            vis_->Rewind();
            vis_->NextFrame(screen_.data());
        }
        Show(screen_.data());
    }
    void Wait(int ticks) { Delay(ticks); }  // 0x000102BC: BIOS 틱

    void Pro1() {
        if (!Open("PRO1.VIS")) return;
        Next();
        FadeIn(0x20);
        Wait(10 * 0x12);
        FadeOut(0x20);
        Next();
        FadeIn(0x40);
        for (int k = 0; k < 4; ++k) {
            Next();
            Wait(1);
        }
        for (int k = 0; k < 4; ++k) {  // 하얗게 번쩍이며 바뀐다
            White();
            Next();
            FadeFromWhite(0x20);
        }
        Next();
        Wait(2);
        for (int k = 0; k < 4; ++k) {
            Next();
            Wait(1);
        }
        FadeOut(0x40);
    }

    void Pro2() {
        if (!Open("PRO2.VIS")) return;
        Next();
        FadeIn(0x20);
        Wait(13 * 0x12);
        FadeOut(0x20);
        Next();
        FadeIn(0x20);
        for (int k = 2; k < 0x29; ++k) {
            Next();
            Wait(2);
        }
        FadeOut(0x20);
    }

    void Still(const char* name, int ticks) {  // PRO3, PRO5: 한 장면을 보이고 기다린다
        if (!Open(name)) return;
        Next();
        FadeIn(0x20);
        Wait(ticks);
        FadeOut(0x20);
    }
    void Pro3() { Still("PRO3.VIS", 4 * 0x12); }
    void Pro5() { Still("PRO5.VIS", 5 * 0x12); }

    void Pro4() {
        if (!Open("PRO4.VIS")) return;
        Next();
        FadeIn(0x20);
        Wait(2 * 0x12);
        FadeOut(0x20);
        Next();
        FadeIn(0x20);
        Wait(12 * 0x12);
        FadeOut(0x20);
    }

    void Pro6() {
        if (!Open("PRO6.VIS")) return;
        Next();
        Level(1, 1);  // 0x00011BA0: 바로 밝게
        for (int k = 1; k < 0x41; ++k) {
            Next();
            Wait(2);
        }
        Next();
        FadeOut(0x20);
    }

    Engine& e_;
    std::vector<std::uint8_t> screen_;
    std::optional<formats::Vis> vis_;
};

}  // namespace

void RunPrologue(Engine& engine) {
    Prologue(engine).Run();
}

}  // namespace protocoss::game

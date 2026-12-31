// 메뉴의 치트 칸 (원본에 없는 8번째 칸). menu.h 참고.
//
// 칸 그림은 원본 데이터에서 실행 중에 만든다: 원본 칸(IMENU.IMG 0x47, 0x4E)의 테두리 2픽셀은 그대로
// 두고, 글자가 있던 안쪽은 메뉴 바탕(0x60)의 대리석 무늬로 덮은 뒤, 원본 영문 글꼴로 "CHEAT" 를 쓴다.
// 색은 원본 칸의 글자 색 범위를 따른다 (흐림 0xD2~, 밝음 0x50~ 에 검은 테두리).
#include <SDL3/SDL.h>

#include "core/formats/font.h"
#include "core/video/vga.h"
#include "game/cheats.h"
#include "game/engine.h"
#include "game/menu.h"

namespace protocoss::game {

namespace {

constexpr int kBarW = 112, kBarH = 16;
constexpr std::uint8_t kClear = 0xFF;  // 그리지 않는 픽셀
constexpr int kEntryImage = 0x47, kEntryLitImage = 0x4E, kBackgroundImage = 0x60;

std::vector<std::uint8_t> Decode(const formats::ImageBank& bank, int index, int& width) {
    width = 0;
    if (index >= static_cast<int>(bank.Count())) {
        return {};
    }
    const auto i = static_cast<std::size_t>(index);
    auto bmp = formats::DecodePlanar(bank.Item(i), bank.ItemSize(i), false);
    if (!bmp) {
        return {};
    }
    width = bmp->width;
    std::vector<std::uint8_t> out(bmp->pixels.size(), kClear);
    for (std::size_t k = 0; k < out.size(); ++k) {
        if (bmp->opaque[k]) {
            out[k] = bmp->pixels[k];
        }
    }
    return out;
}

// 8x16 영문 글리프로 글자를 쓴다. lit 이면 흰색 계단(0x50~0x56)에 검은 테두리, 아니면 청록 계단(0xD2~0xD6)에
// 어두운 그림자.
void Write(std::vector<std::uint8_t>& bar, const formats::Font& font, const char* text, bool lit) {
    const int len = static_cast<int>(SDL_strlen(text));
    const int x0 = (kBarW - len * 8) / 2;
    const auto put = [&](int x, int y, std::uint8_t c) {
        if (x >= 2 && x < kBarW - 2 && y >= 1 && y < kBarH - 1) {
            bar[static_cast<std::size_t>(y * kBarW + x)] = c;
        }
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (int n = 0; n < len; ++n) {
            const std::uint8_t* g = font.Ascii(static_cast<std::uint8_t>(text[n]));
            for (int row = 0; row < 16; ++row) {
                for (int col = 0; col < 8; ++col) {
                    if (!(g[row] & (0x80 >> col))) {
                        continue;
                    }
                    const int x = x0 + n * 8 + col, y = row;
                    if (pass == 0) {
                        if (lit) {
                            for (const auto& d : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 1}}) {
                                put(x + d.first, y + d.second, 0);
                            }
                        } else {
                            put(x + 1, y + 1, 0xDD);
                        }
                    } else {
                        put(x, y, static_cast<std::uint8_t>(lit ? 0x50 + row * 6 / 15 : 0xD2 + row * 4 / 15));
                    }
                }
            }
        }
    }
}

}  // namespace

void Menu::BuildCheatEntry() {
    const formats::ImageBank* bank = e_.Images();
    for (auto& b : cheat_bar_) {
        b.assign(kBarW * kBarH, kClear);
    }
    cheat_title_.assign(kBarW * kBarH, kClear);
    if (!bank) {
        return;
    }
    int bw = 0;
    const std::vector<std::uint8_t> marble = Decode(*bank, kBackgroundImage, bw);
    for (int lit = 0; lit < 2; ++lit) {
        int w = 0;
        std::vector<std::uint8_t> bar = Decode(*bank, lit ? kEntryLitImage : kEntryImage, w);
        if (w != kBarW || bar.size() != static_cast<std::size_t>(kBarW * kBarH)) {
            continue;
        }
        // 안쪽을 바탕 무늬로 (바탕 그림 가운데쯤에서 떼어 온다)
        if (bw >= kBarW + 100 && marble.size() >= static_cast<std::size_t>(bw * (60 + kBarH))) {
            for (int y = 2; y < kBarH - 2; ++y) {
                for (int x = 2; x < kBarW - 2; ++x) {
                    bar[static_cast<std::size_t>(y * kBarW + x)] = marble[static_cast<std::size_t>((60 + y) * bw + 100 + x)];
                }
            }
        }
        Write(bar, e_.GameFont(), "CHEAT", lit != 0);
        cheat_bar_[static_cast<std::size_t>(lit)] = std::move(bar);
    }
    cheat_title_ = TextBar("CHEAT");
}

std::vector<std::uint8_t> Menu::TextBar(const char* text) const {
    std::vector<std::uint8_t> bar(kBarW * kBarH, kClear);
    Write(bar, e_.GameFont(), text, true);
    return bar;
}

void Menu::DrawBar(int x, int y, const std::vector<std::uint8_t>& bar) {
    if (bar.size() != static_cast<std::size_t>(kBarW * kBarH)) {
        return;
    }
    auto& vga = e_.Vga();
    const std::uint32_t page = D();
    for (int row = 0; row < kBarH; ++row) {
        for (int col = 0; col < kBarW; ++col) {
            const std::uint8_t c = bar[static_cast<std::size_t>(row * kBarW + col)];
            if (c == kClear) {
                continue;
            }
            const int px = x + col;
            vga.At(static_cast<std::uint32_t>(y + row) * video::kRowBytes + page + static_cast<std::uint32_t>(px >> 2), px & 3) = c;
        }
    }
}

// 치트 화면: 위·아래로 고르고, 확인·스페이스·좌우로 켜고 끈다. Esc 로 메뉴로 돌아간다.
// 값은 엔진에 바로 쓰고, 앱이 설정 파일에 남긴다. 마지막 줄은 타나토스의 구슬 얻기로, 고르면 걸어 두고
// 메뉴를 닫아 필드로 돌아가면 받는다.
void Menu::Cheats() {
    const int toggles = static_cast<int>(kCheatList.size());
    const int n = toggles + 1;
    int sel = 0;
    while (true) {
        const std::uint32_t bits = e_.Cheats();
        for (int i = 0; i < n; ++i) {
            const int y = 0x23 + i * 0x0F;  // 제목(0x11~0x20) 아래로 12줄이 화면(바닥 0xD8)에 들어가게
            const bool gift = i == toggles;
            const CheatInfo* c = gift ? nullptr : &kCheatList[static_cast<std::size_t>(i)];
            const int value = gift ? 0 : CheatValue(bits, *c);
            const bool on = gift ? e_.OrbGiftPending() : value != 0;
            const std::uint8_t label_color = i == sel ? 0x50 : 0xD3;
            if (i == sel) {
                e_.DrawTextShadow(0x1C, y, ">", 0x50, D());
            }
            e_.DrawTextShadow(0x2C, y, formats::Utf8ToJohab(gift ? kOrbGiftLabel : c->label), label_color, D());
            // 값은 오른쪽 끝(0x138)에 맞춘다. 조합형 한글은 2바이트에 16픽셀, ASCII 는 8픽셀.
            const std::string text = formats::Utf8ToJohab(gift ? (on ? "예약됨" : "받기") : CheatValueName(*c, value));
            int width = 0;
            for (std::size_t k = 0; k < text.size(); ++k) {
                if (static_cast<std::uint8_t>(text[k]) >= 0x80) {
                    ++k;
                    width += 16;
                } else {
                    width += 8;
                }
            }
            e_.DrawTextShadow(0x138 - width, y, text, on ? 0x50 : 0x58, D());
        }
        Present();
        const int key = Key();
        if (key == 0x01) {
            Sfx(8);
            return;
        }
        if (key == 0x48) {
            Sfx(0x0C);
            sel = (sel + n - 1) % n;
        } else if (key == 0x50) {
            Sfx(0x0C);
            sel = (sel + 1) % n;
        } else if (key == 0x1C || key == 0x39 || key == 0x4B || key == 0x4D) {
            Sfx(8);
            if (sel == toggles) {
                e_.RequestOrbGift();
                continue;
            }
            const CheatInfo& c = kCheatList[static_cast<std::size_t>(sel)];
            const int dir = key == 0x4B ? -1 : 1;
            e_.SetCheats(SetCheatValue(bits, c, (CheatValue(bits, c) + dir + c.choices) % c.choices));
        }
    }
}

}  // namespace protocoss::game

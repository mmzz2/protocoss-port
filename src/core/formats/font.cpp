#include "core/formats/font.h"

namespace protocoss::formats {

namespace {

constexpr int kChoGlyphs = 20, kJungGlyphs = 22, kJongGlyphs = 28;
constexpr int kChoBuls = 8, kJungBuls = 4, kJongBuls = 4;
constexpr std::size_t kChoBytes = kChoBuls * kChoGlyphs * Font::kHangulGlyphBytes;
constexpr std::size_t kJungBytes = kJungBuls * kJungGlyphs * Font::kHangulGlyphBytes;
constexpr std::size_t kJongBytes = kJongBuls * kJongGlyphs * Font::kHangulGlyphBytes;

// 중성 번호 (1..21): ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ
bool IsHorizontal(int jung) { return jung == 9 || jung == 13 || jung == 14 || jung == 18 || jung == 19; }
bool IsRoundO(int jung) { return (jung >= 10 && jung <= 12) || jung == 20; }  // ㅘ ㅙ ㅚ ㅢ
bool IsRoundU(int jung) { return jung >= 15 && jung <= 17; }                  // ㅝ ㅞ ㅟ

}  // namespace

int JohabChoIndex(int v) { return (v >= 2 && v <= 20) ? v - 1 : 0; }

int JohabJungIndex(int v) {
    struct Range { int start, first, count; };
    static constexpr Range kRanges[] = {{3, 1, 5}, {10, 6, 6}, {18, 12, 6}, {26, 18, 4}};
    for (const Range& r : kRanges) {
        if (v >= r.start && v < r.start + r.count) {
            return r.first + v - r.start;
        }
    }
    return 0;
}

int JohabJongIndex(int v) {
    if (v >= 2 && v <= 17) {
        return v - 1;
    }
    if (v >= 19 && v <= 29) {
        return v - 2;
    }
    return 0;
}

int ChoBul(int jung, bool has_jong) {
    if (jung == 0) {
        return 0;
    }
    if (has_jong) {
        if (IsHorizontal(jung)) {
            return 6;
        }
        if (IsRoundO(jung) || IsRoundU(jung)) {
            return 7;
        }
        return 5;
    }
    if (jung == 9 || jung == 13 || jung == 19) {  // ㅗ ㅛ ㅡ
        return 1;
    }
    if (jung == 14 || jung == 18) {  // ㅜ ㅠ
        return 2;
    }
    if (IsRoundO(jung)) {
        return 3;
    }
    if (IsRoundU(jung)) {
        return 4;
    }
    return 0;
}

int JungBul(int cho, bool has_jong) {
    if (cho == 0) {
        return 0;
    }
    const bool gk = cho == 1 || cho == 16;  // ㄱ ㅋ
    if (has_jong) {
        return gk ? 2 : 3;
    }
    return gk ? 0 : 1;
}

int JongBul(int jung) {
    switch (jung) {
        case 0: return 0;
        case 1: case 3: case 10: return 0;                          // ㅏ ㅑ ㅘ
        case 2: case 4: case 6: case 8: case 11: case 16: return 2;  // ㅐ ㅒ ㅔ ㅖ ㅙ ㅞ
        default: return IsHorizontal(jung) ? 3 : 1;
    }
}

std::optional<Font> Font::Load(std::vector<std::uint8_t> hangul, std::vector<std::uint8_t> english) {
    if (hangul.size() != kChoBytes + kJungBytes + kJongBytes || english.size() != 256 * kAsciiGlyphBytes) {
        return std::nullopt;
    }
    Font f;
    f.hangul_ = std::move(hangul);
    f.english_ = std::move(english);
    return f;
}

std::array<std::uint8_t, Font::kHangulGlyphBytes> Font::Hangul(std::uint8_t hi, std::uint8_t lo) const {
    const int cho = JohabChoIndex((hi >> 2) & 0x1F);
    const int jung = JohabJungIndex(((hi & 3) << 3) | (lo >> 5));
    const int jong = JohabJongIndex(lo & 0x1F);
    std::array<std::uint8_t, kHangulGlyphBytes> out{};
    auto blend = [&](std::size_t base, int per_bul, int bul, int index) {
        const std::uint8_t* g = hangul_.data() + base + (static_cast<std::size_t>(bul) * per_bul + index) * kHangulGlyphBytes;
        for (int i = 0; i < kHangulGlyphBytes; ++i) {
            out[i] |= g[i];
        }
    };
    if (cho) {
        blend(0, kChoGlyphs, ChoBul(jung, jong != 0), cho);
    }
    if (jung) {
        blend(kChoBytes, kJungGlyphs, JungBul(cho, jong != 0), jung);
    }
    if (jong) {
        blend(kChoBytes + kJungBytes, kJongGlyphs, JongBul(jung), jong);
    }
    return out;
}

std::string Utf8ToJohab(std::string_view utf8) {
    std::string out;
    std::size_t i = 0;
    while (i < utf8.size()) {
        const auto b = static_cast<unsigned char>(utf8[i]);
        std::uint32_t cp = 0;
        std::size_t len = 1;
        if (b < 0x80) {
            cp = b;
        } else if ((b & 0xE0) == 0xC0) {
            cp = b & 0x1F;
            len = 2;
        } else if ((b & 0xF0) == 0xE0) {
            cp = b & 0x0F;
            len = 3;
        } else {
            cp = b & 0x07;
            len = 4;
        }
        for (std::size_t k = 1; k < len && i + k < utf8.size(); ++k) {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        }
        i += len;
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp >= 0xAC00 && cp <= 0xD7A3) {
            // 유니코드 음절 = 초성 x 588 + 중성 x 28 + 종성. 조합형 값은 JohabChoIndex 등의 거꾸로다.
            const std::uint32_t s = cp - 0xAC00;
            const int cho = static_cast<int>(s / 588) + 2;
            const int jung_index = static_cast<int>(s / 28 % 21) + 1;  // 1..21
            const int jung = jung_index + (jung_index <= 5 ? 2 : jung_index <= 11 ? 4 : jung_index <= 17 ? 6 : 8);
            const int jong_index = static_cast<int>(s % 28);  // 0 = 없음
            const int jong = jong_index == 0 ? 1 : jong_index + (jong_index <= 16 ? 1 : 2);
            const int code = 0x8000 | (cho << 10) | (jung << 5) | jong;
            out += static_cast<char>(code >> 8);
            out += static_cast<char>(code & 0xFF);
        } else if (cp == 0xB7) {
            out += '.';
        } else {
            out += '?';
        }
    }
    return out;
}

}  // namespace protocoss::formats

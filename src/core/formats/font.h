// 비트맵 글꼴과 조합형 한글 (docs/formats/font.md)
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace protocoss::formats {

class Font {
public:
    static constexpr int kHangulGlyphBytes = 32;  // 16x16, 줄당 2바이트
    static constexpr int kAsciiGlyphBytes = 16;   // 8x16, 줄당 1바이트

    static std::optional<Font> Load(std::vector<std::uint8_t> hangul, std::vector<std::uint8_t> english);

    // 조합형 두 바이트로 16x16 글리프를 만든다.
    std::array<std::uint8_t, kHangulGlyphBytes> Hangul(std::uint8_t hi, std::uint8_t lo) const;
    const std::uint8_t* Ascii(std::uint8_t code) const { return english_.data() + code * kAsciiGlyphBytes; }

private:
    std::vector<std::uint8_t> hangul_;
    std::vector<std::uint8_t> english_;
};

// 조합형 5비트 값 -> 자모 번호 (0 = 없음)
int JohabChoIndex(int v);
int JohabJungIndex(int v);
int JohabJongIndex(int v);

// 8x4x4벌 선택 규칙. 원본 표와의 일치는 tools/check_font_tables.py 로 확인했다.
int ChoBul(int jung, bool has_jong);
int JungBul(int cho, bool has_jong);
int JongBul(int jung);

// UTF-8 을 원본 글꼴이 쓰는 조합형으로 바꾼다 (포트가 더한 화면의 글자용). 한글 음절과 ASCII 만 옮기고
// 나머지 글자는 '?' 로 둔다. 가운뎃점(U+00B7)은 ASCII 가 없어 '.' 으로 쓴다.
std::string Utf8ToJohab(std::string_view utf8);

}  // namespace protocoss::formats

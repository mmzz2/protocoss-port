// VGA Mode X 흉내 (docs/formats/README.md "화면 구조").
//
// 원본은 언체인드 256색 모드에서 VRAM 64KB x 4플레인에 직접 그린다. 여기서는 VRAM을
// 선형 버퍼 하나로 두고, 주소 a 의 플레인 p 를 vram[a*4 + p] 에 둔다. 한 줄이 88바이트(352픽셀)
// 이므로 이 배치에서 픽셀 (x, y) 는 vram[(줄 시작 주소)*4 + x] 가 되어, 원본의 주소 계산을 그대로 옮길 수 있다.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace protocoss::video {

inline constexpr std::uint32_t kRowBytes = 88;          // VRAM 한 줄 (352픽셀)
inline constexpr std::uint32_t kVramBytes = 0x10000;    // 플레인당 64KB
inline constexpr std::uint32_t kPageWrap = 0xFFC0;      // 원본이 스크롤 버퍼를 감싸는 경계 (744줄)
inline constexpr int kVisibleWidth = 320;
inline constexpr int kVisibleHeight = 200;
// 화면 시작 주소 = 페이지 + 스크롤 + kVisibleOrigin. 보이는 영역의 원점은 가상 화면의 (16, 16) 이다.
inline constexpr std::uint32_t kVisibleOrigin = 16 * kRowBytes + 16 / 4;  // 0x584

class Vga {
public:
    Vga();

    // ---- VRAM ----
    std::uint8_t& At(std::uint32_t address, int plane) { return vram_[((address & (kVramBytes - 1)) << 2) | plane]; }
    std::uint8_t At(std::uint32_t address, int plane) const { return vram_[((address & (kVramBytes - 1)) << 2) | plane]; }
    // 쓰기 모드 1(래치 복사): 한 주소의 4플레인을 함께 옮긴다.
    void LatchCopy(std::uint32_t dst, std::uint32_t src);
    void ClearVram();

    // ---- CRTC ----
    void SetStartAddress(std::uint32_t address) { start_ = address & (kVramBytes - 1); }
    std::uint32_t StartAddress() const { return start_; }
    // 수평 픽셀 패닝 (0~3픽셀). 원본은 속성 레지스터 0x33 에 픽셀 x 2 를 쓴다.
    void SetPanning(int pixels) { panning_ = pixels & 3; }
    int Panning() const { return panning_; }

    // ---- DAC (6비트) ----
    void SetDac(int index, std::uint8_t r, std::uint8_t g, std::uint8_t b);
    const std::array<std::uint8_t, 768>& Dac() const { return dac_; }

    // 지금 화면에 보이는 320x200 을 인덱스 색으로 꺼낸다.
    void CaptureVisible(std::uint8_t* out) const;

    // ---- SVGA 640x480 256색 선형 화면 (엔딩 ENDING.EXE 가 쓴다) ----
    static constexpr int kHiResWidth = 640;
    static constexpr int kHiResHeight = 480;
    void SetHiRes(bool on);
    bool HiRes() const { return hires_on_; }
    std::uint8_t* HiResPixels() { return hires_.data(); }
    const std::uint8_t* HiResPixels() const { return hires_.data(); }

private:
    std::vector<std::uint8_t> vram_;
    std::array<std::uint8_t, 768> dac_{};
    std::uint32_t start_ = 0;
    int panning_ = 0;
    bool hires_on_ = false;
    std::vector<std::uint8_t> hires_;
};

// 원본 그리기 함수. 좌표는 원본과 같은 가상 화면 좌표(보이는 영역 원점 = (16, 16)), page 는 VRAM 주소.
// 플레인별 열 RLE 그림 (PROTOCOS.EXE 0x0002D11A)
void DrawPlanarSprite(Vga& vga, int x, int y, const std::uint8_t* data, std::uint32_t page);
// 같은 그림을 256바이트 색 변환표로 바꿔 그린다 (상태 이상 인물, 흐린 숫자, 0x0002CF03)
void DrawPlanarSpriteRemapped(Vga& vga, int x, int y, const std::uint8_t* data, const std::uint8_t* table,
                              std::uint32_t page);
// 그림 모양을 한 색으로 칠한다 (마법을 배울 때 번쩍임, 0x0002CE74)
void DrawPlanarSpriteSolid(Vga& vga, int x, int y, const std::uint8_t* data, std::uint8_t color, std::uint32_t page);
// 그림 모양대로 바탕 픽셀을 색 변환표로 바꾼다 (그림자, 0x0002D040)
void ShadePlanarSprite(Vga& vga, int x, int y, const std::uint8_t* data, const std::uint8_t* table,
                       std::uint32_t page);
// 8x8 맵 타일 (64바이트: 플레인 4개 x 8행 x 2바이트). x 는 4의 배수 (0x0002D19E)
void DrawTile8(Vga& vga, int x, int y, const std::uint8_t* tile, std::uint32_t page);
// 8x8 맵 타일, 0xFF 픽셀은 투명 (앞쪽 덮개 타일, 0x0002D1E6)
void DrawMaskedTile8(Vga& vga, int x, int y, const std::uint8_t* tile, std::uint32_t page);
// 1비트 글리프 (폭 8 또는 16, 높이 16, 한 줄에 폭/8 바이트, 최상위 비트가 왼쪽) 를 한 색으로 (0x0002D26E)
void DrawGlyph(Vga& vga, int x, int y, const std::uint8_t* glyph, int width, std::uint8_t color, std::uint32_t page);
// 사각형 안의 픽셀을 256바이트 색 변환표로 바꾼다 (반투명 그늘, 0x0002CF9D). w 는 4의 배수
void RemapRect(Vga& vga, int x, int y, int w, int h, const std::uint8_t* table, std::uint32_t page);
// 사각형 래치 복사, 원본 쪽이 kPageWrap 에서 감싼다. 줄당 (w/4 + 1)바이트 (0x0002CA5E)
void CopyRectWrapSource(Vga& vga, int x, int y, int w, int h, std::uint32_t dst_page, std::uint32_t src_page);
// 사각형 래치 복사, 대상 쪽이 kPageWrap 에서 감싼다. 줄당 (w/4)바이트 (0x0002CB5F)
void CopyRectWrapDest(Vga& vga, int x, int y, int w, int h, std::uint32_t dst_page, std::uint32_t src_page);

}  // namespace protocoss::video

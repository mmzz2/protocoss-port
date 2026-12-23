// 필드 맵과 타일셋 (docs/formats/map.md)
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace protocoss::formats {

// AREAnn.MDA / AREAnn.SDA: u32 개수, u32 오프셋 x 개수
std::optional<std::vector<std::uint32_t>> ParseOffsetTable(const std::vector<std::uint8_t>& file);

// AREAnn.SOC 안의 타일셋 하나 (0x0001E864)
struct Tileset {
    static constexpr int kTiles = 1000;
    static constexpr int kTileBytes = 64;  // 플레인 4개 x 8행 x 2바이트

    std::array<std::uint8_t, 768> palette{};                 // 6비트 VGA
    std::vector<std::uint8_t> tiles;                          // kTiles x kTileBytes
    std::array<std::uint16_t, kTiles> attr_a{};               // 0x0007D868
    std::array<std::uint16_t, kTiles> attr_b{};               // 0x0007B880
    std::array<std::uint8_t, 0x800> extra{};                  // 0x0007F240

    static std::optional<Tileset> Parse(const std::vector<std::uint8_t>& soc, std::uint32_t offset);
    const std::uint8_t* Tile(int index) const { return tiles.data() + static_cast<std::size_t>(index) * kTileBytes; }
};

// AREAnn.MAP 안의 맵 하나 (0x0001E1BC)
struct MapRecord {
    static constexpr int kHeaderBytes = 0x30;
    static constexpr int kScreenCols = 40;
    static constexpr int kScreenRows = 25;

    std::array<std::uint8_t, kHeaderBytes> header{};
    int width = 0;   // 칸 (8픽셀)
    int height = 0;
    std::vector<std::uint32_t> cells;  // 하위 12비트 = 타일 번호
    std::vector<std::array<std::uint8_t, 8>> anim_tiles;     // 0x0007E038 (머리 +0x21 개)
    std::vector<std::array<std::uint8_t, 0x36>> people;      // 0x0007157C (머리 +0x22 개)
    std::vector<std::array<std::uint8_t, 0x14>> triggers;    // 0x000715A0 (머리 +0x23 개)

    int Tileset() const { return header[0x20]; }
    bool HasEncounters() const { return header[0x24] != 0; }
    std::vector<int> Sfx() const;

    static std::optional<MapRecord> Parse(const std::vector<std::uint8_t>& file, std::uint32_t offset);
};

}  // namespace protocoss::formats

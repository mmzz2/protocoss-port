#include "core/formats/map.h"

#include <algorithm>

#include "core/formats/bytes.h"

namespace protocoss::formats {

std::optional<std::vector<std::uint32_t>> ParseOffsetTable(const std::vector<std::uint8_t>& file) {
    if (file.size() < 4) {
        return std::nullopt;
    }
    const std::size_t n = ReadU32(file, 0);
    if (4 + 4 * n > file.size()) {
        return std::nullopt;
    }
    std::vector<std::uint32_t> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = ReadU32(file, 4 + 4 * i);
    }
    return out;
}

std::optional<Tileset> Tileset::Parse(const std::vector<std::uint8_t>& soc, std::uint32_t offset) {
    const std::size_t need = 2 + 768 + kTiles * kTileBytes + 2 * kTiles * 2 + 0x800;
    if (offset + need > soc.size()) {
        return std::nullopt;
    }
    Tileset t;
    std::size_t p = offset + 2;
    std::copy_n(soc.begin() + p, 768, t.palette.begin());
    p += 768;
    t.tiles.assign(soc.begin() + p, soc.begin() + p + kTiles * kTileBytes);
    p += kTiles * kTileBytes;
    for (int i = 0; i < kTiles; ++i, p += 2) {
        t.attr_a[i] = ReadU16(soc, p);
    }
    for (int i = 0; i < kTiles; ++i, p += 2) {
        t.attr_b[i] = ReadU16(soc, p);
    }
    std::copy_n(soc.begin() + p, 0x800, t.extra.begin());
    return t;
}

std::vector<int> MapRecord::Sfx() const {
    std::vector<int> out;
    for (int i = 0; i < header[0x25] && 0x26 + i < kHeaderBytes; ++i) {
        out.push_back(header[0x26 + i]);
    }
    return out;
}

std::optional<MapRecord> MapRecord::Parse(const std::vector<std::uint8_t>& file, std::uint32_t offset) {
    if (offset + kHeaderBytes > file.size()) {
        return std::nullopt;
    }
    MapRecord m;
    std::copy_n(file.begin() + offset, kHeaderBytes, m.header.begin());
    m.width = m.header[2] * kScreenCols;
    m.height = m.header[3] * kScreenRows;
    std::size_t p = offset + kHeaderBytes;
    const std::size_t cells = static_cast<std::size_t>(m.width) * m.height;
    const std::size_t need = 4 * cells + 8 * m.header[0x21] + 0x36 * m.header[0x22] + 0x14 * m.header[0x23];
    if (p + need > file.size()) {
        return std::nullopt;
    }
    m.cells.resize(cells);
    for (std::size_t i = 0; i < cells; ++i, p += 4) {
        m.cells[i] = ReadU32(file, p);
    }
    auto take = [&](auto& list, int count) {
        list.resize(static_cast<std::size_t>(count));
        for (auto& item : list) {
            std::copy_n(file.begin() + p, item.size(), item.begin());
            p += item.size();
        }
    };
    take(m.anim_tiles, m.header[0x21]);
    take(m.people, m.header[0x22]);
    take(m.triggers, m.header[0x23]);
    return m;
}

}  // namespace protocoss::formats

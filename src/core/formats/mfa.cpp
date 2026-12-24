#include "core/formats/mfa.h"

#include <algorithm>
#include <cstring>

#include "core/formats/bytes.h"

namespace protocoss::formats {

std::optional<Mfa> Mfa::Parse(const std::vector<std::uint8_t>& file) {
    if (file.size() < 0x18 || std::memcmp(file.data(), "MUSIC FILE", 10) != 0) {
        return std::nullopt;
    }
    Mfa m;
    m.ticks_per_beat = ReadU32(file, 0x0E);
    const std::size_t count = ReadU16(file, 0x12);
    std::size_t at = 0x14 + count * 0x20;
    if (m.ticks_per_beat == 0 || at + 4 > file.size()) {
        return std::nullopt;
    }
    m.instruments.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(0x14 + i * 0x20), 0x20, m.instruments[i].begin());
    }
    const std::size_t length = ReadU32(file, at);
    at += 4;
    if (length == 0 || at + length > file.size()) {
        return std::nullopt;
    }
    m.events.assign(file.begin() + static_cast<std::ptrdiff_t>(at), file.begin() + static_cast<std::ptrdiff_t>(at + length));
    return m;
}

}  // namespace protocoss::formats

// 효과음 EFF: u32 길이 + 8비트 unsigned 모노 PCM. 원본은 11000Hz 로 재생한다
// (사운드 초기화 PROTOCOS.EXE 0x00010324).
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/formats/bytes.h"

namespace protocoss::formats {

inline constexpr int kEffSampleRate = 11000;

inline std::optional<std::vector<std::uint8_t>> ParseEff(const std::vector<std::uint8_t>& file) {
    if (file.size() < 4) {
        return std::nullopt;
    }
    const std::size_t n = ReadU32(file, 0);
    if (4 + n > file.size()) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(file.begin() + 4, file.begin() + 4 + static_cast<std::ptrdiff_t>(n));
}

}  // namespace protocoss::formats

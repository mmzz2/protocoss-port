// 리틀 엔디언 정수 읽기
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace protocoss::formats {

inline std::uint16_t ReadU16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

inline std::uint32_t ReadU32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

inline std::uint16_t ReadU16(const std::vector<std::uint8_t>& v, std::size_t o) { return ReadU16(v.data() + o); }
inline std::uint32_t ReadU32(const std::vector<std::uint8_t>& v, std::size_t o) { return ReadU32(v.data() + o); }

}  // namespace protocoss::formats

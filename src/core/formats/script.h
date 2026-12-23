// G&M 이벤트 스크립트 파일 (docs/formats/script.md).
// u32 크기, u16 이벤트 수 n, u16 오프셋 x n, 본문 (바이트마다 XOR 0x7F, 로더 0x00025AA8).
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/formats/bytes.h"

namespace protocoss::formats {

struct Script {
    std::vector<std::uint16_t> events;  // 본문 기준 오프셋
    std::vector<std::uint8_t> body;     // XOR 을 푼 본문

    static std::optional<Script> Parse(const std::vector<std::uint8_t>& file) {
        if (file.size() < 6) {
            return std::nullopt;
        }
        const std::size_t n = ReadU16(file, 4);
        const std::size_t body_at = 6 + 2 * n;
        if (body_at > file.size()) {
            return std::nullopt;
        }
        Script s;
        for (std::size_t i = 0; i < n; ++i) {
            s.events.push_back(ReadU16(file, 6 + 2 * i));
        }
        s.body.reserve(file.size() - body_at);
        for (std::size_t i = body_at; i < file.size(); ++i) {
            s.body.push_back(static_cast<std::uint8_t>(file[i] ^ 0x7F));
        }
        return s;
    }
};

}  // namespace protocoss::formats

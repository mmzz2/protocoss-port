#include "game/game_state.h"

#include "core/formats/bytes.h"

namespace protocoss::game {

std::optional<GameState> GameState::Parse(std::vector<std::uint8_t> file) {
    if (file.size() < kStateMinimumSize) {
        return std::nullopt;
    }
    GameState s;
    for (int i = 0; i < kVarCount; ++i) {
        s.vars_[static_cast<std::size_t>(i)] = formats::ReadU16(file, kStateVarsOffset + 2 * static_cast<std::size_t>(i));
    }
    // 원본은 끝의 검사 워드(XOR 0x7F7F)를 파일 날짜와 비교해, 다르면 돈과 소지품을 지운다 (수정 방지).
    // 파일 날짜는 복사하면 바뀌므로 포트는 이 검사를 하지 않는다.
    s.raw_ = std::move(file);
    return s;
}

std::uint32_t GameState::U32(std::size_t o) const { return formats::ReadU32(raw_, o); }

std::string GameState::LocationNameRaw() const {
    std::string out;
    for (std::size_t i = 0; i < 0x50 && raw_[i] != 0; ++i) {
        out += static_cast<char>(raw_[i]);
    }
    return out;
}

}  // namespace protocoss::game

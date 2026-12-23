#include "game/game_state.h"

#include <algorithm>
#include <ctime>
#include <stdexcept>
#include <string>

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

std::vector<std::uint8_t> GameState::Serialize(std::uint16_t dos_time) const {
    std::vector<std::uint8_t> out(raw_.begin(), raw_.begin() + static_cast<std::ptrdiff_t>(kStateVarsOffset));
    for (int i = 0; i < kVarCount; ++i) {
        const std::uint16_t v = vars_[static_cast<std::size_t>(i)];
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
    }
    const std::uint16_t check = dos_time ^ 0x7F7F;
    out.push_back(static_cast<std::uint8_t>(check));
    out.push_back(static_cast<std::uint8_t>(check >> 8));
    return out;
}

std::uint16_t GameState::DosTimeNow() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    return static_cast<std::uint16_t>((local.tm_hour << 11) | (local.tm_min << 5) | (local.tm_sec / 2));
}

void GameState::SetLocationNameRaw(const std::string& johab) {
    // 원본은 0x50바이트 칸에 sprintf 한다: 글자와 끝의 0 만 쓰고 그 뒤는 그대로 둔다 (세이브 바이트가 같도록).
    // 넘치는 이름은 없지만 칸 안으로 자른다.
    const std::size_t n = std::min<std::size_t>(johab.size(), 0x4F);
    std::copy(johab.begin(), johab.begin() + static_cast<std::ptrdiff_t>(n), raw_.begin());
    raw_[n] = 0;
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

namespace protocoss::game {

namespace {

// 원본 주소 -> 파일 위치 (0x0001BB74 의 읽기 순서)
struct Region {
    std::uint32_t addr;
    std::size_t offset;
    std::size_t size;
};
constexpr Region kRegions[] = {
    {0x7D818, 0x00, 0x50},          // 위치 이름
    {0x7B86C, 0x50, 4}, {0x7B874, 0x54, 4}, {0x7B864, 0x58, 4},  // 게임 시계 (시, 분, 초)
    {0x7E03C, 0x5C, 4},             // 지역
    {0x7D7F8, 0x60, 4}, {0x7D7FC, 0x64, 4}, {0x7D800, 0x68, 4},  // 맵, 스크롤
    {0x7E1E4, 0x6C, 4}, {0x7E1E8, 0x70, 4},                      // 주인공 위치
    {0x7E1F8, 0x74, 1}, {0x7E1FB, 0x75, 1}, {0x7E1FC, 0x76, 1},
    {0x7EA34, 0x77, 4},             // 돈
    {0x7EA38, 0x7B, 0x27},          // 아이템 개수 (ITEM.LST 순서)
    {0x7EA5F, 0xA2, 0xAF},          // 무기·방어구 개수 (WEAPON.LST 순서)
    {0x7EB10, 0x151, 11 * 0x99},    // 동료 11명
    {0x80AFC, 0x7E4, 7 * 0x2E},     // 소환수 7
};

}  // namespace

std::size_t GameState::Offset(std::uint32_t addr, std::size_t bytes) const {
    for (const Region& r : kRegions) {
        if (addr >= r.addr && addr + bytes <= r.addr + r.size) {
            return r.offset + (addr - r.addr);
        }
    }
    throw std::runtime_error("GameState: address not in save data: " + std::to_string(addr));
}

std::uint8_t& GameState::Mem8(std::uint32_t addr) { return raw_[Offset(addr, 1)]; }

bool GameState::Contains(std::uint32_t addr) const {
    for (const Region& r : kRegions) {
        if (addr >= r.addr && addr < r.addr + r.size) {
            return true;
        }
    }
    return false;
}

std::uint16_t GameState::Mem16(std::uint32_t addr) const { return formats::ReadU16(raw_, Offset(addr, 2)); }

void GameState::SetMem16(std::uint32_t addr, std::uint16_t value) {
    const std::size_t o = Offset(addr, 2);
    raw_[o] = static_cast<std::uint8_t>(value);
    raw_[o + 1] = static_cast<std::uint8_t>(value >> 8);
}

std::int32_t GameState::Mem32(std::uint32_t addr) const {
    return static_cast<std::int32_t>(formats::ReadU32(raw_, Offset(addr, 4)));
}

void GameState::SetMem32(std::uint32_t addr, std::int32_t value) {
    const std::size_t o = Offset(addr, 4);
    for (int i = 0; i < 4; ++i) {
        raw_[o + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> (8 * i));
    }
}

}  // namespace protocoss::game

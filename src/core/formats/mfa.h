// 음악 MFA ("MUSIC FILE"): 원본 사운드 드라이버 (PROTOCOS.EXE 0x000662D6) 가 읽는 형식.
//
//   +0x00  "MUSIC FILE" (10)
//   +0x0B  u8 x 3   (드라이버는 읽어 두기만 한다)
//   +0x0E  u32      4분음표당 틱 수 (템포 이벤트의 나눗수)
//   +0x12  u16      악기 수 n
//   +0x14  0x20 x n 악기 (AdLib 음색: 모듈레이터 14바이트 + 캐리어 14바이트 + 여분 4)
//   ....   u32      이벤트 길이, 이어서 이벤트
//
// 이벤트 열은 [가변 길이 시간값][이벤트] 의 되풀이이며 맨 앞도 시간값이다. 자세한 것은 docs/formats/mfa.md.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace protocoss::formats {

struct Mfa {
    std::uint32_t ticks_per_beat = 0;
    std::vector<std::array<std::uint8_t, 0x20>> instruments;
    std::vector<std::uint8_t> events;

    static std::optional<Mfa> Parse(const std::vector<std::uint8_t>& file);
};

}  // namespace protocoss::formats

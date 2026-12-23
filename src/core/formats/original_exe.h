// 사용자의 원본 실행 파일에서 데이터를 읽는다.
//
// 본 게임 실행 파일은 PROTOCOS.FNT 아카이브 안에 압축되어 있다(docs/01-game-analysis.md 2.2절).
// 엔진은 원본 코드를 실행하지 않지만, 실행 파일 안에 있는 짧은 UI 문구(예: 아이템 획득 메시지)는
// 저장소에 옮겨 적지 않고 여기서 원본 주소로 읽어 쓴다.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace protocoss::formats {

// PROTOCOS.FNT 같은 아카이브에서 이름이 name 인 항목을 푼다 (tools/fnt_extract.py 와 같은 알고리즘).
std::optional<std::vector<std::uint8_t>> ExtractArchiveEntry(const std::vector<std::uint8_t>& archive,
                                                             const std::string& name);

// LE 실행 파일. 원본의 가상 주소(기준 0x10000 평면 이미지의 주소)로 바이트를 읽는다.
class LeImage {
public:
    static std::optional<LeImage> Parse(std::vector<std::uint8_t> exe);

    // addr 의 바이트. 객체 밖이거나 파일에 없는 부분(BSS)이면 nullopt.
    std::optional<std::uint8_t> Byte(std::uint32_t addr) const;
    // addr 에서 NUL 앞까지 (최대 max 바이트)
    std::string String(std::uint32_t addr, std::size_t max = 256) const;

private:
    struct Object {
        std::uint32_t base, size, first_page, page_count;
    };
    std::vector<std::uint8_t> exe_;
    std::vector<Object> objects_;
    std::uint32_t page_map_ = 0, data_pages_ = 0, page_size_ = 0, page_count_ = 0, last_page_ = 0;
};

}  // namespace protocoss::formats

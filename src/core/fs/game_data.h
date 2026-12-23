// 원본 게임 파일 읽기.
//
// 원본 코드는 ".\GRP\STATMENU.IMG", ".\DATA\save%d.dat" 처럼 대소문자가 섞인 DOS 경로를 쓴다.
// DOS 는 대소문자를 가리지 않으므로 여기서도 대소문자를 무시하고 찾는다.
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/fs/data_locator.h"

namespace protocoss::fs {

class GameData {
public:
    explicit GameData(DataLocation location);

    bool Valid() const { return location_.source != DataSource::kNone; }
    const DataLocation& Location() const { return location_; }

    // DOS 경로(".\GRP\A.IMG", "GRP/A.IMG" 모두 가능)의 파일 전체를 읽는다. 없으면 nullopt.
    std::optional<std::vector<std::uint8_t>> Read(std::string_view dos_path) const;

private:
    std::optional<std::string> Resolve(std::string_view dos_path) const;
    const std::vector<std::string>& ListDirectory(const std::string& dir) const;
    void LoadAssetIndex();

    DataLocation location_;
    mutable std::mutex mutex_;
    mutable std::unordered_map<std::string, std::vector<std::string>> dir_cache_;
    // 에셋: 대문자 상대 경로 -> 실제 상대 경로 (personal 빌드가 만드는 색인 파일에서 읽는다)
    std::unordered_map<std::string, std::string> asset_index_;
};

// 파일 이름 비교용 대문자화 (ASCII 만)
std::string ToUpperAscii(std::string_view s);

// ".\GRP\A.IMG" -> {"GRP", "A.IMG"}
std::vector<std::string> SplitDosPath(std::string_view dos_path);

}  // namespace protocoss::fs

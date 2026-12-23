// 세이브 파일 네 칸 (원본 .\DATA\save0.dat ~ save3.dat) 을 읽고 쓰는 곳.
//
// 원본은 게임 폴더의 DATA 에 쓴다. 포트는 게임 데이터를 읽기 전용으로 두고(APK 에셋일 수도 있다),
// 세이브는 앱 전용 쓰기 폴더에 둔다. 그 폴더에 아직 없는 칸은 게임 데이터의 DATA\SAVEn.DAT 를
// 읽는다. 원본에서 쓰던 세이브를 그대로 이어 할 수 있다 (가져오기).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace protocoss::fs {
class GameData;
}

namespace protocoss::game {

class SaveStore {
public:
    static constexpr int kSlots = 4;

    // dir: 끝에 '/' 가 있거나 비어 있는 쓰기 폴더. 비어 있으면 쓰지 못하고 게임 데이터에서만 읽는다.
    SaveStore(std::string dir, const fs::GameData* data) : dir_(std::move(dir)), data_(data) {}

    std::optional<std::vector<std::uint8_t>> Read(int slot) const;
    bool Write(int slot, const std::vector<std::uint8_t>& bytes) const;

    const std::string& Directory() const { return dir_; }

private:
    std::string PathOf(int slot) const;

    std::string dir_;
    const fs::GameData* data_;
};

}  // namespace protocoss::game

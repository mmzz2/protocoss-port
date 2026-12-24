// 앱 설정 (원본 게임에는 없는 것). 저장 폴더의 settings.txt 에 "이름=값" 줄로 남긴다.
#pragma once

#include <string>

namespace protocoss::app {

struct Settings {
    int touch_mode = 0;  // TouchMode: 0 보임, 1 흐림, 2 숨김

    static Settings Load(const std::string& dir);
    void Save(const std::string& dir) const;
};

}  // namespace protocoss::app

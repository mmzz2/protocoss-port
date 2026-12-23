// 원본 게임 데이터가 있는 곳을 찾는다.
//
// 이 저장소에는 원본 데이터가 없다. 판에 따라 찾는 위치가 다르다 (docs/02-porting-plan.md 3.4절).
//   dev      : --data <폴더>, 환경 변수 PROTOCOSS_DATA, 저장소의 private/protocoss/
//   personal : APK 에셋의 game/ (빌드할 때 함께 넣는다)
//   pub      : 앱 전용 저장소의 game/ (사용자가 가져온 원본)
#pragma once

#include <string>

namespace protocoss::fs {

enum class DataSource {
    kNone,       // 찾지 못함
    kDirectory,  // 일반 폴더 (파일 이름 대소문자가 원본과 다를 수 있다)
    kAssets,     // Android APK 에셋 (SDL_IOFromFile 의 상대 경로)
};

struct DataLocation {
    DataSource source = DataSource::kNone;
    std::string root;  // 끝에 '/'가 붙은 경로. kAssets 이면 에셋 안의 상대 경로
};

DataLocation LocateGameData(int argc, char** argv);

const char* ToString(DataSource source);

}  // namespace protocoss::fs

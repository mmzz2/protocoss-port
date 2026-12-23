#include "core/fs/data_locator.h"

#include <SDL3/SDL.h>

#include <cstring>
#include <vector>

namespace protocoss::fs {

namespace {

// 원본 데이터 폴더인지 판단할 때 확인하는 파일 (루트 기준).
constexpr const char* kMarkerFile = "HANGUL.FNT";

std::string WithSlash(std::string path) {
    if (!path.empty() && path.back() != '/' && path.back() != '\\') {
        path += '/';
    }
    return path;
}

// DOS 파일 이름은 대소문자를 가리지 않으므로 폴더에서는 대소문자 무시로 찾는다.
bool DirectoryHasMarker(const std::string& root) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(root.c_str(), &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        return false;
    }
    int count = 0;
    char** found = SDL_GlobDirectory(root.c_str(), kMarkerFile, SDL_GLOB_CASEINSENSITIVE, &count);
    SDL_free(found);
    return count > 0;
}

[[maybe_unused]] bool AssetsHaveMarker(const std::string& root) {
    const std::string path = root + kMarkerFile;
    SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
    if (!io) {
        return false;
    }
    SDL_CloseIO(io);
    return true;
}

[[maybe_unused]] DataLocation FromDirectoryCandidates(const std::vector<std::string>& candidates) {
    for (const std::string& candidate : candidates) {
        const std::string root = WithSlash(candidate);
        if (DirectoryHasMarker(root)) {
            return {DataSource::kDirectory, root};
        }
        SDL_Log("data: not found in %s", root.c_str());
    }
    return {};
}

}  // namespace

DataLocation LocateGameData(int argc, char** argv) {
#if defined(PROTOCOSS_EDITION_personal) && defined(SDL_PLATFORM_ANDROID)
    (void)argc;
    (void)argv;
    if (AssetsHaveMarker("game/")) {
        return {DataSource::kAssets, "game/"};
    }
    SDL_Log("data: APK assets do not contain game data");
    return {};
#elif defined(SDL_PLATFORM_ANDROID)
    (void)argc;
    (void)argv;
    // 공개판: 사용자가 가져온 데이터를 앱 전용 저장소에 둔다 (9단계에서 가져오기 화면을 만든다).
    std::vector<std::string> candidates;
    if (char* pref = SDL_GetPrefPath("", "protocoss")) {
        candidates.push_back(std::string(pref) + "game");
        SDL_free(pref);
    }
    return FromDirectoryCandidates(candidates);
#else
    std::vector<std::string> candidates;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--data") == 0) {
            candidates.push_back(argv[i + 1]);
        }
    }
    if (const char* env = SDL_getenv("PROTOCOSS_DATA")) {
        candidates.push_back(env);
    }
    // 저장소 루트에서 실행하거나, work/build/<구성>/ 아래의 실행 파일을 바로 실행하는 경우
    candidates.push_back("private/protocoss");
    if (const char* base = SDL_GetBasePath()) {
        candidates.push_back(std::string(base) + "../../../private/protocoss");
        candidates.push_back(std::string(base) + "../../private/protocoss");
    }
    return FromDirectoryCandidates(candidates);
#endif
}

const char* ToString(DataSource source) {
    switch (source) {
        case DataSource::kNone: return "none";
        case DataSource::kDirectory: return "directory";
        case DataSource::kAssets: return "assets";
    }
    return "?";
}

}  // namespace protocoss::fs

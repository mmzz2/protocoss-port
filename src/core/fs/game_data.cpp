#include "core/fs/game_data.h"

#include <SDL3/SDL.h>

namespace protocoss::fs {

namespace {

// personal 빌드가 에셋 game/ 에 넣는 파일 목록 (한 줄에 상대 경로 하나, '/' 구분)
constexpr const char* kAssetIndexName = "protocoss-index.txt";

SDL_EnumerationResult SDLCALL CollectEntry(void* userdata, const char* /*dirname*/, const char* fname) {
    static_cast<std::vector<std::string>*>(userdata)->emplace_back(fname);
    return SDL_ENUM_CONTINUE;
}

std::optional<std::vector<std::uint8_t>> ReadAll(const std::string& path) {
    size_t size = 0;
    void* data = SDL_LoadFile(path.c_str(), &size);
    if (!data) {
        return std::nullopt;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::vector<std::uint8_t> out(bytes, bytes + size);
    SDL_free(data);
    return out;
}

}  // namespace

std::string ToUpperAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::vector<std::string> SplitDosPath(std::string_view dos_path) {
    std::vector<std::string> parts;
    std::string current;
    for (char c : dos_path) {
        if (c == '\\' || c == '/') {
            if (!current.empty() && current != ".") {
                parts.push_back(current);
            }
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty() && current != ".") {
        parts.push_back(current);
    }
    return parts;
}

GameData::GameData(DataLocation location) : location_(std::move(location)) {
    if (location_.source == DataSource::kAssets) {
        LoadAssetIndex();
    }
}

void GameData::LoadAssetIndex() {
    auto index = ReadAll(location_.root + kAssetIndexName);
    if (!index) {
        SDL_Log("data: asset index %s missing, using exact file names", kAssetIndexName);
        return;
    }
    std::string line;
    auto flush = [&] {
        if (!line.empty()) {
            asset_index_.emplace(ToUpperAscii(line), line);
        }
        line.clear();
    };
    for (std::uint8_t b : *index) {
        if (b == '\n' || b == '\r') {
            flush();
        } else {
            line += static_cast<char>(b);
        }
    }
    flush();
}

const std::vector<std::string>& GameData::ListDirectory(const std::string& dir) const {
    auto it = dir_cache_.find(dir);
    if (it != dir_cache_.end()) {
        return it->second;
    }
    std::vector<std::string> entries;
    SDL_EnumerateDirectory(dir.c_str(), CollectEntry, &entries);
    return dir_cache_.emplace(dir, std::move(entries)).first->second;
}

std::optional<std::string> GameData::Resolve(std::string_view dos_path) const {
    const std::vector<std::string> parts = SplitDosPath(dos_path);
    if (parts.empty()) {
        return std::nullopt;
    }
    if (location_.source == DataSource::kAssets) {
        std::string joined;
        for (const auto& p : parts) {
            joined += (joined.empty() ? "" : "/") + p;
        }
        auto it = asset_index_.find(ToUpperAscii(joined));
        return location_.root + (it != asset_index_.end() ? it->second : joined);
    }
    if (location_.source != DataSource::kDirectory) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    std::string path = location_.root;
    for (const auto& part : parts) {
        const std::string wanted = ToUpperAscii(part);
        bool found = false;
        for (const auto& entry : ListDirectory(path)) {
            if (ToUpperAscii(entry) == wanted) {
                path += entry;
                found = true;
                break;
            }
        }
        if (!found) {
            return std::nullopt;
        }
        if (&part != &parts.back()) {
            path += '/';
        }
    }
    return path;
}

std::optional<std::vector<std::uint8_t>> GameData::Read(std::string_view dos_path) const {
    auto path = Resolve(dos_path);
    if (!path) {
        return std::nullopt;
    }
    return ReadAll(*path);
}

}  // namespace protocoss::fs

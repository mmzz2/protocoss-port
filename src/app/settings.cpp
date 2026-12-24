#include "app/settings.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <sstream>

#include "game/cheats.h"

namespace protocoss::app {

Settings Settings::Load(const std::string& dir) {
    Settings s;
    size_t size = 0;
    void* data = SDL_LoadFile((dir + "settings.txt").c_str(), &size);
    if (!data) {
        return s;
    }
    std::istringstream in(std::string(static_cast<const char*>(data), size));
    SDL_free(data);
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const long value = std::strtol(line.c_str() + eq + 1, nullptr, 10);
        if (key == "touch_mode" && value >= 0 && value <= 2) {
            s.touch_mode = static_cast<int>(value);
        } else if (key == "cheats" && value >= 0) {
            s.cheats = static_cast<std::uint32_t>(value) & game::kAllCheats;
        }
    }
    return s;
}

void Settings::Save(const std::string& dir) const {
    const std::string text =
        "touch_mode=" + std::to_string(touch_mode) + "\n" + "cheats=" + std::to_string(cheats) + "\n";
    if (!SDL_SaveFile((dir + "settings.txt").c_str(), text.data(), text.size())) {
        SDL_Log("settings: cannot save: %s", SDL_GetError());
    }
}

}  // namespace protocoss::app

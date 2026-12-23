#include "game/save_store.h"

#include <SDL3/SDL.h>

#include "core/fs/game_data.h"

namespace protocoss::game {

std::string SaveStore::PathOf(int slot) const { return dir_ + "save" + std::to_string(slot) + ".dat"; }

std::optional<std::vector<std::uint8_t>> SaveStore::Read(int slot) const {
    if (slot < 0 || slot >= kSlots) {
        return std::nullopt;
    }
    if (!dir_.empty()) {
        std::size_t size = 0;
        if (void* p = SDL_LoadFile(PathOf(slot).c_str(), &size)) {
            std::vector<std::uint8_t> bytes(static_cast<std::uint8_t*>(p), static_cast<std::uint8_t*>(p) + size);
            SDL_free(p);
            return bytes;
        }
    }
    if (data_) {
        return data_->Read(".\\DATA\\save" + std::to_string(slot) + ".dat");
    }
    return std::nullopt;
}

bool SaveStore::Write(int slot, const std::vector<std::uint8_t>& bytes) const {
    if (slot < 0 || slot >= kSlots || dir_.empty()) {
        return false;
    }
    if (!SDL_SaveFile(PathOf(slot).c_str(), bytes.data(), bytes.size())) {
        SDL_Log("save: cannot write slot %d: %s", slot, SDL_GetError());
        return false;
    }
    return true;
}

}  // namespace protocoss::game

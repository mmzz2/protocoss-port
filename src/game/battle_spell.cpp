// 전투 마법 효과 (동료 0x00071DF4 표, 몬스터 0x00071C98 표). battle.h 참고.
#include <SDL3/SDL.h>

#include "game/battle.h"

namespace protocoss::game {

void Battle::PartySpell(int n) {
    SDL_Log("battle: party spell %d effect is not implemented yet", n);
}

void Battle::MonsterSpell(int n) {
    SDL_Log("battle: monster spell %d effect is not implemented yet", n);
}

}  // namespace protocoss::game

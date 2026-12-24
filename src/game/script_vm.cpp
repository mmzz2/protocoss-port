#include "game/script_vm.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <string>

#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/menu.h"
#include "game/scenes/ending.h"

namespace protocoss::game {

// 0x00012688: 소환수 kind 의 기록을 SB_PARA.LST 의 레벨 level 칸으로 채운다 (스크립트 0x0E, 전투에서 레벨이 오를 때)
void GainSummon(Engine& e, GameState& state, int kind, int level) {
    const auto table = e.ReadOrThrow(".\\DATA\\SB_PARA.LST");
    const std::size_t at = static_cast<std::size_t>(kind) * 0xE6 + static_cast<std::size_t>(level - 1) * 0x2E;
    if (level <= 0 || kind < 0 || kind >= 7 || at + 0x2E > table.size()) {
        throw EngineError("bad summon " + std::to_string(kind) + " level " + std::to_string(level));
    }
    const std::uint32_t base = 0x80AFC + 0x2E * static_cast<std::uint32_t>(kind);
    for (std::uint32_t i = 0; i < 0x2E; ++i) {
        state.Mem8(base + i) = table[at + i];
    }
    state.Mem8(base) = 1;
    state.Mem8(base + 0x24) = static_cast<std::uint8_t>(level);
}

void ScriptVm::LoadArea(int area) {
    field_.LoadArea(area);
    char path[64];
    std::snprintf(path, sizeof(path), ".\\DATA\\AREA%02d.G&M", area);
    script_ = formats::Script::Parse(e_.ReadOrThrow(path));
    if (!script_) {
        throw EngineError(std::string("broken script ") + path);
    }
    area_ = area;
}

std::uint16_t ScriptVm::Word() {
    if (ip_ + 2 > script_->body.size()) {
        throw EngineError("script ran past the end");
    }
    const std::uint16_t v = formats::ReadU16(script_->body.data() + ip_);
    ip_ += 2;
    return v;
}

std::uint16_t ScriptVm::Value(std::uint16_t operand) {
    return (operand & 0x8000) ? state_.Var(operand & 0x7FFF) : operand;
}

void ScriptVm::SkipString() {
    while (ip_ < script_->body.size() && script_->body[ip_] != 0) {
        ++ip_;
    }
    ++ip_;
}

// 동료 레코드 (0x0007EB10 + n x 0x99) 안의 위치
namespace {
constexpr std::uint32_t kParty = 0x7EB10;
constexpr std::uint32_t kPartyStride = 0x99;
}  // namespace

// 0x0001255C: 동료 n 이 들어온다. 이미 있거나 다섯 명이 넘으면 원본은 오류로 멈춘다.
void ScriptVm::JoinParty(int n) {
    int members = 0;
    for (int i = 0; i < 11; ++i) {
        members += state_.Mem8(kParty + kPartyStride * static_cast<std::uint32_t>(i) + 0x0A) == 1;
    }
    const std::uint32_t base = kParty + kPartyStride * static_cast<std::uint32_t>(n);
    if (members > 4 || n > 10 || state_.Mem8(base + 0x0A) == 1) {
        throw EngineError("script: cannot add party member " + std::to_string(n));
    }
    state_.Mem8(base + 0x0A) = 1;
    state_.Mem8(base + 0x87) = 1;
    state_.Mem8(base + 0x0F) = state_.Mem8(base + 0x11);  // 체력 = 최대 체력 (u16)
    state_.Mem8(base + 0x10) = state_.Mem8(base + 0x12);
    state_.Mem8(base + 0x13) = state_.Mem8(base + 0x15);  // 마력 = 최대 마력
    state_.Mem8(base + 0x14) = state_.Mem8(base + 0x16);
    const std::uint8_t k = state_.Mem8(base + 0x32);
    if (k != 0) {
        state_.Mem8(base + 0x6E + k) = state_.Mem8(base + 0x7A + k);
    }
}

// 0x00012F4C: 동료 n 이 떠난다. 장착한 구슬(번호 0xA3 이상)은 소지품으로 돌려놓는다.
void ScriptVm::LeaveParty(int n) {
    const std::uint32_t base = kParty + kPartyStride * static_cast<std::uint32_t>(n);
    if (n == 0 || state_.Mem8(base + 0x0A) == 0) {
        throw EngineError("script: party member " + std::to_string(n) + " is not in the party");
    }
    state_.Mem8(base + 0x0A) = 0;
    for (int slot = 4; slot < 6; ++slot) {
        std::uint8_t& item = state_.Mem8(base + 0x88 + static_cast<std::uint32_t>(slot));
        if (item > 0xA2 && item != 0xFF) {
            ++state_.Mem8(0x7EA5F + item);
            item = 0xFF;
            state_.Mem8(base + 0x32) = 0;
        }
    }
}

// 0x00013E1C: 구슬 세 개('?', 'B', 'C' 번 무기)를 소지품이나 동료 1·3·4·7 의 장착에서 하나씩 쓴다.
// 셋 다 있으면 변수 181 = 1. 아이템 0x1F 가 있으면 하나 쓰고 변수 182 = 1.
void ScriptVm::CheckOrbs() {
    static constexpr int kMembers[4] = {1, 3, 4, 7};
    int found = 0;
    const struct { std::uint8_t id; int bit; } orbs[3] = {{'?', 1}, {'B', 2}, {'C', 4}};
    for (const auto& orb : orbs) {
        std::uint8_t& count = state_.Mem8(0x7EA5F + orb.id);
        if (count != 0) {
            --count;
            found += orb.bit;
            continue;
        }
        for (int m : kMembers) {
            const std::uint32_t base = kParty + kPartyStride * static_cast<std::uint32_t>(m);
            std::uint8_t* hit = nullptr;
            if (state_.Mem8(base + 0x8A) == orb.id) hit = &state_.Mem8(base + 0x8A);
            else if (state_.Mem8(base + 0x8B) == orb.id) hit = &state_.Mem8(base + 0x8B);
            if (hit) {
                *hit = 0xFF;
                found += orb.bit;
                break;
            }
        }
    }
    if (found == 7) {
        state_.Var(181) = 1;
    }
    std::uint8_t& item = state_.Mem8(0x7EA38 + 0x1F);
    if (item != 0) {
        --item;
        state_.Var(182) = 1;
    }
}

// 0x00013DA0: 'K' 번 무기를 소지품이나 동료 6 의 장착(0x0007EF30, 0x0007EF31)에서 하나 쓰면 변수 116 = 1.
// 아이템 0x1E 가 있으면 하나 쓰고 변수 112 = 1.
void ScriptVm::CheckK() {
    std::uint8_t& count = state_.Mem8(0x7EA5F + 'K');
    const std::uint32_t base = kParty + kPartyStride * 6;
    if (count != 0) {
        --count;
        state_.Var(116) = 1;
    } else if (state_.Mem8(base + 0x8A) == 'K') {
        state_.Mem8(base + 0x8A) = 0xFF;
        state_.Var(116) = 1;
    } else if (state_.Mem8(base + 0x8B) == 'K') {
        state_.Mem8(base + 0x8B) = 0xFF;
        state_.Var(116) = 1;
    }
    std::uint8_t& item = state_.Mem8(0x7EA38 + 0x1E);
    if (item != 0) {
        --item;
        state_.Var(112) = 1;
    }
}

// 잠을 자면 원본은 지금 사건을 인자 0 으로 처음부터 다시 실행하고 (0x00025304(0)), 끝나면 여관 명령 다음으로
// 돌아온다. 다시 실행한 사건이 지역을 바꾸면 원래 스크립트는 더 이어 가지 않는다 (원본은 바뀐 스크립트의
// 같은 자리에서 이어 가 버린다). 원본은 부르기 깊이도 함께 쓰지만, 포트는 안쪽 실행에 새 스택을 준다.
bool ScriptVm::AfterInn() {
    const std::size_t ip = ip_;
    const std::vector<std::uint16_t> stack = stack_;
    const bool pending = change_pending_;
    const int next = next_area_;
    const int area = area_;
    Run(0);
    if (area_ != area) {
        change_pending_ = false;
        return false;
    }
    ip_ = ip;
    stack_ = stack;
    change_pending_ = pending;
    next_area_ = next;
    return true;
}

void ScriptVm::Run(std::uint16_t param) {
    // 자동 연출이 안에서 다른 사건을 부를 수 있다 (field_autoanim.cpp). 원본 인터프리터 (0x00025304) 는
    // 실행 위치를 지역 변수로 두므로, 안쪽 실행이 끝나면 바깥 사건의 위치와 스택을 되돌린다.
    struct Restore {
        ScriptVm& vm;
        std::size_t ip;
        std::vector<std::uint16_t> stack;
        bool pending;
        ~Restore() {
            vm.ip_ = ip;
            vm.stack_ = std::move(stack);
            vm.change_pending_ = pending;
        }
    } restore{*this, ip_, stack_, change_pending_};
    while (true) {
        const std::uint16_t event = state_.Var(0);
        if (!script_ || event >= script_->events.size()) {
            throw EngineError("script event out of range: " + std::to_string(event));
        }
        state_.Var(1) = param;
        ip_ = script_->events[event];
        stack_.clear();
        change_pending_ = false;
        while (Step()) {
        }
        if (!change_pending_) {
            return;
        }
        // 0x0001EE14: 지역을 다시 열고 새 이벤트를 이어서 실행한다.
        LoadArea(next_area_);
        param = state_.Var(1);
    }
}

bool ScriptVm::Step() {
    if (ip_ >= script_->body.size()) {
        throw EngineError("script ran past the end");
    }
    const std::uint8_t op = script_->body[ip_++];
    switch (op) {
        case 0x01: {  // 지역·이벤트 바꾸기 (0x00025C8C)
            next_area_ = Word();
            state_.Var(0) = Word();
            state_.Var(1) = Word();
            change_pending_ = true;
            return true;
        }
        case 0x02:    // 맵 이동 (0x0001EE50)
        case 0x16: {  // 필드 진입 (0x0001F188)
            FieldEntry entry;
            entry.map = Word();
            entry.scroll_x = Word();
            entry.scroll_y = Word();
            entry.player_x = Word();
            entry.player_y = Word();
            entry.frame = Word();
            entry.layer = Word();
            entry.music = Word();
            if (op == 0x16) {
                field_.Enter(entry);
            } else {
                field_.MoveTo(entry);
            }
            return true;
        }
        case 0x00: {  // 자동 연출 (0x00010A54)
            const std::uint16_t index = Word();
            const std::uint16_t fade = Word();
            const std::uint16_t music = Word();
            field_.AutoAnimation(index, fade != 0, music);
            return true;
        }
        case 0x03: {  // 대사 (0x0001F8B0)
            const std::size_t start = ip_;
            SkipString();
            field_.Say(std::string(script_->body.begin() + static_cast<std::ptrdiff_t>(start),
                                   script_->body.begin() + static_cast<std::ptrdiff_t>(ip_ - 1)));
            return true;
        }
        case 0x1A: {  // VIS 재생: 파일 이름, 장면 간격 (BIOS 틱), 곡, 필드로 돌아오기
            const std::size_t start = ip_;
            SkipString();
            const std::string name(script_->body.begin() + static_cast<std::ptrdiff_t>(start),
                                   script_->body.begin() + static_cast<std::ptrdiff_t>(ip_ - 1));
            const int ticks = Value(Word());
            const int music = Value(Word());
            const int restore = Value(Word());
            field_.PlayVis(name, ticks, music, restore != 0);
            return true;
        }
        case 0x1B:
            field_.Panorama();
            return true;
        case 0x18:
            field_.CloseTextBox();
            return true;
        case 0x19:
            field_.OpenTextBox();
            return true;
        case 0x17: {  // 지역 이름 표시 (0x0001EB30)
            const std::size_t start = ip_;
            SkipString();
            field_.ShowLocationName(std::string(script_->body.begin() + static_cast<std::ptrdiff_t>(start),
                                                script_->body.begin() + static_cast<std::ptrdiff_t>(ip_ - 1)));
            return true;
        }
        case 0x0F:
            field_.SwapTilesAround();
            return true;
        case 0x0A:
            field_.Door(Word());
            return true;
        case 0x06: {  // 전투 (0x000122B0): 몬스터 무리 번호, 0 이면 필드로 돌아가 다시 그린다
            const std::uint16_t group = Word();
            const std::uint16_t flag = Word();
            if (shops_.battle) {
                shops_.battle(group, flag);
            }
            return true;
        }
        case 0x10: {  // 아이템·무기 상점 (0x00029A1C)
            const std::uint16_t number = Word();
            const std::uint16_t kind = Word();
            if (shops_.shop) {
                shops_.shop(number, kind);
            }
            return true;
        }
        case 0x0B: {  // 마법 상점 (0x0002AA0C)
            const std::uint16_t number = Word();
            if (shops_.magic_shop) {
                shops_.magic_shop(number);
            }
            return true;
        }
        case 0x0C: {  // 여관 (0x0002B3CC)
            const std::uint16_t number = Word();
            if (shops_.inn && shops_.inn(number)) {
                return AfterInn();
            }
            return true;
        }
        case 0x11: {
            const std::uint16_t index = Word();
            const std::uint16_t amount = Word();
            const std::uint16_t kind = Word();
            field_.GainNotice(index, amount, kind);
            return true;
        }
        case 0x0D:
            JoinParty(Word());
            return true;
        case 0x13:
            LeaveParty(Word());
            return true;
        case 0x14:  // 소환수를 잃는다 (0x00013014)
            state_.Mem8(0x80AFC + 0x2E * static_cast<std::uint32_t>(Word())) = 0;
            return true;
        case 0x0E: {  // 소환수 kind 를 레벨 level 로 얻는다
            const std::uint16_t kind = Word();
            const std::uint16_t level = Word();
            GainSummon(e_, state_, kind, level);
            return true;
        }
        case 0x04:
            CheckOrbs();
            return true;
        case 0x05:
            CheckK();
            return true;
        case 0x07:  // 0x00010028: 어두워지며 음악을 줄이고 ENDING.EXE 를 실행한 뒤 게임을 끝낸다
            for (int step = 0x40; step >= 0; --step) {
                if (e_.faded_in) {
                    e_.SetDacFraction(step, 0x40);
                }
                e_.SetMusicVolume(e_.music_volume * step >> 6);
            }
            e_.StopMusic();
            RunEnding(e_);
            e_.Vga().ClearVram();
            throw QuitToTitle();  // 원본은 DOS 로 나간다. 포트는 타이틀로 돌아간다.
        case 0x08:
            e_.FadeIn();
            return true;
        case 0x09:
            e_.FadeOut();
            return true;
        case 0x12:
            return true;
        case 0x15:
            e_.PlaySfx(Word());
            return true;
        case 0xF0: {  // var[a] == b 이면 c 로
            const std::uint16_t a = Word();
            const std::uint16_t b = Word();
            const std::uint16_t target = Word();
            if (state_.Var(a) == b) {
                ip_ = target;
            }
            return true;
        }
        case 0xF1:  // 돌아가기. 쌓인 것이 없으면 끝
            if (stack_.empty()) {
                return false;
            }
            ip_ = stack_.back();
            stack_.pop_back();
            return true;
        case 0xF2: {
            const std::uint16_t a = Word();
            state_.Var(a & 0x7FFF) = Value(Word());
            return true;
        }
        case 0xF3: case 0xF4: case 0xF5: case 0xF6: case 0xF7: {
            const std::uint16_t dest = Word() & 0x7FFF;
            const std::uint16_t x = Value(Word());
            const std::uint16_t y = Value(Word());
            std::uint16_t r = 0;
            switch (op) {
                case 0xF3: r = y ? static_cast<std::uint16_t>(x % y) : 0; break;
                case 0xF4: r = y ? static_cast<std::uint16_t>(x / y) : 0; break;
                case 0xF5: r = static_cast<std::uint16_t>(x * y); break;
                case 0xF6: r = static_cast<std::uint16_t>(x - y); break;
                default: r = static_cast<std::uint16_t>(x + y); break;
            }
            state_.Var(dest) = r;
            return true;
        }
        case 0xF8: {  // 부르기. 원본은 깊이가 이벤트 수에 닿으면 스크립트를 끝낸다.
            const std::uint16_t target = Word();
            stack_.push_back(static_cast<std::uint16_t>(ip_));
            if (stack_.size() == script_->events.size()) {
                return false;
            }
            ip_ = target;
            return true;
        }
        case 0xF9: {  // 조건이 참이면 다음 3바이트(점프)를 건너뛴다
            const std::uint16_t a = Value(Word());
            const std::uint8_t cmp = script_->body[ip_++];
            const std::uint16_t b = Value(Word());
            bool r = false;
            switch (cmp) {
                case 0: r = a < b; break;
                case 1: r = a <= b; break;
                case 2: r = a > b; break;
                case 3: r = a >= b; break;
                case 4: r = a != b; break;
                case 5: r = a == b; break;
                default: break;
            }
            if (r) {
                ip_ += 3;
            }
            return true;
        }
        case 0xFA:
            ip_ = Word();
            return true;
        default:
            break;
    }
    throw EngineError("unknown script opcode " + std::to_string(op));
}

}  // namespace protocoss::game

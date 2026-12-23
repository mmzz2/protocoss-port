#include "game/script_vm.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <string>

#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"

namespace protocoss::game {

namespace {

// 아직 옮기지 않은 명령의 피연산자 형식 (w = 워드, s = 문자열). docs/formats/script.md 와 같다.
struct PendingOp {
    std::uint8_t op;
    const char* name;
    const char* form;
};
constexpr PendingOp kPending[] = {
    {0x00, "auto_anim", "www"},       {0x03, "say", "s"},
    {0x04, "check_orbs", ""},         {0x05, "check_k", ""},
    {0x06, "op06", "ww"},             {0x07, "run_external", ""},
    {0x0A, "op0a", "w"},              {0x0B, "magic_shop", "w"},
    {0x0C, "hotel", "w"},             {0x0D, "op0d", "w"},
    {0x0E, "load_summon_skill", "ww"}, {0x0F, "op0f", ""},
    {0x10, "shop", "ww"},             {0x11, "op11", "www"},
    {0x13, "op13", "w"},              {0x14, "op14", "w"},
    {0x18, "op18", ""},
    {0x19, "op19", ""},               {0x1A, "play_vis", "swww"},
    {0x1B, "panorama", ""},
};

}  // namespace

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

void ScriptVm::Unimplemented(std::uint8_t op, const char* name) {
    if (reported_.insert(op).second) {
        SDL_Log("script: opcode %02X (%s) not implemented yet, skipped", op, name);
    }
}

void ScriptVm::Run(std::uint16_t param) {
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
        case 0x17: {  // 지역 이름 표시 (0x0001EB30)
            const std::size_t start = ip_;
            SkipString();
            field_.ShowLocationName(std::string(script_->body.begin() + static_cast<std::ptrdiff_t>(start),
                                                script_->body.begin() + static_cast<std::ptrdiff_t>(ip_ - 1)));
            return true;
        }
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
    for (const PendingOp& p : kPending) {
        if (p.op == op) {
            for (const char* f = p.form; *f; ++f) {
                if (*f == 'w') {
                    Word();
                } else {
                    SkipString();
                }
            }
            Unimplemented(op, p.name);
            return true;
        }
    }
    throw EngineError("unknown script opcode " + std::to_string(op));
}

}  // namespace protocoss::game

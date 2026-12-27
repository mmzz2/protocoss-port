// 전투: 진입, 준비, 끝, 타이머 (PROTOCOS.EXE 0x00061875 ~ 0x00062A5A 부근). battle.h 참고.
#include "game/battle.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "core/formats/bytes.h"
#include "core/formats/eff.h"
#include "core/video/vga.h"
#include "game/engine.h"
#include "game/field.h"
#include "game/game_state.h"
#include "game/menu_key.h"
#include "game/screen_warp.h"

namespace protocoss::game {

namespace {

// 동료 자리 (0x000720E6): (동료 수 - 1) x 5 x (x, y)
constexpr std::int16_t kPartyPos[5][5][2] = {
    {{264, 152}, {0, 0}, {0, 0}, {0, 0}, {0, 0}},
    {{272, 168}, {256, 136}, {0, 0}, {0, 0}, {0, 0}},
    {{256, 152}, {296, 168}, {280, 136}, {0, 0}, {0, 0}},
    {{262, 168}, {256, 136}, {292, 184}, {280, 120}, {0, 0}},
    {{232, 152}, {262, 168}, {256, 136}, {292, 184}, {280, 120}},
};
// 쓰러진 그림의 어긋남 (0x0007214A): 동료 번호마다 (dx, dy)
constexpr std::int16_t kFallenShift[11][2] = {
    {-25, 33}, {15, 26}, {-1, 14}, {13, 28}, {12, 27}, {13, 6}, {16, 23}, {11, 25}, {2, 24}, {7, 8}, {4, 25},
};
// 구슬 아이콘 (0x00072172): 구슬 번호 1~12 의 COMMON.IMG 번호
constexpr int kOrbIcon[13] = {0, 318, 320, 319, 323, 322, 321, 324, 327, 326, 328, 325, 329};

std::vector<std::uint8_t> Slice(const std::vector<std::uint8_t>& v, std::size_t at, std::size_t n) {
    if (at > v.size() || n > v.size() - at) {
        throw EngineError("battle: file too short");
    }
    return std::vector<std::uint8_t>(v.begin() + static_cast<std::ptrdiff_t>(at),
                                     v.begin() + static_cast<std::ptrdiff_t>(at + n));
}

std::uint32_t U32At(const std::vector<std::uint8_t>& v, std::size_t at) {
    if (at + 4 > v.size()) {
        throw EngineError("battle: file too short");
    }
    return formats::ReadU32(v.data() + at);
}

}  // namespace

Battle::Battle(Engine& engine, Field& field, GameState& state) : e_(engine), field_(field), state_(state) {
    SetupLists();
}

Battle::~Battle() = default;

int Battle::Key() { return keys_.Poll(e_.Keyboard()); }

void Battle::Sfx(int n) {
    if (n >= 0 && n < static_cast<int>(sounds_.size()) && sounds_[static_cast<std::size_t>(n)]) {
        e_.PlaySample(sounds_[static_cast<std::size_t>(n)]);
    }
}

bool Battle::Unimplemented(const char* what) {
    SDL_Log("battle: %s is not implemented yet", what);
    return false;
}

// ---------------------------------------------------------------------------
// 진입

bool MonsterGroupExists(Engine& e, int group) {
    const auto file = e.ReadOrThrow(".\\DATA\\MON_GRP.LST");
    const std::size_t at = static_cast<std::size_t>(group) * 0x20;
    return group >= 0 && at + 0x20 <= file.size() && (file[at + 0x14] | (file[at + 0x15] << 8)) != 0;
}

// 0x00062A5A
void Battle::Run(int group, int flag) {
    Init();
    Setup(group, flag);
    Loop();
    End();
}

// 0x0006155D
void Battle::Tick() {
    ++tick_;
    if (!active_) {
        return;
    }
    for (std::size_t i = 0; i < pc_.size(); ++i) {
        ++ani_tick_[i];
        ++pc_tick_[i];
    }
    for (std::size_t i = 0; i < mon_.size(); ++i) {
        ++mon_tick_[i];
    }
}

// 0x00061875
void Battle::Init() {
    ResetCounters();
    queue_.fill(0);  // 0x000642AA
    queue_in_ = queue_out_ = 0;
    // 0x00060719: BACK.FXP 를 색표 자리(0x0007F240)에 읽는다
    fxp_ = e_.ReadOrThrow(".\\GRP\\BACK.FXP");
    if (fxp_.size() < 0x800) {
        throw EngineError("broken BACK.FXP");
    }
    saved_shades_ = e_.shade_tables;
    e_.shade_tables = fxp_.data();
    e_.SelectShade(7);
    active_ = true;
    music_changed_ = false;
    work_.assign(64000, 0);
}

// 0x000615E3
void Battle::ResetCounters() {
    mon_.clear();
    pc_.clear();
    tick_ = 0;
    ani_tick_.fill(0);
    pc_tick_.fill(0);
    mon_tick_.fill(0);
    busy_.fill(0);
}

// 0x00061ACA
void Battle::Setup(int group, int flag) {
    flag_ = flag;
    const int back = LoadGroup(group);
    if (back == -1) {
        throw EngineError("battle: empty monster group " + std::to_string(group));
    }
    LoadBackground(back);
    LoadMonsterSprites();
    LoadMonsterParams();
    LoadSounds();  // 원본은 소리 장치가 있을 때 맨 끝에서 읽는다. 진입 효과음에도 쓰므로 먼저 읽는다.
    // 0x000612CA: 전투 음악. 보통 전투는 BS000~BS003 중 무작위, 보스 전투 (flag) 는 BS004.
    const int track = flag == 0 ? Rand(4) : 4;
    char music[16];
    std::snprintf(music, sizeof(music), "BS00%d.MFA", track);
    e_.PlayMusic(music);
    if (flag == 0) {
        EnterShatter();
    } else {
        EnterFade();
    }
    ShowBackground();
    // 몬스터가 위에서 내려온다
    std::array<int, 5> step{};
    for (std::size_t i = 0; i < mon_.size(); ++i) {
        step[i] = S16(M(static_cast<int>(i)) + 0x26) / 10;
    }
    for (int k = 0; k < 10; ++k) {
        for (std::size_t i = 0; i < mon_.size(); ++i) {
            DrawClipped(S16(M(static_cast<int>(i)) + 0x24), step[i] * k, mon_[i].sprite);
        }
        Present();
    }
    AliveMonsters();
    ShowBackground();
    DrawMonsters();
    Present();
    // 동료
    lev_ = e_.ReadOrThrow(".\\DATA\\LEV_PARA.LST");  // 0x000606A4
    if (!LoadParty()) {
        throw EngineError("battle: no party");
    }
    LoadPartyAni();
    LoadPartySprites();
    PlaceParty();
    AliveParty();
    UpdateBars();
    for (std::size_t i = 0; i < pc_.size(); ++i) {
        step[i] = PS(static_cast<int>(i), 0x932A) / 5;
    }
    ShowBackground();
    for (int k = 0; k < 5; ++k) {
        DrawMonsters();
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = draw_order_[n];
            DrawPc(PS(i, 0x9328), step[static_cast<std::size_t>(i)] * k, i);
        }
        Present();
    }
    ShowBackground();
    DrawMonsters();
    DrawParty();
    Present();
    LoadPanels();
    LoadMenuSprites();
    ShowBackground();
    // 상태판이 아래에서 올라온다
    for (int k = 7; k > 1; k -= 2) {
        DrawMonsters();
        DrawParty();
        DrawPanel(k);
        Present();
    }
    SceneWithPanel();
    DrawGauges();
    AdvanceAni();
    DrawParty();
    Present();
    // 0x0005F4AC, 0x0005F52A
    const auto menu = e_.ReadOrThrow(".\\DATA\\MENU.ANI");
    const auto effect = e_.ReadOrThrow(".\\DATA\\EFFECT.ANI");
    if (menu.size() < 2 || effect.size() < 2) {
        throw EngineError("broken battle ANI");
    }
    menu_ani_ = Slice(menu, 2, static_cast<std::size_t>(U16(menu.data())) * kAniSet);
    effect_ani_ = Slice(effect, 2, static_cast<std::size_t>(U16(effect.data())) * kAniSet);
}

// 0x0005F96B
int Battle::LoadGroup(int group) {
    const auto file = e_.ReadOrThrow(".\\DATA\\MON_GRP.LST");
    const std::size_t at = static_cast<std::size_t>(group) * 0x20;
    if (group < 0 || at + 0x20 > file.size()) {
        return -1;
    }
    const std::uint8_t* g = file.data() + at;
    int n = 0;
    while (n < 5 && S16(g + 0x14 + n * 2) != 0) {
        ++n;
    }
    if (n == 0) {
        return -1;
    }
    mon_.assign(static_cast<std::size_t>(n), Mon{});
    for (int i = 0; i < n; ++i) {
        SetMI(i, 0x0C, S16(g + 0x14 + i * 2) - 1);
        Set16(M(i) + 0x28, S16(g + i * 2) + 0x10);
        Set16(M(i) + 0x24, S16(M(i) + 0x28));
        Set16(M(i) + 0x2A, S16(g + 0x0A + i * 2) + 0x10);
        Set16(M(i) + 0x26, S16(M(i) + 0x2A));
    }
    return g[0x1E];
}

// 0x000605F9
void Battle::LoadBackground(int n) {
    back_.assign(64000, 0);
    if (n < 0x20) {
        const auto file = e_.ReadOrThrow(".\\GRP\\BACK.DAT");
        const std::size_t at = static_cast<std::size_t>(n) * 64000;
        if (at + 64000 <= file.size()) {
            std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(at), 64000, back_.begin());
        }
    }
}

// 0x0005FB3F
void Battle::LoadMonsterSprites() {
    const auto file = e_.ReadOrThrow(".\\GRP\\MONSTER.SPR");
    const std::uint32_t n = U32At(file, 0);
    const std::size_t base = static_cast<std::size_t>(n) * 4 + 8;
    for (std::size_t i = 0; i < mon_.size(); ++i) {
        const std::uint32_t id = static_cast<std::uint32_t>(MI(static_cast<int>(i), 0x0C));
        if (id >= n) {
            throw EngineError("battle: monster sprite out of range");
        }
        const std::uint32_t begin = U32At(file, 4 + id * 4);
        const std::uint32_t end = U32At(file, 4 + id * 4 + 4);
        mon_[i].sprite_data = Slice(file, base + begin, end - begin);
        mon_[i].sprite = mon_[i].sprite_data.data();
    }
}

// 0x0005FC84
void Battle::LoadMonsterParams() {
    const auto file = e_.ReadOrThrow(".\\DATA\\MON_PARA.LST");
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        const int i = static_cast<int>(n);
        const auto rec = Slice(file, static_cast<std::size_t>(MI(i, 0x0C)) * 0x59, 0x59);
        std::copy(rec.begin(), rec.end(), M(i) + 0x34);
        SetMI(i, 0x10, 1);
        SetMI(i, 0x14, 1);
        if (MI(i, 0x77) > 400) {
            SetMI(i, 0x77, 400);
        }
        SetMI(i, 0x18, MI(i, 0x77));
        SetMI(i, 0x08, 0);
        SetMI(i, 0x1C, 0);
        SetMI(i, 0x20, 0);
        SetMI(i, 0x00, 0);
        SetMI(i, 0x04, 0);
        boss_ = 0;
    }
}

// 0x0005F12F
bool Battle::LoadParty() {
    std::array<std::uint8_t, 6> ids{};
    int n = 0;
    for (int id = 0; id < 11; ++id) {
        if (state_.Mem8(0x7EB1A + static_cast<std::uint32_t>(id) * 0x99) != 0) {
            ids[static_cast<std::size_t>(n++)] = static_cast<std::uint8_t>(id);
        }
        if (n > 5) {
            n = 5;
            break;
        }
    }
    if (n == 0) {
        return false;
    }
    pc_.assign(static_cast<std::size_t>(n), Pc{});
    shield_ = 0;
    for (int i = 0; i < n; ++i) {
        const std::uint32_t rec = 0x7EB10 + ids[static_cast<std::size_t>(i)] * 0x99u;
        const int status = state_.Mem8(rec + 0x87);
        if (status == 0) {
            pc_[static_cast<std::size_t>(i)].empty = true;  // 원본은 이 기록을 채우지 않는다
            continue;
        }
        SetPI(i, 0x04, ids[static_cast<std::size_t>(i)]);
        SetPI(i, 0x08, 0);
        SetPI(i, 0x34, 0);
        SetPI(i, 0x30, 0);
        SetPI(i, 0x00, 0);
        SetPI(i, 0x18, 0);
        SetPI(i, 0x1C, 0);
        SetPI(i, 0x0C, status == 2 ? 2 : status == 3 ? 1 : status == 5 ? 10 : 0);
        for (std::uint32_t k = 0; k < 0x99; ++k) {
            P(i)[0x935C + k] = state_.Mem8(rec + k);
        }
        SetPI(i, 0x20, PU(i, 0x9375));
        SetPI(i, 0x24, PU(i, 0x9379));
        SetPI(i, 0x28, PU(i, 0x937D));
        SetPI(i, 0x2C, PU(i, 0x9381));
        SetPI(i, 0x14, 0x4D);
        SetPI(i, 0x10, 0);
        const int orb = P(i)[0x938E];
        if (orb != 0) {
            SetPI(i, 0x14, orb <= 12 ? kOrbIcon[orb] : 0);
            SetPI(i, 0x10, orb * 10 + 0x59);
        }
    }
    return true;
}

// 0x0005F5A8
void Battle::LoadPartyAni() {
    const auto file = e_.ReadOrThrow(".\\DATA\\USER.ANI");
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        const std::uint32_t at = U32At(file, 2 + static_cast<std::size_t>(PI(i, 4)) * 4);
        if (at + 2 > file.size()) {
            throw EngineError("broken USER.ANI");
        }
        const std::size_t count = U16(file.data() + at);
        const auto sets = Slice(file, at + 2, std::min<std::size_t>(count, 16) * kAniSet);
        std::copy(sets.begin(), sets.end(), P(i) + 0x38);
    }
}

// 0x0005F6B7
void Battle::LoadPartySprites() {
    const auto file = e_.ReadOrThrow(".\\GRP\\USER.SPR");
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        const std::uint32_t at = U32At(file, static_cast<std::size_t>(PI(i, 4)) * 4);
        const std::uint32_t count = U32At(file, at);
        const std::uint32_t size = U32At(file, at + 4 + count * 4);
        pc_[n].frames = formats::ImageBank::FromCounted(Slice(file, at, 8 + count * 4 + size));
        if (!pc_[n].frames) {
            throw EngineError("broken USER.SPR");
        }
    }
}

const std::uint8_t* Battle::PcFrame(int i, int index) {
    const auto& f = pc_[static_cast<std::size_t>(i)].frames;
    if (!f || index < 0 || static_cast<std::size_t>(index) >= f->Count()) {
        throw EngineError("battle: party frame out of range");
    }
    return f->Item(static_cast<std::size_t>(index));
}

// 0x000602FA
void Battle::PlaceParty() {
    const int n = static_cast<int>(pc_.size());
    for (int i = 0; i < n; ++i) {
        const std::uint8_t* frame = PcFrame(i, PU(i, PI(i, 0x08) * kAniSet + 0x3F));
        SetP16(i, 0x932C, kPartyPos[n - 1][i][0] - frame[0] + 0x10);
        SetP16(i, 0x932E, kPartyPos[n - 1][i][1] - frame[2] + 0x10);
        SetP16(i, 0x9350, (n - 1) * 0x20 - i * 0x40 + 0xA6);
        SetP16(i, 0x934C, PS(i, 0x9350));
        SetP16(i, 0x9352, 0x16);
        SetP16(i, 0x934E, 0x16);
        if (P(i)[0x93E3] == 5) {
            const int id = PI(i, 4);
            SetP16(i, 0x9328, PS(i, 0x932C) + (id < 11 ? kFallenShift[id][0] : 0));
            SetP16(i, 0x932A, PS(i, 0x932E) + (id < 11 ? kFallenShift[id][1] : 0));
            SetPI(i, 0x9340, 1);
        } else {
            SetP16(i, 0x9328, PS(i, 0x932C));
            SetP16(i, 0x932A, PS(i, 0x932E));
            SetPI(i, 0x9340, 0x0E);
        }
    }
    SortParty();
}

// 0x000601DA: 동료를 자리표의 y 순으로 그린다 (아래쪽이 나중)
void Battle::SortParty() {
    const int n = static_cast<int>(pc_.size());
    struct Key3 {
        int index, y, drawn_y;
    };
    std::array<Key3, 5> k{};
    for (int i = 0; i < n; ++i) {
        k[static_cast<std::size_t>(i)] = {i, kPartyPos[n - 1][i][1], PS(i, 0x932A)};
    }
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (k[static_cast<std::size_t>(j)].y < k[static_cast<std::size_t>(i)].y) {
                std::swap(k[static_cast<std::size_t>(i)], k[static_cast<std::size_t>(j)]);
            }
        }
    }
    for (int i = 0; i < n; ++i) {
        draw_order_[static_cast<std::size_t>(i)] = k[static_cast<std::size_t>(i)].index;
    }
}

// 0x0005FFCC
void Battle::LoadPanels() {
    panel_ = formats::ImageBank::FromSingle(e_.ReadOrThrow(".\\GRP\\TIMETL.IMG"));
    small_ = formats::ImageBank::FromCounted(e_.ReadOrThrow(".\\GRP\\SMALL.SPR"));
    if (!panel_ || !small_) {
        throw EngineError("broken TIMETL.IMG or SMALL.SPR");
    }
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const auto id = static_cast<std::size_t>(PI(static_cast<int>(n), 4));
        if (id >= small_->Count()) {
            throw EngineError("battle: SMALL.SPR too short");
        }
        pc_[n].face = small_->Item(id);
        pc_[n].portrait = static_cast<int>(id);
    }
}

// 0x0005F81C
void Battle::LoadMenuSprites() {
    menu_spr_ = formats::ImageBank::FromCounted(e_.ReadOrThrow(".\\GRP\\BAT-MENU.SPR"));
    effect_spr_ = formats::ImageBank::FromCounted(e_.ReadOrThrow(".\\GRP\\EFFECT.SPR"));
    if (!menu_spr_ || !effect_spr_) {
        throw EngineError("broken BAT-MENU.SPR or EFFECT.SPR");
    }
}

// 0x0006112C: u16 개수, (u32 길이 + PCM) x 개수
void Battle::LoadSounds() {
    sounds_.clear();
    auto file = e_.Data().Read(".\\S&W\\BATEFF.DAT");
    if (!file || file->size() < 2) {
        SDL_Log("battle: BATEFF.DAT missing");
        return;
    }
    const std::size_t n = U16(file->data());
    std::size_t at = 2;
    for (std::size_t i = 0; i < n && at + 4 <= file->size(); ++i) {
        const std::size_t len = formats::ReadU32(file->data() + at) + 4;
        if (at + len > file->size()) {
            break;
        }
        auto pcm = formats::ParseEff(Slice(*file, at, len));
        sounds_.push_back(pcm ? std::make_shared<const std::vector<std::uint8_t>>(std::move(*pcm)) : nullptr);
        at += len;
    }
}

// ---------------------------------------------------------------------------
// 들어가는 화면 바꾸기

// 0x000618CA: 전투 배경을 네 조각으로 떠서, 갈라진 모양에서 제자리로 모이며 나타난다 (screen_warp.h)
void Battle::EnterShatter() {
    auto& vga = e_.Vga();
    ScreenWarp warp;
    CopyBackground();
    warp.Grab(vga, D());
    warp.SetShatter();
    warp.RenderAll();
    warp.Clear();
    for (bool more = true; more;) {
        more = warp.StepShatter(0x11);
        warp.CopyTo(vga, D());
        e_.Flip();
    }
    CopyBackground();
    Keep();
    e_.Flip();
    video::CopyRectWrapSource(vga, 0x10, 0x10, 0x140, 200, D(), C());
}

// 0x00061A25
void Battle::EnterFade() {
    e_.FadeOut();
    auto& vga = e_.Vga();
    const std::uint32_t shown = e_.ShownAt();
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            vga.At(shown + static_cast<std::uint32_t>((16 + y) * 88 + ((16 + x) >> 2)), (16 + x) & 3) =
                back_[static_cast<std::size_t>(y * 320 + x)];
        }
    }
    video::CopyRectWrapDest(vga, 0x10, 0x10, 0x140, 200, D(), shown);
    video::CopyRectWrapDest(vga, 0x10, 0x10, 0x140, 200, C(), shown);
    e_.FadeIn();
}

// ---------------------------------------------------------------------------
// 끝

// 0x000617BB
void Battle::Loop() {
    fled_ = false;
    while (pc_alive_n_ != 0) {
        pc_turn_ = mon_turn_ = -1;
        mon_turn_ = ReadyMonster();
        MonsterTurn();
        pc_turn_ = ReadyMember();
        MemberTurn();
        if (mon_alive_n_ == 0 || fled_) {
            return;
        }
        WaitShown();
        AdvanceAni();
        DrawGauges();
        DrawParty();
        Present();
        CheckMusic();
    }
}

// 0x000625A9
void Battle::End() {
    if (pc_alive_n_ == 0) {
        GameOverScreen();
        throw GameOver{};
    }
    if (mon_alive_n_ == 0) {
        SDL_Log("battle: victory");
        Victory(false);
        const int exp = GainExp();
        if (exp != 0) {
            ShowGain(exp, 0);
            ShowGain(exp * 2, 1);
            ShowLevelUp();
            Victory(true);
        }
        if (e_.CheatOn(Cheat::kHealAfter)) {
            HealAfterVictory();
        }
    }
    for (int k = fled_ ? 0x10 : 0x20; k > 0; --k) {
        e_.SetDacFraction(k, 0x20);
        WaitShown();
    }
    e_.faded_in = false;
    WriteBack();
    e_.shade_tables = saved_shades_;
    active_ = false;
    e_.ClearKeys();
}

// 0x000625A9 앞부분: 첫 동료가 왼쪽으로 걸어 나간 뒤 게임 오버 배경 (0x1B) 이 밝아진다.
// 원본은 그 뒤 멈춘다. 포트는 키를 누르면 타이틀로 돌아간다.
void Battle::GameOverScreen() {
    auto& vga = e_.Vga();
    FillRect(0x10, 0x10, 0x140, 200, 0);
    Keep();
    DrawPc(PS(0, 0x9328), PS(0, 0x932A), 0);
    Present();
    e_.PlayMusic("S0028.MFA");
    do {
        const int x = PS(0, 0x9328);
        SetP16(0, 0x9328, x - 1);
        DrawPc(x, PS(0, 0x932A), 0);
        Present();
    } while (0x95 < PS(0, 0x9328));
    DrawPc(PS(0, 0x9328), PS(0, 0x932A), 0);
    Present();
    // 0x000621D5: 색 0x31~0x3F 를 검게
    for (int c = 0x31; c < 0x40; ++c) {
        vga.SetDac(c, 0, 0, 0);
    }
    LoadBackground(0x1B);
    FillRect(0x10, 0x10, 0x140, 200, 0);
    Keep();
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            vga.At(D() + static_cast<std::uint32_t>((16 + y) * 88 + ((16 + x) >> 2)), (16 + x) & 3) =
                back_[static_cast<std::size_t>(y * 320 + x)];
        }
    }
    DrawPc(PS(0, 0x9328), PS(0, 0x932A), 0);
    e_.Flip();
    // 0x0006222C: 색 0x31~0x3F 가 64단계로 밝아진다 (목표는 맵 팔레트 0x0007FA40)
    const std::uint8_t* pal = e_.TargetPalette();
    for (int k = 0; k < 0x41; ++k) {
        e_.Clock().WaitRetrace();
        for (int c = 0x31; c < 0x40; ++c) {
            vga.SetDac(c, static_cast<std::uint8_t>(pal[c * 3] * k >> 6), static_cast<std::uint8_t>(pal[c * 3 + 1] * k >> 6),
                       static_cast<std::uint8_t>(pal[c * 3 + 2] * k >> 6));
        }
    }
    e_.ClearKeys();
    while (Key() == 0) {
        e_.Clock().WaitRetrace();
    }
    active_ = false;
    e_.shade_tables = saved_shades_;
}

// 0x00061EE4: 살아 있는 동료가 이긴 몸짓 (애니 0x0E). after 면 레벨이 오른 동료만.
void Battle::Victory(bool after) {
    int waiting = pc_alive_n_;
    ShowBackground();
    if (!after) {
        Sfx(6);
        busy_.fill(0);
        for (int n = 0; n < pc_alive_n_; ++n) {
            const int i = pc_alive_[static_cast<std::size_t>(n)];
            busy_[static_cast<std::size_t>(i)] = 1;
            SetPI(i, 0x08, 0x0E);
            SetPI(i, 0x0C, 0x0E);
            SetPI(i, 0x80CC, 0);
        }
    } else {
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            const int i = static_cast<int>(n);
            busy_[n] = 0;
            if (state_.Mem8(0x7EB41 + static_cast<std::uint32_t>(PI(i, 4)) * 0x99) < P(i)[0x938D]) {
                busy_[n] = 1;
                SetPI(i, 0x08, 0x0E);
                SetPI(i, 0x0C, 0x0E);
                SetPI(i, 0x80CC, 0);
            }
        }
    }
    while (waiting != 0) {
        waiting = 0;
        for (std::size_t n = 0; n < pc_.size(); ++n) {
            if (busy_[n] != 0) {
                AdvanceAniOf(static_cast<int>(n));
                ++waiting;
            }
        }
        WaitShown();
        DrawParty();
        Present();
    }
    for (int n = 0; n < pc_alive_n_; ++n) {
        const int i = pc_alive_[static_cast<std::size_t>(n)];
        SetPI(i, 0x80CC, PU(i, 0x80CA) - 1);
    }
}

// 0x000608D0: 쓰러뜨린 몬스터의 경험치 합. 돈은 그 두 배. 레벨이 오르면 LEV_PARA 의 값으로.
int Battle::GainExp() {
    int exp = 0;
    for (std::size_t n = 0; n < mon_.size(); ++n) {
        if (MI(static_cast<int>(n), 0x4F) == 0) {
            exp += MI(static_cast<int>(n), 0x67);
        }
    }
    if (e_.CheatOn(Cheat::kExpMoney)) {
        exp *= 16;  // 치트: 돈은 원본처럼 경험치의 두 배라 함께 16배가 된다
    }
    state_.SetMem32(0x7EA34, state_.Mem32(0x7EA34) + exp * 2);
    for (int n = 0; n < pc_alive_n_; ++n) {
        const int i = pc_alive_[static_cast<std::size_t>(n)];
        const int row = PI(i, 4) * 0x1A;
        int level = P(i)[0x938D];
        if (PI(i, 0x9367) - exp < 1) {
            if (level > 0x19) {
                level = 0x19;
            }
            const std::size_t at = static_cast<std::size_t>(row + level) * 0x14;
            if (at + 0x14 > lev_.size()) {
                throw EngineError("battle: LEV_PARA out of range");
            }
            const std::uint8_t* lv = lev_.data() + at;
            SetPI(i, 0x9367, I32(lv));
            const int up = Rand(100);
            SetP16(i, 0x936D, PU(i, 0x936D) + up + 0x32);
            if (PU(i, 0x936D) < PU(i, 0x936B)) {
                SetP16(i, 0x936B, PU(i, 0x936D));
            }
            SetP16(i, 0x9371, U16(lv + 6));
            if (U16(lv + 6) < PU(i, 0x936F)) {
                SetP16(i, 0x936F, U16(lv + 6));
            }
            // 기본값을 표 값으로 바꾸고, 장비로 더한 몫은 그대로 둔다
            const auto raise = [&](int total, int base, int value) {
                const int old_base = PU(i, base);
                const int old_total = PI(i, total);
                SetPI(i, total, value);
                SetP16(i, base, value);
                SetPI(i, total, PI(i, total) + (old_total - old_base));
            };
            raise(0x20, 0x9373, lv[8]);
            raise(0x24, 0x9377, lv[9]);
            raise(0x2C, 0x937F, lv[0x0B]);
            if (++P(i)[0x938D] > 0x1A) {
                P(i)[0x938D] = 0x1A;
            }
            if (PU(i, 0x9383) > 10) {
                SetP16(i, 0x9383, 10);
                SetP16(i, 0x9385, 10);
            }
            if (PU(i, 0x9387) > 10) {
                SetP16(i, 0x9387, 10);
                SetP16(i, 0x9389, 10);
            }
        } else {
            SetPI(i, 0x9367, PI(i, 0x9367) - exp);
        }
    }
    return exp;
}

// 0x00062335: "%6d 경험치 얻었습니다." 가 오른쪽에서 들어왔다가 왼쪽으로 나간다
void Battle::ShowGain(int value, int kind) {
    ShowBackground();
    DrawParty();
    ShadeBand();
    Keep();
    char head[16];
    std::snprintf(head, sizeof(head), "%6d ", value);
    const std::string text = head + e_.OriginalString(kind == 0 ? 0x000712F1 : 0x0007130B);
    const int center = 0xAF - static_cast<int>(text.size()) * 4;
    int x = 0x14E;
    auto& vga = e_.Vga();
    for (bool moving = true; moving;) {
        x -= 0x10;
        if (x < center) {
            x = center;
            moving = false;
        }
        e_.DrawText(x, 0x26, text, 0x50, D());
        e_.Flip();
        video::CopyRectWrapSource(vga, 0x10, 0x22, 0x140, 0x18, D(), C());
    }
    if (Key() == 0) {
        e_.Delay(3);
    }
    const int frames = (static_cast<int>(text.size()) >> 1) + 1 + (center >> 4);
    x = 0x1E;
    for (int k = 0; k < frames; ++k) {
        e_.DrawText(x, 0x26, text, 0x50, D());
        e_.Flip();
        video::CopyRectWrapSource(vga, 0x10, 0x22, 0x140, 0x18, D(), C());
        x -= 0x10;
    }
}

// 0x00060D88: 레벨이 오른 동료가 있으면 효과음과 LEVEL0/1.VIS
void Battle::ShowLevelUp() {
    for (int n = 0; n < pc_alive_n_; ++n) {
        const int i = pc_alive_[static_cast<std::size_t>(n)];
        if (state_.Mem8(0x7EB41 + static_cast<std::uint32_t>(PI(i, 4)) * 0x99) < P(i)[0x938D]) {
            Sfx(0x0C);
            ShowBackground();
            DrawParty();
            Keep();
            PlayVisOverlay("LEVEL0.VIS");
            e_.PlaySfx(7);
            PlayVisOverlay("LEVEL1.VIS");
            ShowBackground();
            DrawParty();
            return;
        }
    }
}

// 0x00060780: 전투 기록을 세이브 칸으로 되돌린다
void Battle::WriteBack() {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        SetP16(i, 0x9375, PI(i, 0x20));
        SetP16(i, 0x9379, PI(i, 0x24));
        SetP16(i, 0x937D, PI(i, 0x28));
        SetP16(i, 0x9381, PI(i, 0x2C));
        if (P(i)[0x93E3] != 5) {
            P(i)[0x93E3] = 1;
        }
        const std::uint32_t rec = 0x7EB10 + static_cast<std::uint32_t>(PI(i, 4)) * 0x99;
        if (pc_[n].empty) {
            continue;  // 원본은 비워 둔 (초기화하지 않은) 기록을 쓴다
        }
        for (std::uint32_t k = 0; k < 0x99; ++k) {
            state_.Mem8(rec + k) = P(i)[0x935C + k];
        }
    }
}

bool Battle::KeepHp(int i, int v) {
    if (!e_.CheatOn(Cheat::kInvincible)) {
        return false;
    }
    const int now = PU(i, 0x936B);
    return v < now && now <= PU(i, 0x936D);  // 최대치를 넘은 값을 깎는 것은 그대로 둔다
}

int Battle::Boost(int dmg) const {
    if (dmg > 0 && e_.CheatOn(Cheat::kDamage)) {
        // 화면 숫자가 16비트라 그 안에서 키운다. 원래 피해가 이미 더 크면 줄이지 않는다.
        return std::max(dmg, std::min(dmg * 10, 0x7FFF));
    }
    return dmg;
}

// 치트: 이긴 뒤 살아 있는 동료의 체력과 마력을 최대로 채운다. 쓰러진 동료는 그대로 둔다.
void Battle::HealAfterVictory() {
    for (std::size_t n = 0; n < pc_.size(); ++n) {
        const int i = static_cast<int>(n);
        if (pc_[n].empty || P(i)[0x93E3] == 5 || PU(i, 0x936B) == 0) {
            continue;
        }
        SetP16(i, 0x936B, PU(i, 0x936D));
        SetP16(i, 0x936F, PU(i, 0x9371));
    }
}

// 0x0006166F: 마지막 몬스터의 체력이 1/5 아래면 음악을 바꾼다 (S0030.MFA)
void Battle::CheckMusic() {
    if (!music_changed_ && mon_alive_n_ == 1 && flag_ != 0) {
        const int m = mon_alive_[0];
        if (MI(m, 0x4F) <= MI(m, 0x53) / 5) {
            e_.PlayMusic("S0030.MFA");
            music_changed_ = true;
        }
    }
}

}  // namespace protocoss::game

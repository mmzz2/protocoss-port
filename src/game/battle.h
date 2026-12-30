// 전투 (스크립트 명령 0x06, PROTOCOS.EXE 0x000122B0 → 0x00062A5A).
//
// 원본 전투는 실시간 게이지 방식이다. 타이머 틱마다 몬스터와 동료의 게이지가 속도에 따라 차고,
// 0x1C 에 닿은 몬스터는 바로 행동하고 동료는 명령 판을 연다. 명령을 고르는 동안에도 몬스터는 움직인다.
//
// 원본 기록을 원본 위치 그대로 옮기기 위해 몬스터(0x8D바이트)와 동료(0x93F5바이트) 기록을 바이트 배열로 두고
// 원본 위치로 읽고 쓴다. 원본이 기록 안에 넣는 포인터(그림 데이터)는 따로 둔다.
// 함수 이름 옆의 주소가 원본 함수다. 아직 옮기지 않은 명령(마법, 아이템, 구슬, 도망 등)은 로그만 남긴다.
//
// 파일 나눔: battle.cpp (진입, 준비, 끝, 타이머), battle_draw.cpp (그리기), battle_turn.cpp (차례, 공격)
#pragma once

#include <array>
#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/audio/mixer.h"
#include "core/formats/image_bank.h"
#include "game/menu_key.h"

namespace protocoss::game {

class Engine;
class Field;
class GameState;

// 게임 오버 (원본은 게임 오버 화면에서 멈춘다). 포트는 타이틀로 돌아간다.
struct GameOver {};

class Engine;
// MON_GRP.LST 의 무리에 몬스터가 있는가. 빈 무리로 싸우면 원본은 게임을 끝내고 DOS 로 나간다 (0x00061ACA).
bool MonsterGroupExists(Engine& e, int group);

class Battle {
public:
    Battle(Engine& engine, Field& field, GameState& state);
    ~Battle();

    // 0x00062A5A. group = MON_GRP 번호, flag = 0x06 의 두 번째 피연산자 (0 이면 필드에서 바로 들어온 전투)
    void Run(int group, int flag);
    // 0x0006155D: 필드 타이머 틱마다 (전투 중일 때만 센다)
    void Tick();
    // 검증용: 몬스터가 언제나 이 마법을 쓴다 (-1 이면 원본대로)
    void ForceMonsterSpell(int spell) { forced_spell_ = spell; }
    // 검사용: 첫 동료 명령 차례에 이 마법을 쓴다 (대상 고르기는 그대로)
    void ForcePartySpell(int spell) { forced_party_spell_ = spell; }
    // 검사용: 명령 차례마다 소환수 kind 를 첫 몬스터에게 부른다 (기록은 부르는 쪽이 넣는다)
    void ForceSummon(int kind, int wait = 0) {
        forced_summon_ = kind;
        forced_summon_wait_ = wait;
    }

private:
    // ---- 기록 ----
    static constexpr int kMonSize = 0x8D;
    static constexpr int kPcSize = 0x93F5;
    static constexpr int kAniSet = 0x92F;  // ANI 세트 하나
    struct Mon {
        std::array<std::uint8_t, kMonSize> b{};
        const std::uint8_t* sprite = nullptr;  // +0x30 (MONSTER.SPR 그림, 머리 4바이트 포함)
        std::vector<std::uint8_t> sprite_data;
    };
    struct Pc {
        std::vector<std::uint8_t> b = std::vector<std::uint8_t>(kPcSize);
        std::optional<formats::ImageBank> frames;  // +0x9338 / +0x933C (USER.SPR)
        int portrait = 0;                          // +0x9334 (COMMON.IMG 번호)
        const std::uint8_t* face = nullptr;        // +0x9358 (SMALL.SPR)
        bool empty = false;                        // 상태가 0 이라 원본이 채우지 않은 기록
    };
    static std::int32_t I32(const std::uint8_t* p) {
        return static_cast<std::int32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24));
    }
    static void SetI32(std::uint8_t* p, std::int32_t v) {
        for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(v) >> (8 * i));
    }
    static std::int16_t S16(const std::uint8_t* p) { return static_cast<std::int16_t>(p[0] | (p[1] << 8)); }
    static std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
    static void Set16(std::uint8_t* p, int v) {
        p[0] = static_cast<std::uint8_t>(v);
        p[1] = static_cast<std::uint8_t>(v >> 8);
    }
    std::uint8_t* M(int i) { return mon_[static_cast<std::size_t>(i)].b.data(); }
    std::uint8_t* P(int i) { return pc_[static_cast<std::size_t>(i)].b.data(); }
    std::int32_t MI(int i, int off) { return I32(M(i) + off); }
    void SetMI(int i, int off, std::int32_t v) { SetI32(M(i) + off, v); }
    std::int32_t PI(int i, int off) { return I32(P(i) + off); }
    void SetPI(int i, int off, std::int32_t v) { SetI32(P(i) + off, v); }
    std::int16_t PS(int i, int off) { return S16(P(i) + off); }
    std::uint16_t PU(int i, int off) { return U16(P(i) + off); }
    void SetP16(int i, int off, int v) {
        if (off == 0x936B && KeepHp(i, v)) {
            return;  // 치트: 무적
        }
        Set16(P(i) + off, v);
    }
    bool KeepHp(int i, int v);  // 무적이면 체력을 줄이는 쓰기를 막는다 (battle.cpp)
    int Boost(int dmg) const;   // 치트: 동료가 몬스터에게 주는 피해 10배
    std::uint8_t* PAni(int i) { return P(i) + 0x38 + PI(i, 0x0C) * kAniSet; }  // 지금 애니 세트
    const std::uint8_t* PcFrame(int i, int index);                            // 동료 그림 (머리 포함)

    // ---- 진입·준비·끝 (battle.cpp) ----
    void Init();                 // 0x00061875
    void ResetCounters();        // 0x000615E3
    void Setup(int group, int flag);  // 0x00061ACA
    int LoadGroup(int group);    // 0x0005F96B: 배경 번호 (-1 = 없음)
    void LoadBackground(int n);  // 0x000605F9
    void LoadMonsterSprites();   // 0x0005FB3F
    void LoadMonsterParams();    // 0x0005FC84
    bool LoadParty();            // 0x0005F12F (false = 동료 없음)
    void LoadPartyAni();         // 0x0005F5A8
    void LoadPartySprites();     // 0x0005F6B7
    void PlaceParty();           // 0x000602FA
    void SortParty();            // 0x000601DA
    void LoadPanels();           // 0x0005FFCC
    void LoadMenuSprites();      // 0x0005F81C
    void LoadSounds();           // 0x0006112C
    void EnterShatter();         // 0x000618CA (필드에서 들어올 때 화면이 네 조각으로 갈라진다)
    void EnterFade();            // 0x00061A25
    void Loop();                 // 0x000617BB
    void End();                  // 0x000625A9
    void Victory(bool after);    // 0x00061EE4
    int GainExp();               // 0x000608D0
    void ShowGain(int value, int kind);  // 0x00062335
    void ShowLevelUp();          // 0x00060D88
    void WriteBack();            // 0x00060780
    void HealAfterVictory();     // 치트
    void DrawMonsterGauges();    // 치트: 적 차례 게이지 (battle_draw.cpp)
    void GameOverScreen();       // 0x000625A9 앞부분
    void CheckMusic();           // 0x0006166F

    // ---- 그리기 (battle_draw.cpp) ----
    std::uint32_t D() const;
    std::uint32_t C() const;
    void CopyBackground();       // 0x0002CDDD(배경, 그리는 페이지)
    void ShowBackground();       // 0x0005D7F5
    void Present();              // (*0x0007FD40)() + 0x00064E1E
    void WaitShown();            // (*0x0007FD44)(): 보이는 페이지를 다시 걸고 귀선을 기다린다
    void Keep();                 // 0x0002CB5F(16,16,320,200, 깨끗 <- 그림)
    void DrawClipped(int x, int y, const std::uint8_t* spr, bool flip = false);  // 0x000639BF / 0x00063A58
    void DrawPc(int x, int y, int i);  // 0x00063AF4
    void DrawMonsters();         // 0x00064226
    void DrawParty();            // 0x00064B69
    void DrawGauges();           // 0x0006414F
    void DrawPanel(int y);       // 0x0005E2A9
    void DrawPanelFixed();       // 0x0005D362
    void FillRect(int x, int y, int w, int h, std::uint8_t color);  // 0x0002CC5F
    void ShadeBand();            // 0x0002CF9D(0x10, 0x22, 0x140, 0x18)
    void SceneWithPanel();       // 0x0005D73A
    void SceneWithPanelParty();  // 0x0005D87C
    void SceneDeath(int n);      // 0x0005E17C
    void SceneNoPanel();         // 0x0005DA2B
    void SceneCommand();         // 0x0005DD18 (명령 판)
    void SceneCommandFace();     // 0x0005DABC
    void SceneStatus();          // 0x0005E8C1 (Esc: 상태)
    void OpenCommand();          // 0x0005EC37
    void PanelUp();              // 0x0005E70F
    void PanelDown();            // 0x0005E759
    void PanelMode(int mode, int sub);  // 0x0005D0B7
    void PanelActors(int sub);   // 0x0005C937
    void DrawStatusText(int i);  // 명령 판의 얼굴과 체력·마력 글자 (0x0005DD18 등의 뒷부분)
    const std::uint8_t* MenuSprite(int n) const;   // BAT-MENU.SPR (0x00080DAC/0x00080DB0) +4
    const std::uint8_t* EffectSprite(int n) const; // EFFECT.SPR (0x000A34C4/0x000A34C8) +4
    std::uint8_t* MenuAni(int set) { return menu_ani_.data() + set * kAniSet; }     // 0x00080DB4
    std::uint8_t* EffectAni(int set) { return effect_ani_.data() + set * kAniSet; } // 0x000A34CC
    bool PlayMenuAni(int x, int y, int set);      // 0x00063EA3
    bool PlayMenuAniBack(int x, int y, int set);  // 0x00064000
    void MenuAniForward(int x, int set);          // 0x0005EB17
    void MenuAniBack(int x, int set);             // 0x0005EB99
    bool PlayEffect(int x, int y, int set);       // 0x00063C62
    void ShowEffect(int x, int y, int set);       // 0x00063DB3
    bool PlayEffectFlip(int x, int y, int set);   // 0x000528DD
    void ShowEffectFlip(int x, int y, int set);   // 0x00052A71
    void ShowNumber(int x, int y, int color, int value);  // 0x00062F3B
    void MonsterDeaths(int shade);  // 0x0002E1FE
    void MonsterHit(int summon); // 0x0002EF18

    // ---- 차례 (battle_turn.cpp) ----
    int Rand(int n);             // 0x0005E7B3
    void AliveMonsters();        // 0x0005A1EA
    void AliveParty();           // 0x0005A26B
    int ReadyMonster();          // 0x000647DE
    void FillMonsterGauges();    // 0x000648D7
    int ReadyMember();           // 0x0006450C
    void UpdateBars();           // 0x000642EB
    void AdvanceAni();           // 0x00064AA9
    void AdvanceAniOf(int i);    // 0x000649BA
    int FrameSize(int i, int which);  // 0x00064BE9
    void MonsterTurn();          // 0x0005D254
    void MonsterAct();           // 0x0005C5B5
    void MonsterActDuringMenu(); // 0x0005D19C
    void MonsterFlash(int shift, int sfx);  // 0x0005B35C
    void MonsterHitsMember();    // 0x0005B58A
    int MonsterDamage(int target);  // 0x0005AF89
    int MonsterPower();          // 0x0005B16B
    void Fallen(int target);     // 0x0005B249
    void MonsterMagic();         // 0x0005C006 (아직 없음)
    void MemberTurn();           // 0x0005F0BD
    void CommandLoop();          // 0x0005EF04
    bool Attack();               // 0x0005AA86
    void PickWeapon();           // 0x0005A9E6
    bool PickTarget();           // 0x0005A3F7
    int FirstTarget();           // 0x0005A30A
    void Strike();               // 0x00058C00
    bool PickAllTargets();       // 0x0005A77B
    void AttackAll();            // 0x00059A0E
    void ArmorSpell(int slot);   // 0x00058B20
    void Hit();                  // 0x00058F8E
    int MemberDamage(int target);  // 0x000587C2
    // 0x00071C3D: 맞은 몬스터가 흔들리는 x 어긋남 (-2 인 프레임은 한 색 0x50)
    static constexpr int kShake[21] = {0, -2, 0, -3, 0, -3, 0, -3, 0, 3, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    void StepForward();          // 0x0005E812
    bool Unimplemented(const char* what);
    static int BarLength(int value, int max);  // 0x000642EB 의 막대 길이

    // ---- 명령 (battle_cmd.cpp) ----
    // 아이콘 목록 상태 (아이템 0x00080D1F~, 구슬 마법 0x00071F56~, 배운 마법 0x00071F50~)
    struct GridList {
        int count = 0, index = 0, col = 0, row = 0, page = 0, cx = 0, cy = 0, more = 0;
        std::function<int(int)> icon, cost, spell;
        std::function<std::string(int)> name;
        std::function<bool(int)> affordable;
    };
    void SetupLists();
    void SceneList();            // 0x0005DC30
    void SceneCross(int frame);  // 0x0005DFD0
    int DrawGrid(const GridList& g, int table);
    void DrawList(GridList& g, int table, bool arrows);
    void MoveList(GridList& g, int key, bool rows);
    void CastPose(int set);      // 0x0005323A
    int CastSet() const;         // LEV_PARA +0x0D
    bool IdleWhileChoosing(bool choosing);
    bool Guard();                // 0x000559F8
    void Defend();               // 0x00055955
    bool Flee();                 // 0x00055507
    void BuildItemList();        // 0x00055C21
    bool Items();                // 0x0005839D
    bool ItemTarget();           // 0x00057DB9
    void UseItemOn(int t);       // 0x00057187
    int ItemEffect(int kind, int t, int item);  // 0x00055DD8
    bool ScanTarget();           // 0x000579EE
    void Scan(int m);            // 0x000578C1 + 0x000574CC
    void ScanEffect();           // 0x000574CC
    void BuildOrbSpells();       // 0x0005310D
    void BuildLearnedSpells();   // 0x00053015
    bool Magic();                // 0x000551EE
    bool SpellList(bool orb);    // 0x00054BB7 / 0x0005441B
    bool OrbMagic();
    bool LearnedMagic();
    bool CastChosen(bool orb);
    void CastOnSelf();           // 0x00053977
    bool CastOnAllAllies();      // 0x000539C4
    void CastNoTarget();         // 0x00053353
    bool CastOnEnemy();          // 0x00053A04
    bool CastOnAllEnemies();     // 0x00053E28
    bool CastOnAlly();           // 0x000533EE
    void BuildSummons();         // 0x0002D952
    bool Summon();               // 0x0002F8A3
    // 소환수 기록 (0x00080AFC + 0x2E x k): +0x01 이름, +0x16 기술 이름, +0x23 속성, +0x24 레벨, +0x25 모두에게,
    // +0x26 기운, +0x2A 다음 레벨까지, +0x2C 힘
    std::uint8_t& SB(int k, int off);
    int SB16(int k, int off) const;
    void SetSB16(int k, int off, int v);
    std::string SummonText(int k, int off) const;
    void DrawSummons();          // 0x0002DAA3
    bool SummonTarget(int k);    // 0x0002DC9A
    void SummonBanner(int k);    // 0x0002EC30
    void SummonEffect(int k);    // 0x00071C7B 표
    void SummonVisAt(const std::string& name, int k);  // 0x0002E77B
    void SummonFly(int x, int y, int dx, int dy);      // 0x0002EB4B
    void SummonStrike(int k);    // 0x0002ECFA
    void SummonDamage(int k);    // 0x0002E538 / 0x0002E102
    void SummonSpend(int k);     // 0x0002E030
    void KeepShown();            // 0x0002CB5F(보이는 페이지 -> 깨끗한 페이지) + 0x00064E1E

    // ---- 마법 효과 (battle_spell.cpp) ----
    void PartySpell(int n);      // 0x00071DF4 표
    void MonsterSpell(int n);    // 0x00071C98 표
    int EffFrame(int set);
    void SetEffFrame(int set, int v);
    int EffCount(int set);
    int PcShift(int i, int which);           // 0x00064CE3
    const std::uint8_t* PcSprite(int i);     // 0x00064DA2
    void PcAt(int i, int& x, int& y);
    void PcNumberAt(int i, int& x, int& y);
    void ClearOffscreen();
    void FillRectOn(int x, int y, int w, int h, std::uint8_t color, std::uint32_t page);
    void SceneShaded(int table);             // 0x0005D93C
    void ResetDac();                         // 0x0002C110
    void Tint(int mode);                     // 0x00052BA4
    void PlayVisOverlay(const char* name, bool mirror = false, int x = 0, int y = 0);  // 0x0002D858 / 0x000300D6
    void BlitMirrored(int x, int y, const std::uint8_t* src);  // 0x00064FD5
    bool ElementGuard(int t);                // 0x0002FB99
    int HurtMember(int t, int dmg);
    int HurtMonster(int m, int dmg);
    int ElementScale(int m, int atk);
    int MonsterMagicDamage(int t);           // 0x0002FE1A
    int MonsterMagicDamageAll(int t);        // 0x0002FF97
    int MemberMagicDamage(int m);            // 0x00040688
    int MemberMagicDamageAll(int m);         // 0x00040843
    void RunTicks(int set, const std::function<void()>& draw);
    void PSpellMegaPoison();
    void PSpellFireClaw();
    void PSpellBlackHole();
    void PSpellAnelaiker();
    void WindDamageAll();
    void AllyMark(int off, int value);
    void PSpellMacW04();
    void PSpellNone() {}
    void PSpellLaughter();
    void PSpellUndying() { AllyMark(0x18, 1); }
    void PSpellRevenge() { AllyMark(0x1C, PU(pc_turn_, 0x9381) << 2); }
    void PSpellMist();
    void PSpellClaw();
    void PSpellWeb();
    void PSpellHotWind();
    void PSpellBarrage();
    void QuakeShake();
    void PSpellNando();
    void PSpellEarthquake();
    void PSpellBodyCheck();
    void PSpellProvoke();
    void PSpellThanatos();
    void PSpellFirestorm();
    void PSpellShakra();
    void PSpellCornel();
    void PSpellKael();
    void PSpellAiroltoss();
    void PSpellGnome();
    void PSpellNeptune();
    void RunTicksHalf(int set, const std::function<void()>& draw);
    void PSpellSlowAll();
    void PSpellProtectOne();
    void PSpellProtectAll();
    void PSpellAgniMiracle();
    void PSpellReviveAll();
    void PSpellUncurie();
    void PSpellSpeedUpOne();
    void PSpellSpeedUpAll();
    void PSpellMetis();
    void PSpellSlow();
    void ShakeStrike(int set, const std::function<int()>& finish);
    void GuardSelf(int value, bool flash);
    void PSpellCrossSlash();
    void PSpellSwordGuard() { GuardSelf(1, true); }
    void PSpellSpinkRush();
    void PSpellDodge() { GuardSelf(2, false); }
    void PSpellTur();
    void PSpellPlasma();
    void PSpellPlasmaAll();
    void RunTicksSlow(int set, int rounds, const std::function<void()>& draw);
    void PSpellElgaim();
    void PSpellKorunpu();
    void PSpellLayupOne();
    void PSpellLayupAll();
    void PSpellHarp();
    void PSpellResii();
    int OrbLevel(int i) { return P(i)[0x938E + P(i)[0x938E]]; }
    void HealShown(int i, int amount, std::array<int, 5>& shown, int slot);
    void PSpellScan() { ScanEffect(); }
    void PSpellRaise();
    void PSpellSacrifice();
    void PSpellOrbHeal();
    void PSpellOrbHealAll(bool big);
    void PSpellOrbRevive();
    void PSpellOrbHealAllSmall() { PSpellOrbHealAll(false); }
    void PSpellOrbHealAllBig() { PSpellOrbHealAll(true); }
    void DrawPartyTurned(int shift, bool move);
    void PSpellDrain(bool mp);
    void MonsterStatusSpell(int set, int shade, int frames_before, int status, int tint, int sfx);
    void PSpellEscape();
    void PSpellSamagael() { PSpellDrain(false); }
    void PSpellSowroel() { PSpellDrain(true); }
    void PSpellSilence();
    void PSpellBarrier();
    void PSpellStone();
    void AllyBuffEffect(int set, bool sfx_first = false);
    void MonsterDebuffEffect(int set);
    void PSpellCureStone();
    void PSpellCurePoison();
    void PSpellAttackUp();
    void PSpellDefenseUp();
    void PSpellSpeed();
    void PSpellMagicUp();
    void PSpellTarka();
    void PSpellRetarka();
    void PSpellVaisha();
    void PSpellUnvaisha();
    void PSpellUnparzon();
    void PSpellParzon();
    int MonResist(int m, int add);  // 0x000409F0
    void ShowDraw();
    void KillOrRevive(int m);
    void PSpellPoison();
    void PSpellDeath();
    void PSpellPneuma();
    void PSpellBios();
    void PSpellBiosAll();
    void PSpellRevive();
    void PSpellCureSilence();
    int MX(int m) { return S16(M(m) + 0x24); }
    int MY(int m) { return S16(M(m) + 0x26); }
    const std::uint8_t* MSpr(int m) { return mon_[static_cast<std::size_t>(m)].sprite; }
    void MonNumberAt(int m, int& x, int& y);
    void BlinkMonster(int t, int last, const std::function<void(int)>& draw_target, bool by_index = false);
    void DrawMonsterSolid(int m, std::uint8_t color);
    void DrawMonsterShaded(int m);
    void DrawMonsterPlain(int m);
    void PSpellFlare();
    void PSpellFlareAll();
    void PSpellBlizzard();
    void PSpellBlizzardAll();
    void PSpellAirBolt();
    void PSpellAirBoltAll();
    void MSpellAnelaiker();  // 0x00040262
    void MSpellBlackHole();  // 0x0003FD8B
    void MSpellFireClaw();  // 0x0003F934
    void MSpellMegaPoison();  // 0x0003F323
    void MSpellUndying();   // 0x0003F0EE
    void MSpellRevenge();   // 0x0003F1FC
    void MSpellSummonAllies();  // 0x0003E9E2
    void MSpellLaughter();       // 0x0003ED9A
    void MSpellBarrage();   // 0x0003E423
    void MSpellLaser();     // 0x0003E80B
    void MSpellWeb();          // 0x0003DE97
    void MSpellHotWind();      // 0x0003E24C
    void MSpellClaw();   // 0x0003DA63
    void MSpellEarthquake();  // 0x0003D469
    void MSpellMist();        // 0x0003D724
    void MSpellProvoke();   // 0x0003CB1B
    void MSpellNando();     // 0x0003CF5F
    void MSpellFirestorm();  // 0x0003C4F2
    void MSpellBodyCheck();  // 0x0003C6C9
    int LevelChance(int i);  // 5 - (동료 레벨 - 몬스터 레벨), 0~10
    void MSpellKael();       // 0x0003C180
    void MSpellThanatos();   // 0x0003C2D9
    void MSpellShakra();  // 0x0003BD34
    void MSpellCornel();  // 0x0003C115
    void MSpellAiroltoss();  // 0x0003B83F
    void MSpellNeptune();  // 0x0003B5AB
    void Ellipse(int cx, int cy, int r, std::uint8_t color);  // 0x00062B34
    void HLine(int x0, int y, int x1, std::uint8_t color);     // 0x00062AAB
    void PutPixel(int x, int y, std::uint8_t color);           // 0x0002D241
    void SaveClip();     // 0x00030241
    void RestoreClip();  // 0x000302B0
    void MSpellGnome();  // 0x0003AEEB
    void MSpellSlowAll();      // 0x0003A70D
    void MSpellProtect(bool all);  // 0x0003A9D6 / 0x0003AC36
    void MSpellProtectOne() { MSpellProtect(false); }
    void MSpellProtectAll() { MSpellProtect(true); }
    void MSpellMetis();   // 0x0003A234
    void MSpellSlow();    // 0x0003A51E
    void MSpellSpeedUp(bool all);   // 0x00039CE9 / 0x00039EDC
    void MSpellSpeedUpOne() { MSpellSpeedUp(false); }
    void MSpellSpeedUpAll() { MSpellSpeedUp(true); }
    void MSpellAgniMiracle();   // 0x000398BE
    void MSpellUncurie();       // 0x00039ABC
    void MSpellPlasma();      // 0x000392B3
    void MSpellPlasmaAll();   // 0x00039568
    void MSpellTur();   // 0x00038EB0
    void MSpellSwordGuard();   // 0x00038BC3
    void MSpellDodge();        // 0x00038D6E
    void MonsterSkillHit(int set);  // 0x000381BC
    void MSpellCrossSlash();        // 0x00038B47
    void MSpellSpinkRush() { MonsterSkillHit(0x18); }  // 0x00038D45
    void MSpellLayup(bool all);  // 0x000377D3 / 0x00037A71
    void MSpellLayupOne() { MSpellLayup(false); }
    void MSpellLayupAll() { MSpellLayup(true); }
    void MSpellHarp();     // 0x00037D56
    void MSpellResii();    // 0x00037F58
    void MSpellElgaim();    // 0x0003710A
    void MSpellKorunpu();   // 0x000373A3
    void MSpellElprimAll(bool mega);  // 0x00036AA4 / 0x00036DD6
    void MSpellElprims() { MSpellElprimAll(false); }
    void MSpellMegaElprima() { MSpellElprimAll(true); }
    void MSpellBarrier();   // 0x00036031
    void MSpellElprim();    // 0x000367B0
    void MSpellDetona();   // 0x00035BFE
    void MSpellTundo();    // 0x00036335
    void RedrawBelow(int y);
    void MSpellDrain(bool mp);  // 0x00034DA0 / 0x000354CA
    void MSpellSamagael() { MSpellDrain(false); }  // 0x00034DA0
    void MSpellSowroel() { MSpellDrain(true); }    // 0x000354CA
    void DimFlash(bool r, bool g, bool b);  // 0x00034604 / 0x000349BF 의 색 깜빡임
    void MSpellUnparzon();    // 0x00034604
    void MSpellParzon();      // 0x000349BF
    void MSpellRetarka();     // 0x00034028
    void MSpellUnvaisha();    // 0x000342E0
    void MonsterBuffEffect(int set);  // 0x00033AC1
    void MSpellCureStone();     // 0x000336F2
    void MSpellCurePoison();    // 0x000338C0
    void MSpellBuff(int field, int set, int cap, bool quarter);  // 0x00033C7B 등
    void MSpellGebra() { MSpellBuff(0x6B, 0x20, 5000, true); }   // 0x00033C7B
    void MSpellStoner() { MSpellBuff(0x6F, 0x22, 5000, true); }  // 0x00033D24
    void MSpellSpeed();          // 0x00033DEE
    void MSpellCurie() { MSpellBuff(0x73, 0x21, 5000, true); }   // 0x00033EE5
    void MSpellTarka();          // 0x00033FAF
    void MSpellVaisha();         // 0x00034267
    void MSpellPneuma();       // 0x000326BB
    void MSpellBios();         // 0x00032CEE
    void MSpellBiosAll();      // 0x00032F51
    void MSpellNone() {}       // 0x000332AE (몬스터가 쓰면 아무 일도 없다)
    void MSpellEsna();         // 0x000332CD
    void WhiteBands(int k, int phase);
    bool StatusImmune(int t, int status);  // 0x0002FD20
    int ResistLevel(int t);                // 0x000301BB
    void MSpellAirBoltAll();   // 0x000316DB
    void MSpellPoison();       // 0x00031BD8
    void MSpellDeath();        // 0x00031FFF
    void MSpellFlare();          // 0x000302F7
    void MSpellFlareAll();       // 0x000305F0
    void MSpellBlizzard();       // 0x00030BC6
    void MSpellBlizzardAll();    // 0x00030F0B
    void MSpellAirBolt();        // 0x0003130A
    std::string RecordName(const std::uint8_t* rec) const;  // 기록 앞의 이름 (21바이트)
    void Sfx(int n);             // 0x00061291

    Engine& e_;
    Field& field_;
    GameState& state_;
    MenuKey keys_;
    int Key();                   // 0x000148B4

    std::vector<Mon> mon_;       // 0x00072008, 수 0x00072015
    std::vector<Pc> pc_;         // 0x00072004, 수 0x00072014
    std::vector<std::uint8_t> back_;      // 0x00072010: 배경 320x200 (선형)
    std::vector<std::uint8_t> lev_;       // 0x0007200C: LEV_PARA.LST
    std::vector<std::uint8_t> fxp_;       // BACK.FXP (0x0007F240 의 색표 자리에 읽는다)
    const std::uint8_t* saved_shades_ = nullptr;
    std::optional<formats::ImageBank> menu_spr_;    // BAT-MENU.SPR
    std::optional<formats::ImageBank> effect_spr_;  // EFFECT.SPR
    std::optional<formats::ImageBank> panel_;       // TIMETL.IMG (0x00080DA0)
    std::optional<formats::ImageBank> small_;       // SMALL.SPR
    std::vector<std::uint8_t> menu_ani_;    // MENU.ANI
    std::vector<std::uint8_t> effect_ani_;  // EFFECT.ANI
    std::vector<audio::Pcm> sounds_;        // BATEFF.DAT (0x0007201A)
    std::vector<std::uint8_t> work_;        // 0x000C5CAD: 잘라 그리기용 선형 버퍼 (0xFF = 투명)

    // 원본 전역 변수
    bool active_ = false;        // 0x000721A8: 타이머가 센다
    bool music_changed_ = false; // 0x000721A9
    int flag_ = 0;               // 0x00072016
    std::array<std::uint32_t, 5> ani_tick_{};    // 0x000C5C50
    std::array<std::uint32_t, 5> pc_tick_{};     // 0x000C5C7C
    std::array<std::uint32_t, 5> mon_tick_{};    // 0x000C5C3C
    std::array<std::uint8_t, 5> busy_{};         // 0x000C5C68: 애니가 끝날 때까지 게이지 멈춤
    std::uint32_t tick_ = 0;     // 0x000C5C64
    std::array<std::uint8_t, 6> queue_{};        // 0x00072213
    int queue_in_ = 0;           // 0x00072212
    int queue_out_ = 0;          // 0x00072211
    std::array<std::uint8_t, 5> mon_alive_{};    // 0x00080D2F
    int mon_alive_n_ = 0;        // 0x00080D3A
    std::array<std::uint8_t, 5> pc_alive_{};     // 0x00080D34
    int pc_alive_n_ = 0;         // 0x00080D3B
    std::array<int, 5> draw_order_{};            // 0x00080D54 (y 순)
    int mon_turn_ = -1;          // 0x000721BF
    int pc_turn_ = -1;           // 0x000721BD
    int panel_y_ = 0x21;         // 0x000721BC: 0x21 이면 명령 판이 내려가 있다
    int menu_mode_ = 0;          // 0x00080D44
    int target_ = 0;             // 0x00080D2A
    int weapon_ = 0xFF;          // 0x00080D3C
    int shield_ = 0;             // 0x00071F68
    int boss_ = 0;               // 0x00072000
    bool fled_ = false;          // 0x00071FF0
    bool party_dead_ = false;    // 0x0007B721
    std::uint32_t rand_count_ = 0;  // 0x00080D45
    int number_color_ = 0;       // 0x00072017
    int clip_flags_ = 0;         // 0x000C5CAC
    std::array<int, 4> clip_{16, 16, 336, 216};  // 0x000721AC: 자르기 사각형 x0, y0, x1, y1
    std::array<int, 4> saved_clip_{};            // 0x00080C48
    int monster_spell_ = 0xFF;   // 0x00080D40
    int forced_spell_ = -1;
    int forced_party_spell_ = -1;
    int forced_summon_ = -1;
    int forced_summon_wait_ = 0;
    GridList items_, orb_list_, learned_list_;
    std::array<std::uint8_t, 0x27> item_list_{};      // 0x00080CF8
    std::array<std::uint8_t, 8> orb_spells_{};        // 0x00080C78
    std::array<std::uint8_t, 0x58> learned_spells_{}; // 0x00080C7D
    int orb_ = 0;                // 0x00071F5C: 장착한 구슬 - 1
    int chosen_spell_ = 0xFF;    // 0x00071F67
    int summon_count_ = 0;       // 0x00080C45
    std::array<std::uint8_t, 7> summon_list_{};  // 0x00080C3E
    int summon_sel_ = 0;         // 0x00071C3C
    std::optional<formats::ImageBank> extra_;    // GRP/EXTRA.SPR: 소환 목록의 그림 (목록이 열린 동안만)
};

}  // namespace protocoss::game

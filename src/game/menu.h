// 필드 메뉴 (엔터, PROTOCOS.EXE 0x00018DCC) 와 세이브 칸 화면.
//
// 메뉴 칸: 0 저장, 1 상태, 2 아이템, 3 장비, 4 마법, 5 음량, 6 끝내기 (Esc 는 닫기).
// 포트는 8번째 칸 7 치트를 더한다 (원본에 없는 칸, menu_cheat.cpp).
// 그림은 IMENU.IMG, 인물 그림은 PEOPLE 의 동료 번호 묶음이다. 원본 함수를 거의 그대로 옮겼고,
// 원본 전역 변수는 멤버로 바꾸고 주소를 주석에 남긴다. 세이브 칸은 GameState::Mem* 으로 원본 주소
// 그대로 연다 (동료 0x0007EB10 + n x 0x99, 개수 0x0007EA38 / 0x0007EA5F 등).
//
// 상점과 여관(스크립트 명령 0x10, 0x0B, 0x0C)도 같은 그림 묶음과 화면 도우미를 써서 여기에 둔다.
//
// 파일 나눔: menu.cpp (틀, 저장, 음량, 끝내기), menu_party.cpp (동료 고르기, 상태, 장비, 마법),
// menu_items.cpp (아이템, 잠자기), menu_shop.cpp (상점, 마법 상점, 여관), menu_cheat.cpp (치트 칸).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/formats/image_bank.h"
#include "game/menu_key.h"

namespace protocoss::game {

class Engine;
class Field;
class GameState;
class SaveStore;

// 메뉴의 "끝내기" (원본은 DOS 로 나간다). 포트는 타이틀로 돌아간다.
struct QuitToTitle : std::runtime_error {
    QuitToTitle() : std::runtime_error("quit to title") {}
};

// 세이브 칸 화면 (0x0001D0A4). load 면 타이틀의 CONTINUE: 화면을 새로 그리고, 고른 칸 번호를 돌려준다
// (취소하면 -1). load 가 아니면 필드 메뉴의 저장: 고를 때마다 save(칸)를 부르고, Esc 로 끝나면 -1.
int SaveSlotScreen(Engine& e, const SaveStore& store, bool load, const std::function<void(int)>& save);

class Menu {
public:
    Menu(Engine& engine, Field& field, GameState& state, const SaveStore& store);

    // 0x00018DCC. 아이템이 사건을 일으키면 그 사건 번호를 돌려준다 (원본 0x0007B870, 없으면 -1).
    // 원본은 이 함수 끝에서 바로 사건을 실행한다 (0x00025304). 포트는 부르는 쪽이 실행한다.
    int Run();

    // 아이템·무기 상점 (0x00029A1C). number 는 가격표 덩어리, kind 0 아이템 / 1 무기·방어구
    void Shop(int number, int kind);
    // 마법 상점 (0x0002AA0C)
    void MagicShop(int number);
    // 여관 (0x0002B3CC). 잠을 잤으면 true: 원본은 이어서 지금 사건을 인자 0 으로 다시 실행한다.
    bool Inn(int number);

private:
    // ---- 틀 (menu.cpp) ----
    void EnterMenu();          // 0x00028700
    void LoadParty();          // 0x00027998
    void OpenAnimation();      // 0x000191E4
    int Select();              // 0x0001ACFC
    void DrawEntries();        // 0x00019F3C
    bool SaveAllowed() const;  // 저장 칸을 고를 수 있는가 (변수 2번, 치트)
    void CollapseAnimation();  // 0x00018F14
    void SubmenuFrame();       // 0x00019658
    void CloseAnimation();     // 0x000194BC
    void ExitMenu();           // 0x00028618
    void Save(int slot);       // 0x0001C57C
    int Quit();                // 0x00016DC8 (0 = 예)
    void Volume();             // 0x0001D994
    void DrawVolume(int sel);  // 0x0001D7FC
    void EntryImage(int y, int slot, bool lit);  // 메뉴 칸 그림 (원본 7칸 + 치트 칸)
    void TitleImage();                           // 하위 화면 제목

    // ---- 치트 칸 (menu_cheat.cpp). 원본 그림 묶음으로 실행 중에 만든다. ----
    static constexpr int kEntries = 8;  // 원본 7칸 + 치트
    static constexpr int kCheatSlot = 7;
    void BuildCheatEntry();
    void DrawBar(int x, int y, const std::vector<std::uint8_t>& bar);
    void Cheats();
    std::array<std::vector<std::uint8_t>, 2> cheat_bar_;  // 112x16 픽셀: 흐림, 밝음 (0xFF = 비움)
    std::vector<std::uint8_t> cheat_title_;               // 제목 글자 (112x16)
    std::vector<std::uint8_t> TextBar(const char* text) const;  // 하위 화면 제목처럼 쓴 영문 글자 (112x16)

    // ---- 구슬·소환수 정보 (menu_info.cpp). STATUS 화면에서 스페이스로 넘긴다. 원본에 없는 화면. ----
    void InfoPanel(const char* title);
    void DrawOrbInfo(int id, int& scroll);  // 줄이 많으면 scroll 부터 (위·아래 키)
    void DrawSummonInfo();
    void DrawRatio(int x, int y, int now, int max, std::uint8_t color);
    int OrbList(int id, int* out) const;   // 보여 줄 구슬 번호들 (레벨이 있거나 장착한 것)
    static int InfoRows();

    // ---- 동료 (menu_party.cpp) ----
    int PickMember(int mode);                 // 0x0001AE4C (상태) / 0x00016B48 (장비) / 0x00018BD0 (마법)
    void DrawPartyGrid(int sel, bool info);   // 0x0001A034
    void DrawMemberCard(int x, int y, int slot, bool selected);  // 0x00019A6C
    const std::uint8_t* MemberFrame(int slot, int status);      // 상태 이상 색 + 걸음 그림 (0x00019A6C 앞부분)
    int Status(int slot);                     // 0x0001B028
    void DrawStatus(int id);                  // 0x0001A640
    void DrawEquipIcons(int id, bool status_screen);  // 0x00014DA8
    void RecalcStats(int id);                 // 0x0001A204
    int Equip(int slot);                      // 0x00016890
    void DrawEquipStats(int slot);            // 0x00014F84
    void DrawEquipColumn(int col, int slot);  // 0x000151B8
    void EquipSlots(int slot);                // 0x00016388
    void DrawEquipSlotCursor(int slot, int cur);  // 0x000156F8
    void ChooseEquipment(int cur, int slot);  // 0x000160D8
    void BuildEquipList(int cur, int id);     // 0x00015298
    void DrawEquipList(int top, int row);     // 0x00015518
    void DrawEquipPreview(int id, int cur, int weapon);  // 0x00015808
    bool TryEquip(int id, int cur, int weapon);          // 0x00015E88
    void AutoEquip(int id);                   // 0x000166D0
    void UnequipAll(int id);                  // 0x00016658
    int Magic(int slot);                      // 0x000187F4
    void MagicPanel(int slot);                // 0x0001872C
    void DrawCasterStats(int slot);           // 0x000182F0
    void BuildSpellList(int id);              // 0x000186C4
    void DrawSpellList(int top, int row);     // 0x00018554
    void DrawPartyStrip();                    // 0x00017A78
    void DrawCastEffect(int target, int frames);  // 0x00017C18
    void Cast(int index, int slot);           // 0x00017D54

    // ---- 아이템 (menu_items.cpp) ----
    void Items();                             // 0x000173B4
    void BuildItemList();                     // 0x00028408(0)
    void DrawItemList(int top, int row);      // 0x00019930
    void DrawItemLine(int x, int y, int index);  // 0x000197A0
    void UseItem(int index);                  // 0x0001B844
    void DrawItemTargets(int sel, int index); // 0x0001B218
    void ApplyItem(int id, int item);         // 0x0001B2F8
    void Sleep();                             // 0x00016F38

    // ---- 상점 (menu_shop.cpp) ----
    void LoadPrices(const char* file, int number);  // 0x0002897C: .\DATA\<file> 의 덩어리 number
    int Price(int index, int half) const;     // 가격표 u16 (index x 4 + half x 2), 없으면 0
    int ShopWheel();                          // 0x00028C18: 고른 칸, 취소 -1
    void DrawWheel(int dir);                  // 0x00028A68
    void DrawMoney();                         // 0x0002879C
    void DrawMoneyCoin(int frame);            // 동전 그림이 도는 돈 (0x00029590 들의 앞부분)
    void ShopPanels(int kind);                // 0x00029BB4
    void RestoreField();                      // 0x00029B1C
    void BuildBuyList(int kind);              // 0x0002834C
    void BuildSellList(int kind);             // 0x00028408
    void Buy(int kind, bool compare);         // 0x00028180
    void Sell(int kind, bool compare);        // 0x00027254
    void DrawShopList(int sel, int kind, bool compare);    // 0x00028F0C
    void ScrollShopList(int sel, int dir, int kind, bool compare);  // 0x00029308
    void DrawArrows(int sel);                 // 0x000273C8
    void BuyCount(int id, int price, int kind, bool compare);   // 0x00027EE4
    void SellCount(int id, int price, int kind, bool compare);  // 0x00028CF8
    void DrawCount(int id, int price, int count, bool still, bool sell, int kind, bool compare);  // 0x00029590
    void CompareAll(int weapon);              // 0x000278F8
    void Compare(int slot, int weapon);       // 0x00027520
    void DrawComparison();                    // 0x00027B68
    void AnimStep();                          // 걸음 그림 다음 칸 (타이머 플래그 0x0007E044)
    const std::uint8_t* WalkFrame(int slot, int frame) const;
    void MagicBuy();                          // 0x0002A8D8
    void DrawSpellShop(int sel);              // 0x0002A4A4
    void ScrollSpellShop(int sel, int dir);   // 0x0002A77C
    void Learn(int spell, int price);         // 0x0002A368
    void MarkLearners(int spell);             // 0x00029ECC
    void DrawLearners(int sel, int spell, int frames);  // 0x00029F74
    bool KnowsSpell(int id, int spell) const; // 0x00029DF4
    int InnConfirm(int which);                // 0x0002AD7C (0 = 예)
    void DrawInnConfirm(int sel, int which, int frames);  // 0x0002AAE4
    void InnSleep();                          // 0x0002B0E8
    void InnSave();                           // 0x0002AE88
    void RestAll();                           // 0x0002AFDC

    // ---- 그리기 도우미 ----
    std::uint32_t D() const;   // 그리는 페이지 (+스크롤)
    std::uint32_t C() const;   // 깨끗한 페이지
    std::uint32_t S() const;   // 보이는 페이지
    void Image(int x, int y, int index);
    void Present();            // (*0x0007FD40)() = 페이지 넘기기 + 0x0002CA5E(16,16,320,200, 그림 <- 깨끗)
    void Keep();               // 0x0002CB5F(16,16,320,200, 깨끗 <- 그림)
    void Panel(int index);     // 배경 0x60 + 판 index 를 그리고 Keep
    void Flash();              // 0x0002CD51(0xFF) + 넘기기: 쓰거나 고칠 때 한 번 번쩍인다
    int Key();                 // 0x000148B4
    void Sfx(int n);
    bool AnimTick();           // 타이머 플래그 0x0007E044 를 가져간다

    // ---- 세이브 칸 ----
    static std::uint32_t Member(int id, std::uint32_t field) { return 0x7EB10 + 0x99 * static_cast<std::uint32_t>(id) + field; }
    int PartyId(int slot) const;  // 0x0007EA2A[slot * 2] (원본처럼 개수 밖도 읽는다)
    std::uint8_t M8(int id, std::uint32_t f) const;
    void SetM8(int id, std::uint32_t f, std::uint8_t v);
    std::uint16_t M16(int id, std::uint32_t f) const;
    void SetM16(int id, std::uint32_t f, std::uint16_t v);
    std::uint8_t& ItemCount(int item);    // 0x0007EA38
    std::uint8_t& WeaponCount(int item);  // 0x0007EA5F
    // 기록이 없으면(원본은 표 밖을 읽는다) 0
    int WeaponByte(int weapon, int offset) const;
    int WeaponWord(int weapon, int offset) const;  // 부호 있는 16비트
    int ItemByte(int item, int offset) const;
    int ItemWord(int item, int offset) const;
    int MagicByte(int spell, int offset) const;
    int MagicWord(int spell, int offset) const;
    std::string RecordText(const std::uint8_t* record, int offset, int max) const;

    Engine& e_;
    Field& field_;
    GameState& state_;
    const SaveStore& store_;
    MenuKey keys_;

    int cursor_ = 3;   // 0x0007EB0E: 메뉴 칸
    int event_ = -1;   // 0x0007B870
    int anim_ = 8;     // 0x0007163C: 인물 걸음 그림 / 장비 칸 깜빡임
    std::array<std::uint8_t, 5> order_{};  // 0x0007EA2A: 함께 다니는 동료 번호 (2바이트 간격)
    int count_ = 0;    // 0x0007F1A4
    std::vector<formats::ImageBank> sets_;  // 0x00071638: 동료마다 PEOPLE 그림
    // 0x0007E610 (6바이트 간격의 u16), 개수 0x0007E550. 원본은 목록이 비어도 앞 목록의 값을 읽으므로 배열로 둔다.
    std::array<int, 256> list_{};
    int list_count_ = 0;
    std::array<int, 256> price_{};  // 0x0007E612: 목록 칸의 값 (상점에서는 가격)
    int party_x_ = 0;  // 0x0007E554: 상점 화면의 동료 그림 시작 x
    int shop_mode_ = 0;  // 0x0007E558: 0 상점, 1 마법 상점, 2 여관 (칸 그림표)
    std::vector<std::uint8_t> prices_;  // 0x00071640: 가격표 덩어리
    // 0x0007EA2B (동료 칸마다): 무기 0 없음, 1 바꿀 수 있음, 2 이미 장착, 3 장착 못 함 /
    // 마법 0 배울 수 없음, 1 이미 앎, 2 배울 수 있음
    std::array<std::uint8_t, 5> mark_{};
    struct Delta { int dx = 0, dy = 0, image = 0; };
    std::array<std::array<Delta, 4>, 5> delta_{};  // 0x0007E55C: 능력치 4개가 오르는지 (화살표 그림)
};

}  // namespace protocoss::game

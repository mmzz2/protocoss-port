// 포트 설정 화면 (원본 게임에는 없는 것). 게임 화면 위에 판을 띄우고, 터치 조작 표시 방식과 치트를
// 켜고 끈다. 글자는 원본 글꼴(HANGUL.FNT, ENGLISH.FNT)로 그린다.
//
// 여는 법: 데스크톱 F1, 게임패드 Start, 터치는 오른쪽 위 작은 단추. 열려 있는 동안 게임은 멈춘다.
// (Select 는 Android 에서 뒤로 가기 키와 같은 단추라 게임의 Esc 로 쓴다.)
// 조작: 위·아래로 고르고, 확인·스페이스·좌우로 바꾸고, 취소로 닫는다. 터치는 줄을 누르면 바뀌고 판 밖을
// 누르면 닫힌다.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "app/settings.h"
#include "core/formats/font.h"

namespace protocoss::app {

class SettingsScreen {
public:
    SettingsScreen() = default;
    ~SettingsScreen();
    SettingsScreen(const SettingsScreen&) = delete;
    SettingsScreen& operator=(const SettingsScreen&) = delete;

    void SetFont(std::optional<formats::Font> font) { font_ = std::move(font); }
    bool Available() const { return font_.has_value(); }

    bool IsOpen() const { return open_; }
    // gift_pending: 타나토스의 구슬 얻기가 이미 걸려 있는지 (그 줄에 "예약됨" 으로 보인다)
    void Open(const Settings& current, bool gift_pending = false);
    void Close() { open_ = false; }
    // 지금 화면의 값 (열려 있는 동안 바뀐다)
    const Settings& Values() const { return values_; }
    // 타나토스의 구슬 얻기를 골랐는지 (닫을 때 엔진에 건다)
    bool GiftRequested() const { return gift_; }

    // 열려 있을 때 입력을 처리한다. 값이 바뀌면 true.
    bool HandleEvent(SDL_Renderer* renderer, const SDL_Event& event);
    // 논리 좌표(320x240)로 그린다
    void Render(SDL_Renderer* renderer);

private:
    int Rows() const;
    void Move(int delta);
    bool Toggle(int row, int dir);
    std::string Label(int row) const;
    std::string Value(int row) const;
    SDL_Texture* Text(SDL_Renderer* renderer, const std::string& utf8);

    std::optional<formats::Font> font_;
    bool open_ = false;
    Settings values_;
    int cursor_ = 0;
    bool gift_ = false;
    int stick_y_ = 0;  // 스틱 세로 방향 (-1, 0, 1): 기울일 때 한 번만 움직인다
    std::map<std::string, SDL_Texture*> cache_;
    SDL_Renderer* cache_owner_ = nullptr;
};

}  // namespace protocoss::app

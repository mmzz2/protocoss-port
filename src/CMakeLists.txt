# 플랫폼 독립 엔진 코어와 원본 동작 재현 (게임 스레드)
add_library(protocoss_core STATIC
    core/audio/mixer.cpp
    core/audio/opl_music.cpp
    core/formats/amos_movie.cpp
    core/formats/font.cpp
    core/formats/image_bank.cpp
    core/formats/map.cpp
    core/formats/mfa.cpp
    core/formats/original_exe.cpp
    core/formats/vis.cpp
    core/fs/data_locator.cpp
    core/fs/game_data.cpp
    core/gfx/framebuffer.cpp
    core/input/keyboard.cpp
    core/input/sdl_keymap.cpp
    core/system/retrace_clock.cpp
    core/video/vga.cpp
    game/battle.cpp
    game/battle_cmd.cpp
    game/battle_draw.cpp
    game/battle_spell.cpp
    game/battle_summon.cpp
    game/battle_turn.cpp
    game/engine.cpp
    game/field.cpp
    game/field_autoanim.cpp
    game/field_cutscene.cpp
    game/field_dialogue.cpp
    game/field_events.cpp
    game/field_loop.cpp
    game/field_move.cpp
    game/field_people.cpp
    game/game_main.cpp
    game/game_state.cpp
    game/menu.cpp
    game/menu_cheat.cpp
    game/menu_info.cpp
    game/menu_items.cpp
    game/menu_shop.cpp
    game/menu_key.cpp
    game/menu_party.cpp
    game/save_store.cpp
    game/scenes/ending.cpp
    game/scenes/prologue.cpp
    game/scenes/title.cpp
    game/screen_warp.cpp
    game/script_vm.cpp
)
target_include_directories(protocoss_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(protocoss_core PUBLIC SDL3::SDL3 PRIVATE ymfm)
target_compile_definitions(protocoss_core PUBLIC
    PROTOCOSS_VERSION="${PROJECT_VERSION}"
    PROTOCOSS_EDITION="${PROTOCOSS_EDITION}"
    PROTOCOSS_EDITION_${PROTOCOSS_EDITION}=1)

if(MSVC)
    target_compile_options(protocoss_core PUBLIC /W4 /utf-8)
else()
    target_compile_options(protocoss_core PUBLIC -Wall -Wextra)
endif()

find_package(Threads REQUIRED)
target_link_libraries(protocoss_core PUBLIC Threads::Threads)

set(PROTOCOSS_APP_SOURCES app/main.cpp app/gamepad_input.cpp app/settings.cpp app/settings_screen.cpp app/touch_overlay.cpp)

if(ANDROID)
    # SDLActivity는 libmain.so 의 SDL_main 을 부른다.
    add_library(main SHARED ${PROTOCOSS_APP_SOURCES})
    target_link_libraries(main PRIVATE protocoss_core)
else()
    add_executable(protocoss WIN32 ${PROTOCOSS_APP_SOURCES})
    target_link_libraries(protocoss PRIVATE protocoss_core)
    # 실행 파일 옆에 SDL3 공유 라이브러리를 둔다.
    add_custom_command(TARGET protocoss POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:protocoss>)

    # 검증 도구 (tools/verify_engine.py)
    add_executable(protocoss-assetcheck tools/assetcheck.cpp app/gamepad_input.cpp app/settings.cpp app/settings_screen.cpp)
    target_link_libraries(protocoss-assetcheck PRIVATE protocoss_core)
    target_compile_definitions(protocoss-assetcheck PRIVATE SDL_MAIN_HANDLED)
    add_custom_command(TARGET protocoss-assetcheck POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:protocoss-assetcheck>)
endif()

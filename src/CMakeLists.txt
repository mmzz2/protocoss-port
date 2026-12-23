# 플랫폼 독립 엔진 코어
add_library(protocoss_core STATIC
    core/gfx/framebuffer.cpp
    core/fs/data_locator.cpp
)
target_include_directories(protocoss_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(protocoss_core PUBLIC SDL3::SDL3)
target_compile_definitions(protocoss_core PUBLIC
    PROTOCOSS_VERSION="${PROJECT_VERSION}"
    PROTOCOSS_EDITION="${PROTOCOSS_EDITION}"
    PROTOCOSS_EDITION_${PROTOCOSS_EDITION}=1)

if(MSVC)
    target_compile_options(protocoss_core PUBLIC /W4 /utf-8)
else()
    target_compile_options(protocoss_core PUBLIC -Wall -Wextra)
endif()

set(PROTOCOSS_APP_SOURCES app/main.cpp)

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
endif()

# SDL3 준비.
#
# PROTOCOSS_SDL_SOURCE_DIR 가 주어지면 그 소스를 쓴다 (Android: Gradle이 platform/android/.sdl/ 에 받아 둔다).
# 없으면 FetchContent로 같은 릴리스를 받는다 (데스크톱). 버전과 해시는 platform/android/app/build.gradle.kts 와 맞춘다.

set(PROTOCOSS_SDL_VERSION "3.4.22")
set(PROTOCOSS_SDL_SHA256 "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427")
set(PROTOCOSS_SDL_SOURCE_DIR "" CACHE PATH "Existing SDL3 source tree (optional)")

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

if(PROTOCOSS_SDL_SOURCE_DIR)
    add_subdirectory("${PROTOCOSS_SDL_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/SDL3" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(SDL3
        URL "https://github.com/libsdl-org/SDL/releases/download/release-${PROTOCOSS_SDL_VERSION}/SDL3-${PROTOCOSS_SDL_VERSION}.tar.gz"
        URL_HASH "SHA256=${PROTOCOSS_SDL_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(SDL3)
endif()

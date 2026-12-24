# ymfm (Aaron Giles, BSD 3-Clause): OPL2 (YM3812) 에뮬레이터. 음악 (MFA) 재생에 쓴다.
#
# PROTOCOSS_YMFM_SOURCE_DIR 가 주어지면 그 소스를 쓰고, 없으면 FetchContent 로 고정한 커밋을 받는다.
# 라이선스 전문은 받은 소스의 LICENSE 에 있고, 배포물에는 docs/THIRD_PARTY.md 의 고지를 넣는다.

set(PROTOCOSS_YMFM_COMMIT "7c14828549bcfc0fde5347aa32518eb25386d68b")
set(PROTOCOSS_YMFM_SHA256 "d7d4d005bbf0b26ee00eae20609db08b5775e9071e1f47e79e1f1d0d53e10460")
set(PROTOCOSS_YMFM_SOURCE_DIR "" CACHE PATH "Existing ymfm source tree (optional)")

if(PROTOCOSS_YMFM_SOURCE_DIR)
    set(protocoss_ymfm_dir "${PROTOCOSS_YMFM_SOURCE_DIR}")
else()
    include(FetchContent)
    # SOURCE_SUBDIR 에 CMakeLists 가 없으므로 받기만 하고, 빌드 대상은 아래에서 직접 만든다
    FetchContent_Declare(ymfm
        URL "https://github.com/aaronsgiles/ymfm/archive/${PROTOCOSS_YMFM_COMMIT}.tar.gz"
        URL_HASH "SHA256=${PROTOCOSS_YMFM_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR protocoss-no-cmake)
    FetchContent_MakeAvailable(ymfm)
    set(protocoss_ymfm_dir "${ymfm_SOURCE_DIR}")
endif()

add_library(ymfm STATIC
    "${protocoss_ymfm_dir}/src/ymfm_opl.cpp"
    "${protocoss_ymfm_dir}/src/ymfm_adpcm.cpp"
    "${protocoss_ymfm_dir}/src/ymfm_pcm.cpp")
target_include_directories(ymfm SYSTEM PUBLIC "${protocoss_ymfm_dir}/src")
set_target_properties(ymfm PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(ymfm PRIVATE /W0 /utf-8)
else()
    target_compile_options(ymfm PRIVATE -w)
endif()

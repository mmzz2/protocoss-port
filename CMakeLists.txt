cmake_minimum_required(VERSION 3.24)

project(protocoss
    VERSION 1.0.10
    DESCRIPTION "Engine reimplementation of the 1996 DOS RPG Protocoss"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 빌드 판: dev(데스크톱 개발), pub(공개판), personal(개인판). docs/02-porting-plan.md 3.4절
set(PROTOCOSS_EDITION "dev" CACHE STRING "Build edition: dev, pub or personal")
set_property(CACHE PROTOCOSS_EDITION PROPERTY STRINGS dev pub personal)
if(NOT PROTOCOSS_EDITION MATCHES "^(dev|pub|personal)$")
    message(FATAL_ERROR "PROTOCOSS_EDITION must be dev, pub or personal (got '${PROTOCOSS_EDITION}')")
endif()

include(cmake/SDL3.cmake)
include(cmake/ymfm.cmake)

add_subdirectory(src)

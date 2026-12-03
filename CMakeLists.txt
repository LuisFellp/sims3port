cmake_minimum_required(VERSION 3.21)
project(sims3port LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(unofficial-unicorn CONFIG QUIET)
if(NOT TARGET unofficial::unicorn::unicorn)
    find_path(UNICORN_INCLUDE unicorn/unicorn.h REQUIRED)
    find_library(UNICORN_LIB unicorn REQUIRED)
    add_library(unicorn_lib UNKNOWN IMPORTED)
    set_target_properties(unicorn_lib PROPERTIES IMPORTED_LOCATION "${UNICORN_LIB}"
                          INTERFACE_INCLUDE_DIRECTORIES "${UNICORN_INCLUDE}")
    set(UNICORN_TARGET unicorn_lib)
else()
    set(UNICORN_TARGET unofficial::unicorn::unicorn)
endif()
find_package(SDL2 CONFIG REQUIRED)
find_package(LibLZMA REQUIRED)
find_package(ZLIB REQUIRED)
find_path(MINIMP3_INCLUDE minimp3/minimp3.h REQUIRED)

file(GLOB HLE_SOURCES CONFIGURE_DEPENDS src/hle/*.cpp)
add_executable(sims3port
    src/main.cpp
    src/log.cpp
    src/emu.cpp
    src/loader.cpp
    src/host.cpp
    src/overlay.cpp
    src/crash.cpp
    src/ref_engine.cpp
    ${HLE_SOURCES}
)
target_include_directories(sims3port PRIVATE src third_party/khronos ${MINIMP3_INCLUDE})
target_link_libraries(sims3port PRIVATE ${UNICORN_TARGET} SDL2::SDL2 LibLZMA::LibLZMA ZLIB::ZLIB)
target_compile_definitions(sims3port PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX SDL_MAIN_HANDLED)
if(MSVC)
    target_compile_options(sims3port PRIVATE /W3 /utf-8 /permissive-)
endif()

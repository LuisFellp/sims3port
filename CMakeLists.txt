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

# Optional dynarmic A32 JIT backend (tools/fetch_dynarmic.sh puts the azahar-emu fork in build/deps).
option(S3E_DYNARMIC "Build the dynarmic CPU backend" ON)
set(S3E_DYNARMIC_DIR "${CMAKE_SOURCE_DIR}/build/deps/dynarmic" CACHE PATH "dynarmic source tree")
if(S3E_DYNARMIC AND NOT EXISTS "${S3E_DYNARMIC_DIR}/CMakeLists.txt")
    message(WARNING "dynarmic not found at ${S3E_DYNARMIC_DIR} (run tools/fetch_dynarmic.sh); backend disabled")
    set(S3E_DYNARMIC OFF)
endif()
if(S3E_DYNARMIC)
    set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
    set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
    set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
    set(DYNARMIC_FRONTENDS "A32" CACHE STRING "" FORCE)
    find_package(Boost REQUIRED)
    add_subdirectory("${S3E_DYNARMIC_DIR}" "${CMAKE_BINARY_DIR}/dynarmic" EXCLUDE_FROM_ALL SYSTEM)
endif()

file(GLOB HLE_SOURCES CONFIGURE_DEPENDS src/hle/*.cpp)
list(REMOVE_ITEM HLE_SOURCES "${CMAKE_SOURCE_DIR}/src/hle/fsr_vk.cpp")
add_executable(sims3port
    src/main.cpp
    src/log.cpp
    src/emu.cpp
    src/loader.cpp
    src/host.cpp
    src/overlay.cpp
    src/settings_menu.cpp
    src/mods.cpp
    src/crash.cpp
    src/ref_engine.cpp
    ${HLE_SOURCES}
)
target_include_directories(sims3port PRIVATE src third_party/khronos ${MINIMP3_INCLUDE})
target_link_libraries(sims3port PRIVATE ${UNICORN_TARGET} SDL2::SDL2 LibLZMA::LibLZMA ZLIB::ZLIB)
target_compile_definitions(sims3port PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX SDL_MAIN_HANDLED)
if(S3E_DYNARMIC)
    target_sources(sims3port PRIVATE src/cpu_dynarmic.cpp src/dyn_diff.cpp src/cputest.cpp)
    target_link_libraries(sims3port PRIVATE dynarmic)
    target_compile_definitions(sims3port PRIVATE S3E_HAVE_DYNARMIC=1)
endif()
if(MSVC)
    target_compile_options(sims3port PRIVATE /W3 /utf-8 /permissive-)
endif()

# Example hook mod (docs/MODDING.md): mods/examples/free-shopping/free_shopping.dll, built next to its mod.json.
add_library(free_shopping SHARED mods/examples/free-shopping/src/free_shopping.cpp)
target_include_directories(free_shopping PRIVATE src)
if(MSVC)
    target_compile_options(free_shopping PRIVATE /utf-8)
endif()
set_target_properties(free_shopping PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/mods/examples/free-shopping"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/mods/examples/free-shopping"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_SOURCE_DIR}/mods/examples/free-shopping"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}/mods/examples/free-shopping")
add_dependencies(sims3port free_shopping)

# ANGLE (--renderer vulkan|d3d11): copy libEGL/libGLESv2 built by tools/build_angle.ps1 next to the exe.
set(ANGLE_BIN "${CMAKE_SOURCE_DIR}/build/angle-bin")
if(EXISTS "${ANGLE_BIN}/libGLESv2.dll")
    add_custom_command(TARGET sims3port POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ANGLE_BIN}/libEGL.dll" "${ANGLE_BIN}/libGLESv2.dll" "${ANGLE_BIN}/vulkan-1.dll"
                $<TARGET_FILE_DIR:sims3port>)
endif()

# FSR (--fsr, needs --renderer vulkan): FidelityFX SDK 2.4 headers + signed DLLs from refs/fidelityfx-sdk-2.4
# (git clone --branch v2.4.0 https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) and the Vulkan
# headers of the ANGLE checkout. Without them src/fsr_stub.cpp makes --fsr report "not built".
set(FFX_KIT "${CMAKE_SOURCE_DIR}/refs/fidelityfx-sdk-2.4/Kits/FidelityFX")
set(VK_HEADERS "${CMAKE_SOURCE_DIR}/build/angle-work/angle/third_party/vulkan-headers/src/include")
if(EXISTS "${FFX_KIT}/upscalers/include/ffx_upscale.h" AND EXISTS "${VK_HEADERS}/vulkan/vulkan_core.h")
    target_sources(sims3port PRIVATE src/hle/fsr_vk.cpp)
    set_source_files_properties(src/hle/fsr_vk.cpp PROPERTIES INCLUDE_DIRECTORIES
        "${FFX_KIT}/api/include;${FFX_KIT}/upscalers/include;${VK_HEADERS}")
    add_custom_command(TARGET sims3port POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${FFX_KIT}/signedbin/amd_fidelityfx_loader_vk.dll" "${FFX_KIT}/signedbin/amd_fidelityfx_upscaler_vk.dll"
                "${FFX_KIT}/signedbin/amd_fidelityfx_framegeneration_vk.dll" $<TARGET_FILE_DIR:sims3port>)
    message(STATUS "FSR: FidelityFX SDK found")
else()
    target_sources(sims3port PRIVATE src/fsr_stub.cpp)
    message(STATUS "FSR: FidelityFX SDK / Vulkan headers not found, --fsr disabled")
endif()

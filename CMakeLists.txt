cmake_minimum_required(VERSION 3.22)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS VERSION battlecity_version LIMIT_COUNT 1)
project(BattleCity VERSION "${battlecity_version}" LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(data "${CMAKE_CURRENT_BINARY_DIR}/data.inc")
add_custom_command(OUTPUT "${data}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/core/assets.py" "${data}"
    DEPENDS core/assets.py core/audio-cues.json core/stages.json core/patterns.chr VERBATIM)
add_custom_target(assets DEPENDS "${data}")
include_directories(core "${CMAKE_CURRENT_BINARY_DIR}")
add_compile_options(-Wall -Wextra -fno-exceptions -fno-rtti -ffp-contract=off)
if(ANDROID)
    add_library(battlecity SHARED core/game.cpp core/menu.cpp runtime/android/native.cpp)
    target_link_libraries(battlecity PRIVATE android aaudio)
else()
    add_executable(replay tests/core/replay.cpp)
    add_dependencies(replay assets)
    add_executable(checks tests/core/checks.cpp core/menu.cpp)
    add_dependencies(checks assets)
    find_program(WASM_CLANG NAMES clang++ REQUIRED)
    set(exports game_init game_reset game_step game_frame game_active game_framebuffer
        game_audio_read game_audio_count game_save game_save_size game_load game_rewind
        game_menu menu_state menu_layout)
    list(TRANSFORM exports PREPEND "-Wl,--export=")
    add_custom_command(OUTPUT battlecity.wasm
        COMMAND "${WASM_CLANG}" --target=wasm32 -std=c++17 -Oz -flto -nostdlib
            -fno-rtti -fno-exceptions -ffp-contract=off -mbulk-memory
            -I "${CMAKE_CURRENT_BINARY_DIR}" -Wl,--no-entry,--strip-all ${exports}
            "${CMAKE_CURRENT_SOURCE_DIR}/core/game.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/core/menu.cpp"
            -o battlecity.wasm
        DEPENDS "${data}" core/game.cpp core/game.h core/menu.cpp core/menu.h
            core/actors.inc core/combat-random.inc core/graphics.inc core/sound.inc core/state.inc VERBATIM)
    add_custom_target(web ALL DEPENDS battlecity.wasm)
    add_dependencies(web assets)
endif()
if(ANDROID)
    add_dependencies(battlecity assets)
endif()

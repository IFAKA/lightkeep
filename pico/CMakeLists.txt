# LIGHTKEEP on the Raspberry Pi Pico 2 (RP2350). The board code is the console-core repo's (pico/board.cmake).
#
#   export PICO_SDK_PATH=~/pico-sdk          (SDK 2.2.0 or newer, with submodule lib/tinyusb)
#   cmake -S pico -B build-pico -DCONSOLE=<console-core>      (default: ../console-core)
#   cmake --build build-pico -j
#   -> build-pico/lightkeep.uf2        the game: hold BOOTSEL, plug in USB, copy it to the RPI-RP2 drive
#   -> build-pico/lightkeep_bench.uf2  the benchmark: starts a world, runs 600 scripted frames, prints the times on USB
# Knobs (cmake -DNAME=value): see console-core pico/board.cmake.
cmake_minimum_required(VERSION 3.13)
set(CONSOLE "" CACHE PATH "the console-core folder")
if(CONSOLE STREQUAL "")
    foreach(c ${CMAKE_CURRENT_LIST_DIR}/../../console-core ${CMAKE_CURRENT_LIST_DIR}/../../../../console-core ${CMAKE_CURRENT_LIST_DIR}/../../../../../console-core)
        if(EXISTS ${c}/pico/board.cmake AND CONSOLE STREQUAL "")
            get_filename_component(CONSOLE ${c} ABSOLUTE)
        endif()
    endforeach()
endif()
if(CONSOLE STREQUAL "")
    message(FATAL_ERROR "console-core not found: cmake -DCONSOLE=<path of console-core>")
endif()

set(PICO_BOARD pico2 CACHE STRING "")
include(${CONSOLE}/pico/pico_sdk_import.cmake)
project(lightkeep C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()
include(${CONSOLE}/pico/board.cmake)

file(GLOB LK_SOURCES ${CMAKE_CURRENT_LIST_DIR}/../src/*.c)
game_target(lightkeep GAME_DIR ${CMAKE_CURRENT_LIST_DIR}/../src SOURCES ${LK_SOURCES})

# The benchmark: a survival world started at once (no title), the scripted input of make cpu-lk.
game_target(lightkeep_bench GAME_DIR ${CMAKE_CURRENT_LIST_DIR}/../src SOURCES ${LK_SOURCES})
target_compile_definitions(lightkeep_bench PRIVATE BENCH LK_AUTOSTART=1)

# The measuring build (src/measure.c, ./board-measure.sh): -DLK_MEASURE=ON adds target lightkeep_measure (keys: none, output: USB serial).
option(LK_MEASURE "also build lightkeep_measure" OFF)
if(LK_MEASURE)
    game_target(lightkeep_measure GAME_DIR ${CMAKE_CURRENT_LIST_DIR}/../src SOURCES ${LK_SOURCES})
    target_compile_definitions(lightkeep_measure PRIVATE LK_MEASURE)
endif()

# Looser float math (no NaN or infinity handling, no strict order): less work per frame and 3.8 KB less RAM (TRIED.md).
# world.c, climate.c and raft.c switch it off again (their top). -O3 does not fit with the screen. The Arm model builds carry the
# same flag (Makefile).
# Playing together over WiFi (src/coop.c): a Pico 2 W build with -DNET=ON -DPICO_BOARD=pico2_w (console-core PICO.md, "Network").
option(LK_COOP "play together on the same WiFi (needs NET=ON)" OFF)
if(LK_COOP)
    foreach(t lightkeep lightkeep_bench lightkeep_measure)
        if(TARGET ${t})
            target_compile_definitions(${t} PRIVATE LK_COOP)
            if(LK_RELAY)
                target_compile_definitions(${t} PRIVATE "LK_RELAY=\"${LK_RELAY}\"")
            endif()
            target_sources(${t} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/coop_time.c)
        endif()
    endforeach()
endif()

foreach(t lightkeep lightkeep_bench lightkeep_measure)
    if(TARGET ${t})
        target_compile_options(${t} PRIVATE -ffast-math)
    endif()
endforeach()

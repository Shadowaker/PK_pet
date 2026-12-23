# Desktop build of the firmware's LVGL UI (firmware/main/ui), for screenshots and a live window.
#   cmake -S ui_sim -B ui_sim/build -G Ninja && cmake --build ui_sim/build
#   ui_sim/build/ui_sim --screenshot face.png --ms 1500
cmake_minimum_required(VERSION 3.16)
project(ui_sim C)

set(FW_MAIN ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/main)
# Same LVGL source as the board (component manager download, version pinned in firmware/dependencies.lock).
set(LVGL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/managed_components/lvgl__lvgl)
if(NOT EXISTS ${LVGL_DIR}/lvgl.h)
    message(FATAL_ERROR "LVGL not found at ${LVGL_DIR}. Run `idf.py reconfigure` in firmware/ first.")
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 QUIET sdl2)
endif()
if(SDL2_FOUND)
    set(HAVE_SDL 1)
    message(STATUS "SDL2 found: live window enabled")
else()
    set(HAVE_SDL 0)
    message(STATUS "SDL2 not found: screenshot mode only (sudo apt install libsdl2-dev for a window)")
endif()

file(GLOB_RECURSE LVGL_SRC CONFIGURE_DEPENDS ${LVGL_DIR}/src/*.c)
add_library(lvgl STATIC ${LVGL_SRC})
target_include_directories(lvgl PUBLIC ${LVGL_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE UI_SIM_HAVE_SDL=${HAVE_SDL})
target_compile_options(lvgl PRIVATE -O2 -w)
if(HAVE_SDL)
    target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(lvgl PUBLIC ${SDL2_LIBRARIES})
endif()

# Shared UI code: the exact files the firmware compiles.
add_executable(ui_sim
    main.c
    png_write.c
    ${FW_MAIN}/ui/ui_face.c
    ${FW_MAIN}/ui/ui_demo.c
    ${FW_MAIN}/ui/ui_toast.c
    ${FW_MAIN}/ui/ui_menu.c
    ${FW_MAIN}/ui/ui_stats.c
    ${FW_MAIN}/ui/ui_game.c
    ${FW_MAIN}/ui/ui_settings.c
    ${FW_MAIN}/ui/ui_status.c
    ${FW_MAIN}/ui/ui_update.c
    ${FW_MAIN}/game/snack_game.c
)
target_include_directories(ui_sim PRIVATE ${FW_MAIN}/ui ${FW_MAIN}/pet ${FW_MAIN}/game)
target_link_libraries(ui_sim PRIVATE lvgl m)
target_compile_options(ui_sim PRIVATE -Wall -Wextra -Werror -O1)

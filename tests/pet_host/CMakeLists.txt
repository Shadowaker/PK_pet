# Host unit tests for the pure-C modules: firmware/main/pet, input/gesture, input/motion*, game, audio/sfx_synth, ota/ota_version.
#   cmake -S tests/pet_host -B tests/pet_host/build -G Ninja && cmake --build tests/pet_host/build
#   tests/pet_host/build/pet_tests
cmake_minimum_required(VERSION 3.16)
project(pet_host C)

set(PET_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/main/pet)
# Unity test framework from ESP-IDF's own copy (no extra install).
if(DEFINED ENV{IDF_PATH})
    set(IDF_DIR $ENV{IDF_PATH})
else()
    set(IDF_DIR $ENV{HOME}/esp/esp-idf)
endif()
set(UNITY_DIR ${IDF_DIR}/components/unity/unity/src)
if(NOT EXISTS ${UNITY_DIR}/unity.c)
    message(FATAL_ERROR "Unity not found at ${UNITY_DIR} (set IDF_PATH)")
endif()

add_library(pet STATIC ${PET_DIR}/pet.c)
target_include_directories(pet PUBLIC ${PET_DIR})
target_compile_options(pet PRIVATE -Wall -Wextra -Werror -Wfloat-conversion -std=c11)

add_executable(pet_tests test_pet.c ${UNITY_DIR}/unity.c)
target_include_directories(pet_tests PRIVATE ${UNITY_DIR})
target_link_libraries(pet_tests PRIVATE pet m)
target_compile_options(pet_tests PRIVATE -Wall -Wextra)

# Prints a CSV trace of a fixed care scenario; sim/pet_sim.py --check compares with it.
add_executable(pet_trace pet_trace.c)
target_link_libraries(pet_trace PRIVATE pet)
target_compile_options(pet_trace PRIVATE -Wall -Wextra -Werror)

# Gesture recognizer (firmware/main/input/gesture.c)
set(INPUT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/main/input)
add_executable(gesture_tests test_gesture.c ${INPUT_DIR}/gesture.c ${UNITY_DIR}/unity.c)
target_include_directories(gesture_tests PRIVATE ${UNITY_DIR} ${INPUT_DIR})
target_link_libraries(gesture_tests PRIVATE m)
target_compile_options(gesture_tests PRIVATE -Wall -Wextra)
set_source_files_properties(${INPUT_DIR}/gesture.c PROPERTIES COMPILE_OPTIONS "-Werror;-Wfloat-conversion")

# Motion calibration maths (firmware/main/input/motion_cal.c)
add_executable(motion_cal_tests test_motion_cal.c ${INPUT_DIR}/motion_cal.c ${UNITY_DIR}/unity.c)
target_include_directories(motion_cal_tests PRIVATE ${UNITY_DIR} ${INPUT_DIR})
target_link_libraries(motion_cal_tests PRIVATE m)
target_compile_options(motion_cal_tests PRIVATE -Wall -Wextra)
set_source_files_properties(${INPUT_DIR}/motion_cal.c PROPERTIES COMPILE_OPTIONS "-Werror;-Wfloat-conversion")

# Motion events (firmware/main/input/motion.c)
add_executable(motion_tests test_motion.c ${INPUT_DIR}/motion.c ${UNITY_DIR}/unity.c)
target_include_directories(motion_tests PRIVATE ${UNITY_DIR} ${INPUT_DIR})
target_link_libraries(motion_tests PRIVATE m)
target_compile_options(motion_tests PRIVATE -Wall -Wextra)
set_source_files_properties(${INPUT_DIR}/motion.c PROPERTIES COMPILE_OPTIONS "-Werror;-Wfloat-conversion")

# Mini-game logic (firmware/main/game/snack_game.c)
set(GAME_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/main/game)
add_executable(snack_game_tests test_snack_game.c ${GAME_DIR}/snack_game.c ${UNITY_DIR}/unity.c)
target_include_directories(snack_game_tests PRIVATE ${UNITY_DIR} ${GAME_DIR})
target_link_libraries(snack_game_tests PRIVATE m)
target_compile_options(snack_game_tests PRIVATE -Wall -Wextra)
set_source_files_properties(${GAME_DIR}/snack_game.c PROPERTIES COMPILE_OPTIONS "-Werror;-Wfloat-conversion")

# Sound effects (firmware/main/audio/sfx_synth.c): tests + WAV export to listen on the PC
set(AUDIO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/main/audio)
add_executable(sfx_tests test_sfx.c ${AUDIO_DIR}/sfx_synth.c ${UNITY_DIR}/unity.c)
target_include_directories(sfx_tests PRIVATE ${UNITY_DIR} ${AUDIO_DIR})
target_link_libraries(sfx_tests PRIVATE m)
add_executable(sfx_export sfx_export.c ${AUDIO_DIR}/sfx_synth.c)
target_include_directories(sfx_export PRIVATE ${AUDIO_DIR})
target_link_libraries(sfx_export PRIVATE m)
set_source_files_properties(${AUDIO_DIR}/sfx_synth.c PROPERTIES COMPILE_OPTIONS "-Werror;-Wall;-Wextra;-Wfloat-conversion")

# OTA versions and the release manifest (firmware/main/ota/ota_version.c); cJSON from ESP-IDF's copy
set(OTA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/main/ota)
set(CJSON_DIR ${IDF_DIR}/components/json/cJSON)
add_executable(ota_version_tests test_ota_version.c ${OTA_DIR}/ota_version.c ${CJSON_DIR}/cJSON.c ${UNITY_DIR}/unity.c)
target_include_directories(ota_version_tests PRIVATE ${UNITY_DIR} ${OTA_DIR} ${CJSON_DIR})
target_link_libraries(ota_version_tests PRIVATE m)
target_compile_options(ota_version_tests PRIVATE -Wall -Wextra)
set_source_files_properties(${OTA_DIR}/ota_version.c PROPERTIES COMPILE_OPTIONS "-Werror;-Wall;-Wextra;-std=c11")

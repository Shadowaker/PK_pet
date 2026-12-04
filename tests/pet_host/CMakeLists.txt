# Host unit tests for firmware/main/pet (pure C).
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

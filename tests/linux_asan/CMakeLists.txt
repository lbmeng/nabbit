cmake_minimum_required(VERSION 3.24)
project(NabbitLinuxAsanCheck LANGUAGES C)

set(root "${CMAKE_CURRENT_LIST_DIR}/../..")
include("${root}/cmake/GameAsan.cmake")
set(runner "${root}/src/game/runner_linux.c")

add_library(asan-host STATIC probe.c)
target_include_directories(asan-host PUBLIC "${root}/src/game" "${root}/third_party/mhgu/runtime")
add_executable(asan-check "${runner}")
target_link_libraries(asan-check PRIVATE asan-host)
nabbit_enable_game_asan(asan-check "${runner}" asan-host)

enable_testing()
add_test(NAME game-asan-probe COMMAND asan-check)
set_tests_properties(game-asan-probe PROPERTIES TIMEOUT 15)

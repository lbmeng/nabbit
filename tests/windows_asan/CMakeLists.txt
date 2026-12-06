cmake_minimum_required(VERSION 3.24)
project(NabbitWindowsAsanCheck LANGUAGES C)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/GameAsan.cmake")
add_executable(asan-check probe.c)
nabbit_enable_game_asan(asan-check probe.c asan-check)

enable_testing()
add_test(NAME game-asan-probe COMMAND asan-check)
set_tests_properties(game-asan-probe PROPERTIES TIMEOUT 15)

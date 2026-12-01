cmake_minimum_required(VERSION 3.24)
project(Nabbit VERSION 0.1.0 LANGUAGES C CXX)

# Compile the independent helpers before the standalone runner is introduced
add_library(nabbit-arm-helpers STATIC
  third_party/mhgu/runtime/neon.c third_party/mhgu/runtime/simd_int.c)
target_include_directories(nabbit-arm-helpers PRIVATE third_party/mhgu/runtime)

include(CTest)
if(BUILD_TESTING)
  add_executable(nabbit-rbit-tests tests/arm_rbit_tests.c)
  target_include_directories(nabbit-rbit-tests PRIVATE third_party/mhgu/runtime)
  add_test(NAME arm-rbit COMMAND nabbit-rbit-tests)
endif()

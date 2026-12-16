if(NOT WIN32 OR NOT CMAKE_C_COMPILER_ID MATCHES "Clang" OR NOT BUILD_TESTING)
  message(FATAL_ERROR "ROM-free runtime checks require Windows, LLVM-MinGW and BUILD_TESTING")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/RuntimeFixtures.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/GameHost.cmake")

# Compile production host sources without linking a synthetic game executable
add_library(nabbit-runtime-check OBJECT ${NABBIT_HOST_SOURCES})
target_include_directories(nabbit-runtime-check PRIVATE src/game "${GAME_GENERATED}" "${GAME_BACKEND}/runtime")
target_compile_definitions(nabbit-runtime-check PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(nabbit-runtime-check PRIVATE -O1 -fno-strict-aliasing -ffp-contract=off)
target_link_libraries(nabbit-runtime-check PRIVATE nabbit-options nabbit-profiles)
add_dependencies(nabbit-runtime-check nabbit-mii-fallback)

include("${CMAKE_SOURCE_DIR}/cmake/GameGraphics.cmake")
nabbit_add_game_audio()
include("${CMAKE_SOURCE_DIR}/cmake/GameTests.cmake")

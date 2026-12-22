enable_language(C)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import lz4.block, capstone"
  RESULT_VARIABLE HAVE_RECOMPILER_LZ4 OUTPUT_QUIET ERROR_QUIET)
if(NOT HAVE_RECOMPILER_LZ4 EQUAL 0)
  message(FATAL_ERROR "The game recompiler needs Python lz4 and capstone in Python3_EXECUTABLE")
endif()

set(GAME_BACKEND "${CMAKE_SOURCE_DIR}/third_party/mhgu")
set(GAME_GENERATED "${CMAKE_BINARY_DIR}/generated")
add_custom_command(OUTPUT "${GAME_GENERATED}/game_languages.h"
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/generate_game_languages.py"
    "${NABBIT_GAME_DIR}/control.nacp" "${GAME_GENERATED}/game_languages.h"
  DEPENDS tools/generate_game_languages.py "${NABBIT_GAME_DIR}/control.nacp" VERBATIM)
add_custom_target(nabbit-game-languages DEPENDS "${GAME_GENERATED}/game_languages.h")
include("${CMAKE_SOURCE_DIR}/cmake/MiiFallback.cmake")
file(GLOB GAME_GENERATOR_SOURCES CONFIGURE_DEPENDS "${GAME_BACKEND}/tools/*.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${GAME_GENERATOR_SOURCES})

# The generated source list is discovered at configure time
execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/recompile_game.py"
  --game "${NABBIT_GAME_DIR}" --backend "${GAME_BACKEND}" --output "${GAME_GENERATED}"
  COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${NABBIT_GAME_DIR}/exefs/main" "${NABBIT_GAME_DIR}/exefs/sdk"
  "${NABBIT_GAME_DIR}/exefs/main.npdm" tools/recompile_game.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${NABBIT_GAME_DIR}/control.nacp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/game/hle_symbols.txt)
file(GLOB GAME_SOURCES "${GAME_GENERATED}/main/*.c" "${GAME_GENERATED}/sdk/*.c")
file(GLOB_RECURSE GAME_RESOURCE_FILES CONFIGURE_DEPENDS LIST_DIRECTORIES FALSE "${NABBIT_GAME_DIR}/romfs/*")
add_custom_command(OUTPUT "${GAME_GENERATED}/romfs.bin"
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/pack_romfs.py"
    "${NABBIT_GAME_DIR}/romfs" "${GAME_GENERATED}/romfs.bin"
  DEPENDS tools/pack_romfs.py ${GAME_RESOURCE_FILES} VERBATIM)
add_custom_target(nabbit-game-resources DEPENDS "${GAME_GENERATED}/romfs.bin")
include("${CMAKE_SOURCE_DIR}/cmake/GameHost.cmake")
add_executable(nabbit-game WIN32 ${NABBIT_HOST_SOURCES} ${GAME_SOURCES}
  "${GAME_BACKEND}/runtime/neon.c" "${GAME_BACKEND}/runtime/simd_int.c")
target_link_libraries(nabbit-game PRIVATE nabbit-host-files nabbit-icon)
add_dependencies(nabbit-game nabbit-game-resources nabbit-mii-fallback nabbit-game-languages)
target_include_directories(nabbit-game PRIVATE src/common src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
target_compile_options(nabbit-game PRIVATE -O1 -fno-strict-aliasing -ffp-contract=off
  -fno-math-errno -Wno-parentheses-equality -Wno-unused-value)
if(WIN32)
  target_compile_definitions(nabbit-game PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_options(nabbit-game PRIVATE -static "-Wl,--stack,268435456")
  target_link_libraries(nabbit-game PRIVATE winpthread)
else()
  target_link_libraries(nabbit-game PRIVATE ${NABBIT_THREADS})
endif()
target_link_libraries(nabbit-game PRIVATE ${NABBIT_CRYPTO} nabbit-options nabbit-profiles nabbit-pause)
include("${CMAKE_SOURCE_DIR}/cmake/GameGraphics.cmake")
nabbit_add_game_audio()
option(NABBIT_GAME_ASAN "Instrument game graphics and audio host code with AddressSanitizer" OFF)
if(NABBIT_GAME_ASAN)
  include("${CMAKE_SOURCE_DIR}/cmake/GameAsan.cmake")
  nabbit_enable_game_asan(nabbit-game src/game/runner_${NABBIT_PLATFORM}.c
    nabbit-game-graphics nabbit-game-audio)
endif()
add_custom_command(TARGET nabbit-game POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${GAME_BACKEND}/LICENSE"
    "$<TARGET_FILE_DIR:nabbit-game>/MHGURecomp-LICENSE.txt" VERBATIM)

include("${CMAKE_SOURCE_DIR}/cmake/GameTests.cmake")

add_library(nabbit-audio-delay STATIC src/game/audio_delay.c)
target_include_directories(nabbit-audio-delay PUBLIC src/game)
if(BUILD_TESTING)
  add_executable(nabbit-audio-delay-tests tests/game_audio_delay_tests.c)
  target_link_libraries(nabbit-audio-delay-tests PRIVATE nabbit-audio-delay)
  add_test(NAME audio-delay COMMAND nabbit-audio-delay-tests)
endif()

function(nabbit_add_game_audio)
  add_library(nabbit-game-audio OBJECT "${GAME_BACKEND}/runtime/services/audio.c")
  target_include_directories(nabbit-game-audio PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
  target_link_libraries(nabbit-game-audio PRIVATE SDL3::SDL3-static nabbit-options)
  target_compile_options(nabbit-game-audio PRIVATE -O2 -fno-strict-aliasing)
  if(TARGET nabbit-game)
    target_sources(nabbit-game PRIVATE $<TARGET_OBJECTS:nabbit-game-audio>)
    target_link_libraries(nabbit-game PRIVATE nabbit-audio-delay)
    add_custom_command(TARGET nabbit-game POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_SOURCE_DIR}/third_party/ryujinx/LICENSE.txt"
        "$<TARGET_FILE_DIR:nabbit-game>/licenses/Ryujinx.txt" VERBATIM)
  endif()
  if(BUILD_TESTING)
    add_executable(nabbit-audio-tests tests/game_audio_tests.c)
    target_include_directories(nabbit-audio-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
    target_link_libraries(nabbit-audio-tests PRIVATE SDL3::SDL3-static nabbit-options nabbit-audio-delay -Wl,-Bstatic winpthread -Wl,-Bdynamic)
    add_test(NAME game-audio-decoding COMMAND "${Python3_EXECUTABLE}" -B
      "${CMAKE_SOURCE_DIR}/tests/run_isolated_sdl_test.py" "$<TARGET_FILE:nabbit-audio-tests>")
  endif()
endfunction()

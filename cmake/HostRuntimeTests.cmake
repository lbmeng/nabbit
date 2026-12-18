add_executable(nabbit-language-tests tests/game_language_tests.c src/game/language.c)
target_include_directories(nabbit-language-tests PRIVATE src/common src/game)
add_test(NAME game-languages COMMAND nabbit-language-tests)
add_executable(nabbit-language-setting-tests tests/game_language_setting_tests.c
  src/game/language_setting.c src/game/language.c)
target_include_directories(nabbit-language-setting-tests PRIVATE src/common src/game)
target_link_libraries(nabbit-language-setting-tests PRIVATE nabbit-settings)
add_test(NAME game-language-setting COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_SOURCE_DIR}/tests/test_game_language_setting.py" "$<TARGET_FILE:nabbit-language-setting-tests>")
set_tests_properties(game-language-setting PROPERTIES TIMEOUT 30)

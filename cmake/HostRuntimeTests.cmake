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

add_executable(nabbit-log-tests WIN32 tests/game_log_tests.c src/game/log_${NABBIT_PLATFORM}.c)
target_include_directories(nabbit-log-tests PRIVATE src/game)
target_link_libraries(nabbit-log-tests PRIVATE nabbit-host-files)
add_test(NAME game-run-logging COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_SOURCE_DIR}/tests/test_game_log.py" "$<TARGET_FILE:nabbit-log-tests>")
set_tests_properties(game-run-logging PROPERTIES TIMEOUT 30)

add_executable(nabbit-memory-tests tests/game_memory_${NABBIT_PLATFORM}_tests.c src/game/runtime_${NABBIT_PLATFORM}.c)
target_include_directories(nabbit-memory-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
target_link_libraries(nabbit-memory-tests PRIVATE ${NABBIT_THREADS})
add_test(NAME game-${NABBIT_PLATFORM}-memory COMMAND nabbit-memory-tests)

add_executable(nabbit-storage-tests tests/game_storage_tests.c src/game/image_mapping_${NABBIT_PLATFORM}.c)
add_dependencies(nabbit-storage-tests nabbit-mii-fallback)
target_include_directories(nabbit-storage-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
add_test(NAME game-system-storage COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_SOURCE_DIR}/tests/test_game_storage.py" "$<TARGET_FILE:nabbit-storage-tests>")

add_executable(nabbit-save-tests tests/game_save_tests.c src/game/save.c src/game/save_${NABBIT_PLATFORM}.c src/game/active_profile.c)
target_include_directories(nabbit-save-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
target_link_libraries(nabbit-save-tests PRIVATE nabbit-host-files nabbit-profiles ${NABBIT_THREADS})
add_test(NAME game-save-transactions COMMAND "${Python3_EXECUTABLE}" -B
  "${CMAKE_SOURCE_DIR}/tests/test_game_save.py" "$<TARGET_FILE:nabbit-save-tests>")
set_tests_properties(game-save-transactions PROPERTIES TIMEOUT 30)

add_executable(nabbit-commands-tests tests/game_commands_tests.c src/game/graphics/commands.c
  "${GAME_BACKEND}/runtime/nvn/nvn_args.c")
target_include_directories(nabbit-commands-tests PRIVATE src/common src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
target_link_libraries(nabbit-commands-tests PRIVATE ${NABBIT_THREADS})
add_test(NAME game-command-storage COMMAND nabbit-commands-tests)
set_tests_properties(game-command-storage PROPERTIES TIMEOUT 30)

if(NABBIT_CRYPTO)
  add_executable(nabbit-graphics-cache-tests tests/game_graphics_cache_tests.c
    src/game/graphics/cache.c src/game/digest_${NABBIT_PLATFORM}.c)
  target_include_directories(nabbit-graphics-cache-tests PRIVATE src/game)
  target_link_libraries(nabbit-graphics-cache-tests PRIVATE ${NABBIT_CRYPTO} nabbit-host-files)
  add_test(NAME game-graphics-cache COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_game_graphics_cache.py" "$<TARGET_FILE:nabbit-graphics-cache-tests>")
  set_tests_properties(game-graphics-cache PROPERTIES TIMEOUT 20)
endif()

add_executable(nabbit-host-calls-tests tests/game_host_calls_tests.c src/game/host_calls.c)
target_include_directories(nabbit-host-calls-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
target_link_libraries(nabbit-host-calls-tests PRIVATE ${NABBIT_THREADS})
add_test(NAME game-host-calls COMMAND nabbit-host-calls-tests)

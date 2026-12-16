if(BUILD_TESTING)
  add_test(NAME game-language-metadata COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_game_language_metadata.py")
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
  if(TARGET nabbit-game)
    add_test(NAME game-gui-startup COMMAND "${Python3_EXECUTABLE}" -B
      "${CMAKE_SOURCE_DIR}/tests/test_game_gui.py" "$<TARGET_FILE:nabbit-game>")
    set_tests_properties(game-gui-startup PROPERTIES TIMEOUT 30)
    set(NABBIT_TEST_SHADER_CATALOG "" CACHE FILEPATH "Optional local catalog for cold and warm Vulkan preparation tests")
    if(NABBIT_TEST_SHADER_CATALOG)
      add_test(NAME game-graphics-preparation COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_SOURCE_DIR}/tests/test_graphics_preparation.py" "$<TARGET_FILE:nabbit-game>" "${NABBIT_TEST_SHADER_CATALOG}")
      set_tests_properties(game-graphics-preparation PROPERTIES TIMEOUT 3700 LABELS "graphics;integration")
    endif()
  endif()
  add_executable(nabbit-log-tests WIN32 tests/game_log_tests.c src/game/log_${NABBIT_PLATFORM}.c)
  target_include_directories(nabbit-log-tests PRIVATE src/game)
  target_link_libraries(nabbit-log-tests PRIVATE nabbit-host-files)
  add_test(NAME game-run-logging COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_game_log.py" "$<TARGET_FILE:nabbit-log-tests>")
  set_tests_properties(game-run-logging PROPERTIES TIMEOUT 30)
  add_executable(nabbit-storage-tests tests/game_storage_tests.c src/game/image_mapping_${NABBIT_PLATFORM}.c)
  add_dependencies(nabbit-storage-tests nabbit-mii-fallback)
  target_include_directories(nabbit-storage-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
  add_test(NAME game-system-storage COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_game_storage.py" "$<TARGET_FILE:nabbit-storage-tests>")
  add_test(NAME game-lifter-register-pairs COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_lifter_register_pairs.py" "${GAME_BACKEND}")
  add_executable(nabbit-save-tests tests/game_save_tests.c src/game/save.c src/game/save_${NABBIT_PLATFORM}.c src/game/active_profile.c)
  target_include_directories(nabbit-save-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
  target_link_libraries(nabbit-save-tests PRIVATE nabbit-host-files nabbit-profiles -Wl,-Bstatic winpthread -Wl,-Bdynamic)
  add_test(NAME game-save-transactions COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_game_save.py" "$<TARGET_FILE:nabbit-save-tests>")
  set_tests_properties(game-save-transactions PROPERTIES TIMEOUT 30)
  add_test(NAME game-callback-discovery COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_a32_callbacks.py")
  add_test(NAME game-jump-tables COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_a32_jump_tables.py")
  add_executable(nabbit-kernel-tests tests/game_kernel_tests.c src/game/active_profile.c src/game/applet.c src/game/services.c src/game/mii.c src/game/language.c src/game/input.c
    "${GAME_BACKEND}/runtime/kernel.c"
    "${GAME_BACKEND}/runtime/ipc.c")
  target_sources(nabbit-kernel-tests PRIVATE src/game/runtime_${NABBIT_PLATFORM}.c)
  target_include_directories(nabbit-kernel-tests PRIVATE src/common src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
  target_link_libraries(nabbit-kernel-tests PRIVATE nabbit-pause nabbit-profiles -Wl,-Bstatic winpthread -Wl,-Bdynamic)
  add_executable(nabbit-pause-tests tests/game_pause_tests.c)
  target_include_directories(nabbit-pause-tests PRIVATE src/game)
  target_link_libraries(nabbit-pause-tests PRIVATE nabbit-pause)
  add_test(NAME game-pause COMMAND nabbit-pause-tests)
  set_tests_properties(game-pause PROPERTIES TIMEOUT 10)
  add_test(NAME game-kernel COMMAND nabbit-kernel-tests)
  set_tests_properties(game-kernel PROPERTIES TIMEOUT 10)
endif()

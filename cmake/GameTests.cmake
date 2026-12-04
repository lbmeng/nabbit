if(BUILD_TESTING)
  add_executable(nabbit-kernel-tests tests/game_kernel_tests.c src/game/applet.c src/game/services.c src/game/input.c
    "${GAME_BACKEND}/runtime/kernel.c"
    "${GAME_BACKEND}/runtime/ipc.c")
  target_sources(nabbit-kernel-tests PRIVATE src/game/runtime_${NABBIT_PLATFORM}.c)
  target_include_directories(nabbit-kernel-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
  target_link_libraries(nabbit-kernel-tests PRIVATE -Wl,-Bstatic winpthread -Wl,-Bdynamic)
  add_test(NAME game-kernel COMMAND nabbit-kernel-tests)
  set_tests_properties(game-kernel PROPERTIES TIMEOUT 10)
endif()

add_executable(nabbit-graphics-tests tests/game_graphics_tests.c "${GAME_BACKEND}/runtime/nvn/nvn_args.c")
target_include_directories(nabbit-graphics-tests PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}")
add_test(NAME game-graphics-abi COMMAND nabbit-graphics-tests)

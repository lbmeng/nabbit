set(NABBIT_HOST_SOURCES
  src/game/runner.c
  src/game/runner_${NABBIT_PLATFORM}.c
  src/game/runtime_${NABBIT_PLATFORM}.c
  src/game/digest_${NABBIT_PLATFORM}.c
  src/game/services.c
  "${GAME_BACKEND}/runtime/kernel.c"
  "${GAME_BACKEND}/runtime/ipc.c")

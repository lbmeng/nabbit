set(NABBIT_HOST_SOURCES
  src/game/runner.c
  src/game/runner_${NABBIT_PLATFORM}.c
  src/game/runtime_${NABBIT_PLATFORM}.c
  src/game/digest_${NABBIT_PLATFORM}.c
  src/game/log_${NABBIT_PLATFORM}.c
  src/game/active_profile.c
  src/game/language.c
  src/game/language_setting.c
  src/game/services.c
  src/game/mii.c
  src/game/applet.c
  src/game/filesystem.c
  src/game/image_mapping_${NABBIT_PLATFORM}.c
  src/game/save.c
  src/game/save_${NABBIT_PLATFORM}.c
  src/game/input.c
  "${GAME_BACKEND}/runtime/kernel.c"
  "${GAME_BACKEND}/runtime/ipc.c")

add_library(nabbit-pause STATIC src/game/pause.c)
target_include_directories(nabbit-pause PRIVATE src/game "${GAME_GENERATED}" "${GAME_BACKEND}/runtime")

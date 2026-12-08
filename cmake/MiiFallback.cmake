add_custom_command(OUTPUT "${GAME_GENERATED}/mii_fallback.h" "${GAME_GENERATED}/mii_fallback.bin"
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/generate_mii_fallback.py"
    --output "${GAME_GENERATED}/mii_fallback.bin" --header "${GAME_GENERATED}/mii_fallback.h"
  DEPENDS tools/generate_mii_fallback.py tools/pack_romfs.py VERBATIM)
add_custom_target(nabbit-mii-fallback DEPENDS "${GAME_GENERATED}/mii_fallback.h" "${GAME_GENERATED}/mii_fallback.bin")

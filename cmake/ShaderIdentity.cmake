# Hash only the renderer sources selected for this target
file(GLOB_RECURSE NABBIT_SHADER_INPUTS CONFIGURE_DEPENDS
  "${GAME_BACKEND}/runtime/nvn/*.h" "${CMAKE_SOURCE_DIR}/src/game/graphics/*.h")
foreach(source IN LISTS NABBIT_RENDERER_SOURCES)
  if(source MATCHES "/(graphics|nvn)/.*[.]c$")
    get_filename_component(input "${source}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
    list(APPEND NABBIT_SHADER_INPUTS "${input}")
  endif()
endforeach()
list(APPEND NABBIT_SHADER_INPUTS
  "${CMAKE_SOURCE_DIR}/cmake/GameGraphics.cmake"
  "${CMAKE_SOURCE_DIR}/cmake/${CMAKE_SYSTEM_NAME}Graphics.cmake"
  "${CMAKE_SOURCE_DIR}/cmake/GraphicsDependencies.cmake"
  "${CMAKE_SOURCE_DIR}/cmake/PortableGraphics.cmake"
  "${CMAKE_SOURCE_DIR}/cmake/ShaderIdentity.cmake"
  "${CMAKE_SOURCE_DIR}/src/game/rt.h"
  "${GAME_BACKEND}/runtime/config.h")
list(SORT NABBIT_SHADER_INPUTS)
set(NABBIT_SHADER_STAMP "${CMAKE_C_COMPILER_ID};${CMAKE_C_COMPILER_VERSION};${CMAKE_C_FLAGS};${CMAKE_C_FLAGS_RELEASE}\n")
string(APPEND NABBIT_SHADER_STAMP "graphics-sdk:${NABBIT_GRAPHICS_SDK_ID}\n")
foreach(input IN LISTS NABBIT_SHADER_INPUTS)
  file(SHA256 "${input}" digest)
  file(RELATIVE_PATH relative "${CMAKE_SOURCE_DIR}" "${input}")
  string(APPEND NABBIT_SHADER_STAMP "${relative}:${digest}\n")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${NABBIT_SHADER_INPUTS})
string(SHA256 NABBIT_SHADER_ID "${NABBIT_SHADER_STAMP}")

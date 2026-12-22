if(WIN32)
  include("${CMAKE_SOURCE_DIR}/cmake/WindowsGraphics.cmake")
  set(NABBIT_SDL SDL3::SDL3-static)
  set(NABBIT_UI_LIBRARIES shell32 gdi32)
else()
  include("${CMAKE_SOURCE_DIR}/cmake/LinuxGraphics.cmake")
endif()

add_library(nabbit-imgui STATIC
  third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
  third_party/imgui/backends/imgui_impl_vulkan.cpp)
target_include_directories(nabbit-imgui PUBLIC third_party/imgui PRIVATE "${NABBIT_VULKAN_INCLUDE_DIR}")
target_compile_definitions(nabbit-imgui PRIVATE IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS
  IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS)

set(NABBIT_BANNER_PATH "${CMAKE_SOURCE_DIR}/src/game/graphics/assets/game_settings_bg.png")
file(GLOB NABBIT_SETTINGS_BANNER CONFIGURE_DEPENDS "${NABBIT_BANNER_PATH}")
set(NABBIT_SETTINGS_ART "${CMAKE_CURRENT_BINARY_DIR}/settings_images.inc")
add_custom_command(OUTPUT "${NABBIT_SETTINGS_ART}"
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/embed_settings_art.py"
    "${NABBIT_SETTINGS_ART}" ${NABBIT_SETTINGS_BANNER}
  DEPENDS tools/embed_settings_art.py ${NABBIT_SETTINGS_BANNER}
    third_party/controllers/xbox-360.png.b64 third_party/controllers/xbox-one.png.b64
  VERBATIM)
add_library(nabbit-settings-panel STATIC src/game/graphics/settings_panel.cpp src/game/graphics/settings_art.cpp
  src/game/graphics/settings_images.cpp "${NABBIT_SETTINGS_ART}")
target_include_directories(nabbit-settings-panel PRIVATE third_party/noto "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(nabbit-settings-panel PRIVATE nabbit-imgui ${NABBIT_SDL})
add_dependencies(nabbit-settings-panel nabbit-graphics-dependencies)

set(NABBIT_DESKTOP_SOURCES
  src/game/graphics/window_controls.c
  src/game/graphics/settings_ui.c
  src/game/graphics/gamepad.c
  src/game/graphics/controls.c
  src/game/graphics/status_ui.c
  src/game/graphics/status_overlay_${NABBIT_PLATFORM}.c
  src/game/graphics/screenshot.c
  src/game/graphics/desktop_${NABBIT_PLATFORM}.c)

set(GAME_GRAPHICS_SOURCES)
foreach(name objects.c cmdbuf.c nvn_args.c tegra.c formats.c astc.c bcn.c maxwell/translate.c
    vulkan/device.c vulkan/exec.c vulkan/textures.c vulkan/builtin.c vulkan/shaders.c vulkan/spirv.c vulkan/vma.cpp)
  list(APPEND GAME_GRAPHICS_SOURCES "${GAME_BACKEND}/runtime/nvn/${name}")
endforeach()
add_library(nabbit-game-graphics OBJECT
  src/game/graphics/host.c
  src/game/graphics/cache.c
  ${NABBIT_DESKTOP_SOURCES}
  src/game/graphics/adapter.c
  src/game/graphics/catalog.c
  src/game/graphics/prepare.c
  src/game/graphics/report_sink_${NABBIT_PLATFORM}.c
  src/game/graphics/shader_wait.c
  src/game/graphics/display.c
  src/game/graphics/imgui_vulkan.cpp
  src/game/input_replay.c
  src/game/graphics/commands.c
  src/game/host_calls.c
  ${GAME_GRAPHICS_SOURCES})
target_include_directories(nabbit-game-graphics PRIVATE src/game "${GAME_BACKEND}/runtime" "${GAME_GENERATED}"
  "${NABBIT_VULKAN_INCLUDE_DIR}" "${NABBIT_SHADERC_INCLUDE}")
target_include_directories(nabbit-game-graphics SYSTEM PRIVATE "${GAME_BACKEND}/third_party/vk_mem_alloc")
if(WIN32)
  target_compile_definitions(nabbit-game-graphics PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
get_target_property(NABBIT_RENDERER_SOURCES nabbit-game-graphics SOURCES)
include("${CMAKE_SOURCE_DIR}/cmake/ShaderIdentity.cmake")
target_compile_definitions(nabbit-game-graphics PRIVATE "SHADER_ID=\"${NABBIT_SHADER_ID}\"")
target_compile_options(nabbit-game-graphics PRIVATE -O2 -fno-strict-aliasing -ffp-contract=off)
target_link_libraries(nabbit-game-graphics PRIVATE nabbit-identity nabbit-host-files nabbit-imgui
  ${NABBIT_SDL} ${NABBIT_UI_LIBRARIES} ${NABBIT_CRYPTO} nabbit-options)
add_dependencies(nabbit-game-graphics nabbit-graphics-dependencies)
if(TARGET nabbit-game)
  add_dependencies(nabbit-game nabbit-game-vulkan-import)
  target_sources(nabbit-game PRIVATE $<TARGET_OBJECTS:nabbit-game-graphics>)
  target_link_libraries(nabbit-game PRIVATE nabbit-settings-panel nabbit-imgui "$<LINK_ONLY:${NABBIT_SDL}>" "${SHADERC_LIBRARY}"
    "${GAME_VULKAN_IMPORT}" ${NABBIT_UI_LIBRARIES})
  set_property(TARGET nabbit-game PROPERTY LINKER_LANGUAGE CXX)
  if(NABBIT_GRAPHICS_LICENSES)
    add_custom_command(TARGET nabbit-game POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NABBIT_GRAPHICS_LICENSES}"
        "$<TARGET_FILE_DIR:nabbit-game>/licenses" VERBATIM)
  endif()
  add_custom_command(TARGET nabbit-game POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:nabbit-game>/licenses"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${CMAKE_SOURCE_DIR}/third_party/imgui/LICENSE.txt"
      "$<TARGET_FILE_DIR:nabbit-game>/licenses/DearImGui.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${CMAKE_SOURCE_DIR}/third_party/noto/LICENSE.txt"
      "$<TARGET_FILE_DIR:nabbit-game>/licenses/NotoSansCJK.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${CMAKE_SOURCE_DIR}/third_party/controllers/NOTICE.txt"
      "$<TARGET_FILE_DIR:nabbit-game>/licenses/ControllerPhotos.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${GAME_BACKEND}/third_party/vk_mem_alloc/LICENSE.txt"
      "$<TARGET_FILE_DIR:nabbit-game>/licenses/VulkanMemoryAllocator.txt" VERBATIM)
endif()

if(BUILD_TESTING)
  include("${CMAKE_CURRENT_LIST_DIR}/GameGraphicsTests.cmake")
endif()

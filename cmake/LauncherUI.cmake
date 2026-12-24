include(cmake/ImGui.cmake)
add_library(nabbit-imgui-sdl STATIC
  third_party/imgui/misc/cpp/imgui_stdlib.cpp
  third_party/imgui/backends/imgui_impl_sdl3.cpp
  third_party/imgui/backends/imgui_impl_sdlrenderer3.cpp)
target_link_libraries(nabbit-imgui-sdl PUBLIC nabbit-imgui-core ${NABBIT_SDL})
if(TARGET nabbit-graphics-dependencies)
  add_dependencies(nabbit-imgui-sdl nabbit-graphics-dependencies)
endif()

add_library(nabbit-launcher-ui STATIC
  src/launcher/view.cpp src/launcher/dialogs.cpp src/launcher/desktop.cpp)
target_include_directories(nabbit-launcher-ui SYSTEM PRIVATE third_party/noto)
target_link_libraries(nabbit-launcher-ui PUBLIC nabbit-identity nabbit-launcher-core nabbit-imgui-sdl)

if(BUILD_TESTING)
  add_executable(nabbit-launcher-ui-tests tests/launcher_ui_tests.cpp)
  target_link_libraries(nabbit-launcher-ui-tests PRIVATE nabbit-launcher-ui nabbit-icon)
  add_dependencies(nabbit-launcher-ui-tests nabbit-launcher-fixture)
  if(WIN32)
    target_link_options(nabbit-launcher-ui-tests PRIVATE -static)
  endif()
  add_test(NAME launcher-profile-ui COMMAND nabbit-launcher-ui-tests)
  add_test(NAME launcher-profile-ui-zh COMMAND nabbit-launcher-ui-tests zh-Hant)
  set_tests_properties(launcher-profile-ui launcher-profile-ui-zh PROPERTIES TIMEOUT 60)
  if(NOT WIN32 AND NOT DEFINED ENV{DISPLAY} AND NOT DEFINED ENV{WAYLAND_DISPLAY})
    set_tests_properties(launcher-profile-ui launcher-profile-ui-zh PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy")
  endif()
endif()

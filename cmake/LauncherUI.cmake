include(cmake/ImGui.cmake)
add_library(nabbit-imgui-sdl STATIC
  third_party/imgui/misc/cpp/imgui_stdlib.cpp
  third_party/imgui/backends/imgui_impl_sdl3.cpp
  third_party/imgui/backends/imgui_impl_sdlrenderer3.cpp)
target_link_libraries(nabbit-imgui-sdl PUBLIC nabbit-imgui-core ${NABBIT_SDL})
if(TARGET nabbit-graphics-dependencies)
  add_dependencies(nabbit-imgui-sdl nabbit-graphics-dependencies)
endif()

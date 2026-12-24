include_guard(GLOBAL)

add_library(nabbit-imgui-core STATIC
  third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp)
target_include_directories(nabbit-imgui-core PUBLIC third_party/imgui)
target_compile_definitions(nabbit-imgui-core PUBLIC IMGUI_USE_WCHAR32
  PRIVATE IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS)

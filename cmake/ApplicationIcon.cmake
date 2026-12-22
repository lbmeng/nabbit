set(NABBIT_APP_ICON "${CMAKE_SOURCE_DIR}/src/common/assets/nabbit.ico")

if(WIN32)
  # Compile RC separately so the resource compiler sees no game compiler flags
  enable_language(RC)
  add_library(nabbit-icon OBJECT src/common/assets/nabbit.rc)
  target_include_directories(nabbit-icon PRIVATE src/common/assets)
  set_source_files_properties(src/common/assets/nabbit.rc PROPERTIES OBJECT_DEPENDS "${NABBIT_APP_ICON}")
else()
  set(icon_source "${CMAKE_CURRENT_BINARY_DIR}/nabbit_icon.c")
  add_custom_command(OUTPUT "${icon_source}"
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/nabbit_tools/icon.py"
      "${NABBIT_APP_ICON}" "${icon_source}"
    DEPENDS tools/nabbit_tools/icon.py "${NABBIT_APP_ICON}"
    VERBATIM)
  add_library(nabbit-icon OBJECT "${icon_source}")
  target_include_directories(nabbit-icon PUBLIC src/common)
endif()

set(NABBIT_APP_ICON "${CMAKE_SOURCE_DIR}/src/common/assets/nabbit.ico")

# Compile RC separately so the resource compiler sees no game compiler flags
enable_language(RC)
add_library(nabbit-icon OBJECT src/common/assets/nabbit.rc)
target_include_directories(nabbit-icon PRIVATE src/common/assets)
set_source_files_properties(src/common/assets/nabbit.rc PROPERTIES OBJECT_DEPENDS "${NABBIT_APP_ICON}")

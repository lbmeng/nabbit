add_custom_target(nabbit-game-vulkan-import)
if(NABBIT_GRAPHICS_SDK)
  include("${CMAKE_SOURCE_DIR}/cmake/PortableGraphics.cmake")
  set(NABBIT_SDK_INCLUDE "${NABBIT_GRAPHICS_SDK}/include")
  set(NABBIT_SDK_LIB "${NABBIT_GRAPHICS_SDK}/lib")
  add_library(nabbit-linux-sdl INTERFACE)
  target_include_directories(nabbit-linux-sdl SYSTEM INTERFACE "${NABBIT_SDK_INCLUDE}")
  target_link_libraries(nabbit-linux-sdl INTERFACE "${NABBIT_SDK_LIB}/libSDL3.so.0")
  add_library(nabbit-linux-ui INTERFACE)
  target_include_directories(nabbit-linux-ui SYSTEM INTERFACE
    "${NABBIT_SDK_INCLUDE}/pango-1.0" "${NABBIT_SDK_INCLUDE}/glib-2.0" "${NABBIT_SDK_INCLUDE}/cairo" "${NABBIT_SDK_INCLUDE}/harfbuzz")
  target_link_libraries(nabbit-linux-ui INTERFACE
    "${NABBIT_SDK_LIB}/libpangocairo-1.0.so.0" "${NABBIT_SDK_LIB}/libpango-1.0.so.0" "${NABBIT_SDK_LIB}/libcairo.so.2"
    "${NABBIT_SDK_LIB}/libharfbuzz.so.0" "${NABBIT_SDK_LIB}/libgobject-2.0.so.0" "${NABBIT_SDK_LIB}/libglib-2.0.so.0")
  set(NABBIT_SDL nabbit-linux-sdl)
  set(NABBIT_UI_LIBRARIES nabbit-linux-ui)
  set(SHADERC_LIBRARY "${NABBIT_SDK_LIB}/libshaderc.so.1")
  set(GAME_VULKAN_IMPORT "${NABBIT_SDK_LIB}/libvulkan.so.1")
  if(TARGET nabbit-game)
    # A published release can outlive the launcher. Use the system Vulkan
    # loader and keep SDL and the shader compiler next to the executable.
    set_target_properties(nabbit-game PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/lib")
    add_custom_command(TARGET nabbit-game POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:nabbit-game>/lib"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${NABBIT_SDK_LIB}/libSDL3.so.0" "${SHADERC_LIBRARY}"
        "$<TARGET_FILE_DIR:nabbit-game>/lib" VERBATIM)
  endif()
  return()
endif()

find_package(SDL3 3.2 CONFIG REQUIRED COMPONENTS SDL3-shared)
find_package(Vulkan REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SHADERC REQUIRED IMPORTED_TARGET shaderc)
pkg_check_modules(PANGOCAIRO REQUIRED IMPORTED_TARGET pangocairo)
set(NABBIT_SDL SDL3::SDL3-shared)
set(NABBIT_UI_LIBRARIES PkgConfig::PANGOCAIRO)
set(NABBIT_VULKAN_INCLUDE_DIR "${Vulkan_INCLUDE_DIRS}")
set(NABBIT_SHADERC_INCLUDE "${SHADERC_INCLUDE_DIRS}")
set(SHADERC_LIBRARY PkgConfig::SHADERC)
set(GAME_VULKAN_IMPORT Vulkan::Vulkan)
set(NABBIT_GRAPHICS_SDK_ID "linux:${SDL3_VERSION}:${SHADERC_VERSION}:${Vulkan_VERSION}")
add_custom_target(nabbit-graphics-dependencies)

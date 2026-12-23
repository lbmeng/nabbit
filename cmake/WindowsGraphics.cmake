option(NABBIT_FETCH_VULKAN_HEADERS "Download pinned Khronos headers into the build tree" OFF)
set(NABBIT_GRAPHICS_SDK "" CACHE PATH "Verified relocatable Windows graphics SDK")
if(NABBIT_GRAPHICS_SDK)
  include("${CMAKE_SOURCE_DIR}/cmake/PortableGraphics.cmake")
  set(SDL3_DIR "${NABBIT_GRAPHICS_SDK}/lib/cmake/SDL3")
  find_package(SDL3 CONFIG REQUIRED PATHS "${NABBIT_GRAPHICS_SDK}/lib/cmake/SDL3" NO_DEFAULT_PATH)
  set(SHADERC_LIBRARY "${NABBIT_GRAPHICS_SDK}/lib/libshaderc_combined.a")
else()
  include("${CMAKE_SOURCE_DIR}/cmake/VulkanHeaders.cmake")
  set(NABBIT_GRAPHICS_DEPS_DIR "${CMAKE_BINARY_DIR}/graphics-deps" CACHE PATH "Graphics dependency build directory")
  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_SOURCE_DIR}/cmake/graphics"
    -B "${NABBIT_GRAPHICS_DEPS_DIR}" -G Ninja
    "-DCMAKE_BUILD_TYPE=Release" "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
    "-DLLVM_MINGW_ROOT=${LLVM_MINGW_ROOT}" "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
    "-DPython3_EXECUTABLE=${Python3_EXECUTABLE}"
    OUTPUT_FILE "${CMAKE_BINARY_DIR}/graphics-configure.log"
    ERROR_FILE "${CMAKE_BINARY_DIR}/graphics-configure-errors.log"
    COMMAND_ERROR_IS_FATAL ANY)
  include("${NABBIT_GRAPHICS_DEPS_DIR}/GraphicsPaths.cmake")
  set(SDL3_DIR "${NABBIT_GRAPHICS_DEPS_DIR}/sdl")
  find_package(SDL3 CONFIG REQUIRED PATHS "${NABBIT_GRAPHICS_DEPS_DIR}/sdl" NO_DEFAULT_PATH)
  set(SHADERC_LIBRARY "${NABBIT_GRAPHICS_DEPS_DIR}/shaderc/libshaderc/libshaderc_combined.a")
  add_custom_command(OUTPUT "${SHADERC_LIBRARY}" "${NABBIT_GRAPHICS_DEPS_DIR}/sdl/libSDL3.a"
    COMMAND "${CMAKE_COMMAND}" --build "${NABBIT_GRAPHICS_DEPS_DIR}"
      --target SDL3-static shaderc_combined --parallel 6
    VERBATIM)
  add_custom_target(nabbit-graphics-dependencies
    DEPENDS "${SHADERC_LIBRARY}" "${NABBIT_GRAPHICS_DEPS_DIR}/sdl/libSDL3.a")
  set(NABBIT_GRAPHICS_LICENSES "${NABBIT_GRAPHICS_DEPS_DIR}/licenses")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  cmake/GraphicsDependencies.cmake
  cmake/SDLSource.cmake
  cmake/graphics/CMakeLists.txt)
set(NABBIT_VULKAN_LOADER "$ENV{WINDIR}/System32/vulkan-1.dll" CACHE FILEPATH "Windows Vulkan loader for native GPU tests")
if(EXISTS "${NABBIT_VULKAN_LOADER}")
  set(GAME_VULKAN_IMPORT "${CMAKE_BINARY_DIR}/libvulkan-1.a")
  add_custom_command(OUTPUT "${GAME_VULKAN_IMPORT}"
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tools/vulkan_import_library.py"
      --loader "${NABBIT_VULKAN_LOADER}"
      --readobj "${LLVM_MINGW_ROOT}/bin/llvm-readobj${LLVM_MINGW_HOST_SUFFIX}"
      --dlltool "${LLVM_MINGW_ROOT}/bin/llvm-dlltool${LLVM_MINGW_HOST_SUFFIX}" --output "${GAME_VULKAN_IMPORT}"
    DEPENDS tools/vulkan_import_library.py VERBATIM)
  add_custom_target(nabbit-game-vulkan-import DEPENDS "${GAME_VULKAN_IMPORT}")
elseif(TARGET nabbit-game)
  message(FATAL_ERROR "Install a Vulkan driver or set NABBIT_VULKAN_LOADER")
endif()

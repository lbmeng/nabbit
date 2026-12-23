include("${CMAKE_CURRENT_LIST_DIR}/SDLSource.cmake")

graphics_source(nabbit_shaderc
  https://codeload.github.com/google/shaderc/tar.gz/refs/tags/v2026.4
  f06ce5bcca94e5df7f34e115743597d0ad2e13c5fe9213c67dc8c76031241947)
graphics_source(nabbit_glslang
  https://codeload.github.com/KhronosGroup/glslang/tar.gz/refs/tags/16.6.0
  9c09b901149c729df745057dafa815278aaa101b84d2b6e14f16a42de52f97f2)
graphics_source(nabbit_spirv_tools
  https://codeload.github.com/KhronosGroup/SPIRV-Tools/tar.gz/refs/tags/vulkan-sdk-1.4.363.0
  e6c83a215538fbfd265ccf398d3877985055df1273dbed73912bd05307664688)
graphics_source(nabbit_spirv_headers
  https://codeload.github.com/KhronosGroup/SPIRV-Headers/tar.gz/refs/tags/vulkan-sdk-1.4.363.0
  5b3a0d099f5c7649e29c0938476c462e71d66ad89a0bde42fa1ba3eb476956c9)
set(SHADERC_GLSLANG_DIR "${nabbit_glslang_SOURCE_DIR}" CACHE STRING "" FORCE)
set(SHADERC_SPIRV_TOOLS_DIR "${nabbit_spirv_tools_SOURCE_DIR}" CACHE STRING "" FORCE)
set(SHADERC_SPIRV_HEADERS_DIR "${nabbit_spirv_headers_SOURCE_DIR}" CACHE STRING "" FORCE)
set(SHADERC_SKIP_TESTS ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_EXAMPLES ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_COPYRIGHT_CHECK ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_INSTALL OFF CACHE BOOL "" FORCE)
set(SPIRV_SKIP_EXECUTABLES ON CACHE BOOL "" FORCE)
set(SPIRV_SKIP_TESTS ON CACHE BOOL "" FORCE)
set(SPIRV_WERROR OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${nabbit_shaderc_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/shaderc" EXCLUDE_FROM_ALL)

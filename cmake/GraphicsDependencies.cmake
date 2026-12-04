include(FetchContent)

function(graphics_source name url hash)
  FetchContent_Declare(${name} URL "${url}" URL_HASH "SHA256=${hash}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE SOURCE_SUBDIR nabbit-source-only)
  FetchContent_MakeAvailable(${name})
  set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

graphics_source(nabbit_sdl
  https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
  9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${nabbit_sdl_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/sdl" EXCLUDE_FROM_ALL)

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

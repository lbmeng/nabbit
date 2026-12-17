cmake_minimum_required(VERSION 3.25)
project(nabbit-ci-vulkan LANGUAGES C)
set(NABBIT_FETCH_VULKAN_HEADERS ON)
include("../../cmake/VulkanHeaders.cmake")
set(USE_GAS ON CACHE BOOL "Use the LLVM integrated assembler")
FetchContent_Declare(vulkan_loader
  URL https://codeload.github.com/KhronosGroup/Vulkan-Loader/tar.gz/refs/tags/v1.3.290
  URL_HASH SHA256=a1f0d80c4ee448d4fa37d1d4a4c4cf1d6d0f5873d3ca6dffe2a9498e6e654142
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(vulkan_loader)
set_target_properties(vulkan PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(NABBIT_FETCH_VULKAN_HEADERS)
  include(FetchContent)
  set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
  set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(nabbit_vulkan_headers
    URL https://codeload.github.com/KhronosGroup/Vulkan-Headers/tar.gz/b379292b2ab6df5771ba9870d53cf8b2c9295daf
    URL_HASH SHA256=2ad177c0e468ac2eb3db9b5be6b8a18a6730d339378ac670e5fbda3503ac7d64
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(nabbit_vulkan_headers)
  set(NABBIT_VULKAN_INCLUDE_DIR "${nabbit_vulkan_headers_SOURCE_DIR}/include")
else()
  find_path(NABBIT_VULKAN_INCLUDE_DIR vulkan/vulkan.h
    HINTS "$ENV{VULKAN_SDK}/Include" "$ENV{VULKAN_SDK}/include"
    NO_CMAKE_FIND_ROOT_PATH)
endif()

if(NOT EXISTS "${NABBIT_VULKAN_INCLUDE_DIR}/vulkan/vulkan.h")
  message(FATAL_ERROR
    "Vulkan headers not found. Set NABBIT_VULKAN_INCLUDE_DIR, install Vulkan SDK, "
    "or opt into NABBIT_FETCH_VULKAN_HEADERS=ON")
endif()

option(NABBIT_STANDALONE_LAUNCHER "Link launcher dependencies for single-file distribution" OFF)
if(NABBIT_STANDALONE_LAUNCHER AND NOT WIN32)
  if(NABBIT_SDL OR NABBIT_CRYPTO)
    message(FATAL_ERROR "Use a separate -DBUILD_TESTING=OFF launcher build without the game or runtime tests")
  endif()
  set(OPENSSL_USE_STATIC_LIBS TRUE)
  find_path(NABBIT_CURL_HEADERS curl/curl.h REQUIRED)
  include(cmake/SDLSource.cmake)
  set(NABBIT_SDL SDL3::SDL3-static)
endif()

# Runtime builds already supply SDL, including the offline SDK case
if(NOT NABBIT_SDL)
  if(WIN32)
    if(NABBIT_GRAPHICS_SDK)
      find_package(SDL3 CONFIG REQUIRED PATHS "${NABBIT_GRAPHICS_SDK}/lib/cmake/SDL3" NO_DEFAULT_PATH)
    else()
      include(cmake/SDLSource.cmake)
    endif()
    set(NABBIT_SDL SDL3::SDL3-static)
  else()
    find_package(SDL3 3.4 CONFIG REQUIRED COMPONENTS SDL3-shared)
    set(NABBIT_SDL SDL3::SDL3-shared)
  endif()
endif()

add_library(nabbit-zip STATIC
  third_party/miniz/miniz.c third_party/miniz/miniz_tdef.c
  third_party/miniz/miniz_tinfl.c third_party/miniz/miniz_zip.c)
# Upstream generates an empty export annotation for static builds
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/miniz/miniz_export.h" CONTENT "#pragma once\n#define MINIZ_EXPORT\n")
target_include_directories(nabbit-zip SYSTEM PUBLIC third_party/miniz "${CMAKE_CURRENT_BINARY_DIR}/miniz")
target_compile_definitions(nabbit-zip PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

add_library(nabbit-launcher-core STATIC
  src/launcher/archive.cpp
  src/launcher/cache.cpp
  src/launcher/diagnostics.cpp
  src/launcher/controller.cpp
  src/launcher/download.cpp
  src/launcher/download_${NABBIT_PLATFORM}.cpp
  src/launcher/files.cpp
  src/launcher/headless.cpp
  src/launcher/messages.cpp
  src/launcher/payload.cpp
  src/launcher/preparation.cpp
  src/launcher/releases.cpp
  src/launcher/saves.cpp
  src/launcher/process.cpp
  src/launcher/process_${NABBIT_PLATFORM}.cpp)
target_include_directories(nabbit-launcher-core PUBLIC src/launcher)
if(NABBIT_CURL_HEADERS)
  target_include_directories(nabbit-launcher-core PRIVATE "${NABBIT_CURL_HEADERS}")
endif()
target_include_directories(nabbit-launcher-core SYSTEM PUBLIC third_party/json/single_include)
target_link_libraries(nabbit-launcher-core PUBLIC nabbit-profiles ${NABBIT_SDL} PRIVATE nabbit-zip)
if(TARGET nabbit-graphics-dependencies)
  add_dependencies(nabbit-launcher-core nabbit-graphics-dependencies)
endif()
if(WIN32)
  target_compile_definitions(nabbit-launcher-core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(nabbit-launcher-core PRIVATE bcrypt shell32 advapi32 winhttp)
elseif(NABBIT_CRYPTO)
  target_link_libraries(nabbit-launcher-core PRIVATE ${NABBIT_CRYPTO} Threads::Threads)
else()
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
  target_link_libraries(nabbit-launcher-core PRIVATE OpenSSL::Crypto Threads::Threads)
endif()

if(BUILD_TESTING)
  function(launcher_test name source)
    add_executable(nabbit-launcher-${name}-tests tests/${source}.cpp)
    target_link_libraries(nabbit-launcher-${name}-tests PRIVATE nabbit-launcher-core)
    if(WIN32)
      target_link_options(nabbit-launcher-${name}-tests PRIVATE -static)
    endif()
    add_test(NAME launcher-${name} COMMAND nabbit-launcher-${name}-tests)
    set_tests_properties(launcher-${name} PROPERTIES TIMEOUT 60)
  endfunction()
  add_executable(nabbit-storage-driver tests/launcher_storage.cpp)
  target_link_libraries(nabbit-storage-driver PRIVATE nabbit-launcher-core)
  if(WIN32)
    target_link_options(nabbit-storage-driver PRIVATE -static)
  endif()
  add_executable(nabbit-launcher-fixture tests/launcher_fixture.cpp)
  target_link_libraries(nabbit-launcher-fixture PRIVATE nabbit-launcher-core)
  if(WIN32)
    target_link_options(nabbit-launcher-fixture PRIVATE -static)
  endif()
  launcher_test(release launcher_release_tests)
  add_dependencies(nabbit-launcher-release-tests nabbit-launcher-fixture)
  launcher_test(preparation launcher_preparation_tests)
  add_dependencies(nabbit-launcher-preparation-tests nabbit-launcher-fixture)
  launcher_test(controller launcher_controller_tests)
  add_dependencies(nabbit-launcher-controller-tests nabbit-launcher-fixture)
  launcher_test(core launcher_tests)
  launcher_test(download launcher_download_tests)
  launcher_test(cache launcher_cache_tests)
  launcher_test(process launcher_process_tests)
endif()

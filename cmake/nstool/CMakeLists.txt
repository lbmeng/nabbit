cmake_minimum_required(VERSION 3.24)
project(Nabbit_nstool LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)

function(fetch_source name repository revision digest)
  FetchContent_Declare(${name}
    URL "https://codeload.github.com/jakcron/${repository}/tar.gz/${revision}"
    URL_HASH "SHA256=${digest}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR nabbit_no_subproject)
  FetchContent_MakeAvailable(${name})
  set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

fetch_source(nstool_src nstool e89ea84bd70c11b67ebec9153fb4a446f18a9d3d
  23fa1f912c5ba4f09f346b472bc15672ebcfbc22f6e43a35224e5ac597f2e116)
fetch_source(fmt libfmt b03b081e026ceb1226b45de926babe629d6c0688
  462ead0a73a03363ffa7b05f7ea432f17cd387cf2c72709242512557fd26501e)
fetch_source(lz4 liblz4 561775a11e00cbd21a45031c64068cb5e1242608
  45da125e7cdf96dfe991e991cf9e03ffc29c96788ec0b30e3f3463c58cc36d5d)
fetch_source(mbedtls libmbedtls 74346376dd035e9fbc161cdb80afc646b72fde86
  8a10749000cf53a80069fbe2a333f8403f245d412fb86ca9326d5087d0bcb87d)
fetch_source(toolchain libtoolchain 578d170f5b294e4a9feb3cc2d504896e846f204e
  1ae9e1528612beadb54ca79711b035913ec14b806ae0f0a96062c63252c5889e)

get_filename_component(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(pietendo_SOURCE_DIR "${PROJECT_ROOT}/third_party/libpietendo")

foreach(dependency fmt lz4 mbedtls pietendo toolchain)
  include_directories(SYSTEM "${${dependency}_SOURCE_DIR}/include")
  file(GLOB_RECURSE DEPENDENCY_SOURCES "${${dependency}_SOURCE_DIR}/src/*.c"
    "${${dependency}_SOURCE_DIR}/src/*.cc" "${${dependency}_SOURCE_DIR}/src/*.cpp")
  add_library(${dependency} STATIC ${DEPENDENCY_SOURCES})
endforeach()
file(GLOB NSTOOL_SOURCES "${nstool_src_SOURCE_DIR}/src/*.cpp")
add_executable(nstool ${NSTOOL_SOURCES})
target_link_libraries(nstool PRIVATE pietendo toolchain fmt lz4 mbedtls)
if(MINGW)
  target_link_options(nstool PRIVATE -static -municode)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(nstool-empty-bktr "${PROJECT_ROOT}/tests/nstool_empty_bktr.cpp")
  target_link_libraries(nstool-empty-bktr PRIVATE pietendo toolchain fmt mbedtls)
  if(MINGW)
    target_link_options(nstool-empty-bktr PRIVATE -static)
  endif()
  add_test(NAME nstool-empty-bktr COMMAND nstool-empty-bktr)
  set_tests_properties(nstool-empty-bktr PROPERTIES TIMEOUT 10)
endif()

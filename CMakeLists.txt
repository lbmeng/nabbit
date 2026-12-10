cmake_minimum_required(VERSION 3.24)
project(Nabbit VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(NABBIT_NSTOOL_EXECUTABLE "" CACHE FILEPATH "NSTool 1.9.2 for optional encrypted import tests")
set(NABBIT_GAME_DIR "" CACHE PATH "Explicit decrypted game folder for the experimental static runner")

if(NOT NABBIT_GAME_DIR)
  add_library(nabbit-arm-helpers STATIC
    third_party/mhgu/runtime/neon.c third_party/mhgu/runtime/simd_int.c)
  target_include_directories(nabbit-arm-helpers PRIVATE third_party/mhgu/runtime)
endif()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

string(TOLOWER "${CMAKE_SYSTEM_NAME}" NABBIT_PLATFORM)

include(CTest)
include(cmake/GameAudio.cmake)
if(BUILD_TESTING)
  add_executable(nabbit-rbit-tests tests/arm_rbit_tests.c)
  target_include_directories(nabbit-rbit-tests PRIVATE third_party/mhgu/runtime)
  add_test(NAME arm-rbit COMMAND nabbit-rbit-tests)
  add_test(NAME windows-asan-runtime COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_windows_asan.py" "${CMAKE_COMMAND}")
  add_test(NAME shader-identity COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_shader_identity.py" "${CMAKE_COMMAND}" "${CMAKE_GENERATOR}")
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/test-tmp")
  file(CHMOD "${CMAKE_BINARY_DIR}/test-tmp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  add_test(NAME nso-inspection COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_nso.py")
  add_test(NAME elf32-inspection COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_elf32.py")
  add_test(NAME game-relocations COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_game_relocations.py")
  add_test(NAME romfs-packing COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_pack_romfs.py")
  add_test(NAME mii-fallback COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_mii_fallback.py")
  add_test(NAME package-reading COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_package.py")
  add_test(NAME content-selection COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_content_meta.py")
  add_test(NAME nstool-adapter COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_nstool.py")
  add_test(NAME game-import COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_importer.py")
  add_test(NAME backend-download COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_fetch_nstool.py")
  add_test(NAME preparation-process COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_prepare_process.py")
  add_test(NAME preparation-state COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_preparation.py")
  add_test(NAME game-preparation COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_prepare_game.py")
  add_test(NAME resource-archives COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_archive.py")
  add_test(NAME shader-resources COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_shader_resources.py")
  set_tests_properties(nso-inspection elf32-inspection game-relocations romfs-packing mii-fallback package-reading content-selection nstool-adapter game-import backend-download preparation-process preparation-state game-preparation resource-archives shader-resources PROPERTIES TIMEOUT 30
    ENVIRONMENT "PYTHONPATH=${CMAKE_SOURCE_DIR}/tools;TMPDIR=${CMAKE_BINARY_DIR}/test-tmp;TEMP=${CMAKE_BINARY_DIR}/test-tmp;TMP=${CMAKE_BINARY_DIR}/test-tmp;PYTHONDONTWRITEBYTECODE=1")
  if(NABBIT_NSTOOL_EXECUTABLE)
    set_property(TEST romfs-packing mii-fallback APPEND PROPERTY ENVIRONMENT "NABBIT_TEST_NSTOOL=${NABBIT_NSTOOL_EXECUTABLE}")
    if(NOT EXISTS "${NABBIT_NSTOOL_EXECUTABLE}")
      message(FATAL_ERROR "NABBIT_NSTOOL_EXECUTABLE does not exist")
    endif()
    execute_process(COMMAND "${Python3_EXECUTABLE}" -B -c "import cryptography"
      RESULT_VARIABLE IMPORT_CRYPTO_RESULT OUTPUT_QUIET ERROR_QUIET)
    if(NOT IMPORT_CRYPTO_RESULT EQUAL 0)
      message(FATAL_ERROR "Encrypted import tests require Python cryptography (tested with 46.0.5)")
    endif()
    add_test(NAME encrypted-game-import COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_encrypted_import.py")
    add_test(NAME system-data-import COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/tests/test_system_data.py")
    set_tests_properties(encrypted-game-import system-data-import PROPERTIES TIMEOUT 120 LABELS integration
      ENVIRONMENT "PYTHONPATH=${CMAKE_SOURCE_DIR}/tools;TMPDIR=${CMAKE_BINARY_DIR}/test-tmp;TEMP=${CMAKE_BINARY_DIR}/test-tmp;TMP=${CMAKE_BINARY_DIR}/test-tmp;PYTHONDONTWRITEBYTECODE=1;NABBIT_TEST_NSTOOL=${NABBIT_NSTOOL_EXECUTABLE}")
  endif()
endif()

if(WIN32)
  include(cmake/HostFiles.cmake)
  include(cmake/HostSettings.cmake)
endif()

if(NABBIT_GAME_DIR)
  include(cmake/GameRecompiler.cmake)
endif()

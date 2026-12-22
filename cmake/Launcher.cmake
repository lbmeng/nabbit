add_library(nabbit-config SHARED src/launcher/settings_api.c)
target_link_libraries(nabbit-config PRIVATE nabbit-profiles)
set_target_properties(nabbit-config PROPERTIES PREFIX "" C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(WIN32)
  target_link_options(nabbit-config PRIVATE -static)

  add_executable(nabbit-launcher WIN32 src/launcher/bootstrap_windows.c)
  target_link_libraries(nabbit-launcher PRIVATE nabbit-icon)
  target_compile_definitions(nabbit-launcher PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_options(nabbit-launcher PRIVATE -static)
else()
  target_link_options(nabbit-config PRIVATE "LINKER:--exclude-libs,ALL")
  add_executable(nabbit-launcher src/launcher/bootstrap_linux.c)
endif()
set_target_properties(nabbit-launcher PROPERTIES OUTPUT_NAME "NabbitLauncher" C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(nabbit-launcher PRIVATE src/common)
add_dependencies(nabbit-launcher nabbit-config)

if(BUILD_TESTING)
  add_test(NAME launcher-bootstrap COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_${NABBIT_PLATFORM}_launcher_bootstrap.py" "$<TARGET_FILE:nabbit-launcher>")
  set_tests_properties(launcher-bootstrap PROPERTIES TIMEOUT 90)

  if(WIN32 AND LLVM_MINGW_ROOT)
    set(config_inspector "${LLVM_MINGW_ROOT}/bin/llvm-readobj${LLVM_MINGW_HOST_SUFFIX}")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(config_inspector "${CMAKE_NM}")
  endif()
  if(config_inspector)
    add_test(NAME launcher-config-exports COMMAND "${Python3_EXECUTABLE}" -B
      "${CMAKE_SOURCE_DIR}/tests/test_config_exports.py" "${CMAKE_SYSTEM_NAME}"
      "${config_inspector}" "$<TARGET_FILE:nabbit-config>")
  endif()
  add_test(NAME host-profiles COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_profiles.py" "$<TARGET_FILE:nabbit-config>")
  set_tests_properties(host-profiles PROPERTIES TIMEOUT 20)
  if(NOT WIN32)
    execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import tkinter"
      RESULT_VARIABLE NABBIT_NO_TK ERROR_QUIET)
  endif()
  if(WIN32 OR (NOT NABBIT_NO_TK AND (DEFINED ENV{DISPLAY} OR NABBIT_RUNTIME_TESTS)))
    add_test(NAME launcher-profile-ui COMMAND "${Python3_EXECUTABLE}" -B
      "${CMAKE_SOURCE_DIR}/tests/test_profile_ui.py" "$<TARGET_FILE:nabbit-config>")
    set_tests_properties(launcher-profile-ui PROPERTIES TIMEOUT 25)
  endif()
  set_property(TEST launcher-workflow APPEND PROPERTY ENVIRONMENT
    "NABBIT_TEST_CONFIG=$<TARGET_FILE:nabbit-config>")
endif()

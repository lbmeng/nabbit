add_library(nabbit-config SHARED src/launcher/settings_api.c)
target_link_libraries(nabbit-config PRIVATE nabbit-profiles)
set_target_properties(nabbit-config PROPERTIES PREFIX "" C_STANDARD 11 C_STANDARD_REQUIRED ON)
add_executable(nabbit-launcher WIN32 src/launcher/main.cpp)
set_target_properties(nabbit-launcher PROPERTIES OUTPUT_NAME "NabbitLauncher")
target_link_libraries(nabbit-launcher PRIVATE nabbit-launcher-ui nabbit-icon)
add_dependencies(nabbit-launcher nabbit-config)
if(WIN32)
  target_link_options(nabbit-config PRIVATE -static)
  target_link_options(nabbit-launcher PRIVATE -static)
else()
  target_link_options(nabbit-config PRIVATE "LINKER:--exclude-libs,ALL")
endif()

if(BUILD_TESTING)
  add_test(NAME launcher-cache-upgrade COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_launcher_cache_upgrade.py" "$<TARGET_FILE:nabbit-launcher>")
  set_tests_properties(launcher-cache-upgrade PROPERTIES TIMEOUT 120)
  add_test(NAME launcher-bootstrap COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_launcher_bootstrap.py" "$<TARGET_FILE:nabbit-launcher>"
    "$<TARGET_FILE:nabbit-launcher-fixture>")
  set_tests_properties(launcher-bootstrap PROPERTIES TIMEOUT 90)
  add_test(NAME launcher-headless COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_launcher_headless.py" "$<TARGET_FILE:nabbit-launcher>"
    "$<TARGET_FILE:nabbit-launcher-fixture>")
  set_tests_properties(launcher-headless PROPERTIES TIMEOUT 120)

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
endif()

add_library(nabbit-settings STATIC src/common/settings.c)
target_include_directories(nabbit-settings PUBLIC src/common)
target_compile_features(nabbit-settings PRIVATE c_std_11)
target_link_libraries(nabbit-settings PUBLIC nabbit-host-files)
target_compile_definitions(nabbit-settings PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_library(nabbit-options STATIC src/common/options.c)
target_link_libraries(nabbit-options PUBLIC nabbit-settings)
target_compile_features(nabbit-options PRIVATE c_std_11)
target_compile_definitions(nabbit-options PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_library(nabbit-profiles STATIC src/common/profiles.c)
target_link_libraries(nabbit-profiles PUBLIC nabbit-settings bcrypt)
target_compile_features(nabbit-profiles PRIVATE c_std_11)

if(BUILD_TESTING)
  add_executable(nabbit-settings-tests tests/host_settings_tests.c)
  target_link_libraries(nabbit-settings-tests PRIVATE nabbit-settings)
  add_test(NAME host-settings COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_host_settings.py" "$<TARGET_FILE:nabbit-settings-tests>")
  set_tests_properties(host-settings PROPERTIES TIMEOUT 30)
  add_executable(nabbit-options-tests tests/host_options_tests.c)
  target_link_libraries(nabbit-options-tests PRIVATE nabbit-options)
  add_test(NAME host-options COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_host_options.py" "$<TARGET_FILE:nabbit-options-tests>")
  set_tests_properties(host-options PROPERTIES TIMEOUT 25)
endif()

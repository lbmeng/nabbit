add_library(nabbit-config SHARED src/launcher/settings_api.c)
target_link_libraries(nabbit-config PRIVATE nabbit-profiles)
set_target_properties(nabbit-config PROPERTIES PREFIX "" C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_link_options(nabbit-config PRIVATE -static)

add_executable(nabbit-launcher WIN32 src/launcher/bootstrap_windows.c)
set_target_properties(nabbit-launcher PROPERTIES OUTPUT_NAME "NabbitLauncher" C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_definitions(nabbit-launcher PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_options(nabbit-launcher PRIVATE -static)
target_include_directories(nabbit-launcher PRIVATE src/common)
add_dependencies(nabbit-launcher nabbit-config)

if(BUILD_TESTING)
  add_test(NAME launcher-bootstrap COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_${NABBIT_PLATFORM}_launcher_bootstrap.py" "$<TARGET_FILE:nabbit-launcher>")
  set_tests_properties(launcher-bootstrap PROPERTIES TIMEOUT 90)

  add_test(NAME host-profiles COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_profiles.py" "$<TARGET_FILE:nabbit-config>")
  set_tests_properties(host-profiles PROPERTIES TIMEOUT 20)
  add_test(NAME launcher-profile-ui COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_profile_ui.py" "$<TARGET_FILE:nabbit-config>")
  set_tests_properties(launcher-profile-ui PROPERTIES TIMEOUT 25)
  set_property(TEST launcher-workflow APPEND PROPERTY ENVIRONMENT
    "NABBIT_TEST_CONFIG=$<TARGET_FILE:nabbit-config>")
endif()

add_library(nabbit-config SHARED src/launcher/settings_api.c)
target_link_libraries(nabbit-config PRIVATE nabbit-settings)
set_target_properties(nabbit-config PROPERTIES PREFIX "" C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_link_options(nabbit-config PRIVATE -static)

if(BUILD_TESTING)
  set_property(TEST launcher-workflow APPEND PROPERTY ENVIRONMENT
    "NABBIT_TEST_CONFIG=$<TARGET_FILE:nabbit-config>")
endif()

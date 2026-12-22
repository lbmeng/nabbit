set(identity_script "${CMAKE_SOURCE_DIR}/tools/nabbit_tools/identity.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${identity_script}")
if(EXISTS "${CMAKE_SOURCE_DIR}/repository.json")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/repository.json")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/.git/config")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/.git/config")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" -I -B "${identity_script}"
  OUTPUT_VARIABLE NABBIT_APP_ID OUTPUT_STRIP_TRAILING_WHITESPACE
  COMMAND_ERROR_IS_FATAL ANY)

configure_file(src/common/application_id.h.in common/application_id.h @ONLY)
add_library(nabbit-identity INTERFACE)
target_include_directories(nabbit-identity INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/common")

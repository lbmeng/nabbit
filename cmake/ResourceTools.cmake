add_library(nabbit-yaz0 SHARED src/tools/yaz0.c)
set_target_properties(nabbit-yaz0 PROPERTIES PREFIX "" C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(BUILD_TESTING)
  add_test(NAME native-yaz0 COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_SOURCE_DIR}/tests/test_native_yaz0.py" "$<TARGET_FILE:nabbit-yaz0>")
  set_tests_properties(native-yaz0 PROPERTIES TIMEOUT 15)
endif()

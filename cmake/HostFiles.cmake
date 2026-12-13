add_library(nabbit-host-files STATIC
  src/common/host_files.c
  src/common/host_files_${NABBIT_PLATFORM}.c)
target_include_directories(nabbit-host-files PUBLIC src/common)
target_compile_features(nabbit-host-files PRIVATE c_std_11)
if(WIN32)
  target_compile_definitions(nabbit-host-files PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
else()
  set_property(TARGET nabbit-host-files PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()

if(SYSTEM.Android)
  add_executable(dobby_example main.cc)
  target_link_libraries(dobby_example PRIVATE dobby)

  add_executable(dobby_common_api_example android_common_api.cc)
  target_link_libraries(dobby_common_api_example PRIVATE dobby)
endif()
project(reflect-cpp-msgpack-transcode-tests LANGUAGES CXX)

add_executable(
    reflect-cpp-msgpack-transcode-tests
    test_msgpack_transcode.cpp
)

target_link_libraries(reflect-cpp-msgpack-transcode-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-msgpack-transcode-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-msgpack-transcode-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-msgpack-transcode-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-msgpack-transcode-tests)

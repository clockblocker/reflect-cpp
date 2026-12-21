project(reflect-cpp-msgpack-transcode-tests LANGUAGES CXX)

add_executable(
    reflect-cpp-msgpack-transcode-tests
    test_msgpack_transcode.cpp
)

# Intentionally do NOT attach a precompiled header containing "rfl.hpp" so that
# standalone `#include <rfl/msgpack/transcode.hpp>` inclusion is verified directly.
set_target_properties(reflect-cpp-msgpack-transcode-tests PROPERTIES
    DISABLE_PRECOMPILE_HEADERS ON
)

target_include_directories(reflect-cpp-msgpack-transcode-tests SYSTEM PRIVATE
    "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include"
)

target_link_libraries(reflect-cpp-msgpack-transcode-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-msgpack-transcode-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-msgpack-transcode-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-msgpack-transcode-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-msgpack-transcode-tests)

project(reflect-cpp-generic-tests LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")
list(FILTER SOURCES EXCLUDE REGEX ".*/compile_fail/.*")

add_executable(
    reflect-cpp-generic-tests 
    ${SOURCES}
)

# These files define RFL_ENUM_RANGE_MIN / RFL_ENUM_RANGE_MAX before #include <rfl.hpp>,
# so they must not receive a precompiled rfl.hpp or be merged into a unity batch.
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/test_enum_range.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_enum_range_min_max.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_enum_range_size.cpp"
    PROPERTIES
        SKIP_PRECOMPILE_HEADERS ON
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_precompile_headers(reflect-cpp-generic-tests PRIVATE <gtest/gtest.h> <functional> <iostream> <optional> <string> <vector> [["rfl/json.hpp"]])

target_include_directories(reflect-cpp-generic-tests SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_link_libraries(reflect-cpp-generic-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-generic-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-generic-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-generic-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-generic-tests)

# Flatten::operator=(Flatten<U>&&) has a hard compile error for cross-type
# assignment. This test tries to compile the buggy overload.
# WILL_FAIL FALSE: test passes when compilation succeeds (bug fixed).
add_test(
  NAME regression.flatten_cross_type_move_assign_should_compile
  COMMAND ${CMAKE_COMMAND}
    --build ${CMAKE_BINARY_DIR}
    --target generic-compile-fail-flatten-cross-type-move-assign
    --config $<CONFIG>
)
set_tests_properties(
  regression.flatten_cross_type_move_assign_should_compile
  PROPERTIES WILL_FAIL FALSE
)
add_library(generic-compile-fail-flatten-cross-type-move-assign OBJECT EXCLUDE_FROM_ALL
  compile_fail/flatten_cross_type_move_assign.cpp
)
target_link_libraries(generic-compile-fail-flatten-cross-type-move-assign PRIVATE reflectcpp_tests_crt)


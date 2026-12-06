project(reflect-cpp-json-c-arrays-and-inheritance-tests LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")

add_executable(
    reflect-cpp-json-c-arrays-and-inheritance-tests 
    ${SOURCES}
)
target_precompile_headers(reflect-cpp-json-c-arrays-and-inheritance-tests PRIVATE <gtest/gtest.h> <functional> <iostream> <optional> <string> <vector> [["rfl/json.hpp"]])

target_compile_definitions(reflect-cpp-json-c-arrays-and-inheritance-tests PRIVATE REFLECT_CPP_C_ARRAYS_OR_INHERITANCE)
if (NOT MSVC)
    # C-array aggregate construction in move_from_tuple.hpp relies on brace elision,
    # which triggers -Wmissing-braces under -Wall -Werror when PCH is disabled.
    target_compile_options(reflect-cpp-json-c-arrays-and-inheritance-tests PRIVATE -Wno-missing-braces)
endif ()

target_include_directories(reflect-cpp-json-c-arrays-and-inheritance-tests SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_link_libraries(reflect-cpp-json-c-arrays-and-inheritance-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-json-c-arrays-and-inheritance-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-json-c-arrays-and-inheritance-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-json-c-arrays-and-inheritance-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-json-c-arrays-and-inheritance-tests)


project(reflect-cpp-cbor-tests LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")
if(NOT REFLECTCPP_JSON)
  list(FILTER SOURCES EXCLUDE REGEX "test_raw_nul_keys\\.cpp$")
endif()

add_executable(
    reflect-cpp-cbor-tests 
    ${SOURCES}
)
target_precompile_headers(reflect-cpp-cbor-tests PRIVATE [["rfl.hpp"]] <iostream> <string> <functional> <gtest/gtest.h>)

target_link_libraries(reflect-cpp-cbor-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-cbor-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-cbor-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-cbor-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-cbor-tests)


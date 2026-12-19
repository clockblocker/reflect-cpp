project(reflect-cpp-rpc-tests LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")
if (NOT REFLECTCPP_NATIVE_MSGPACK)
    list(FILTER SOURCES EXCLUDE REGEX "test_rpc_msgpack\\.cpp$")
endif ()

add_executable(
    reflect-cpp-rpc-tests
    ${SOURCES}
)
target_precompile_headers(reflect-cpp-rpc-tests PRIVATE [["rfl.hpp"]] <iostream> <string> <functional> <gtest/gtest.h>)
set_source_files_properties(
    test_qt_macro_order_json_rpc.cpp
    test_qt_macro_order_jsonrpc_first.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)

target_include_directories(reflect-cpp-rpc-tests SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_link_libraries(reflect-cpp-rpc-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-rpc-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-rpc-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-rpc-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-rpc-tests)

project(reflect-cpp-json-tests LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")

add_executable(
    reflect-cpp-json-tests 
    ${SOURCES}
)
target_precompile_headers(reflect-cpp-json-tests PRIVATE [["rfl.hpp"]] <iostream> <string> <functional> <gtest/gtest.h>)
set_source_files_properties(
    test_qt_macro_safety.cpp
    test_codec_free_schema.cpp
    test_validator_schema_type.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)

target_include_directories(reflect-cpp-json-tests SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_link_libraries(reflect-cpp-json-tests PRIVATE reflectcpp_tests_crt)

find_package(GTest)

option(REFLECTCPP_TEST_YYJSON_DOCUMENT
    "Build optional rfl/json/document.hpp interoperability tests (requires external yyjson)"
    OFF)
if (REFLECTCPP_TEST_YYJSON_DOCUMENT)
    find_package(yyjson CONFIG REQUIRED)
    add_executable(
        reflect-cpp-json-document-tests
        test_executor.cpp
        test_policy_edges.cpp
        test_read_ownership.cpp
    )
    target_compile_definitions(reflect-cpp-json-document-tests PRIVATE REFLECTCPP_TEST_YYJSON_DOCUMENT)
    target_link_libraries(reflect-cpp-json-document-tests PRIVATE reflectcpp_tests_crt yyjson::yyjson)
    add_custom_command(TARGET reflect-cpp-json-document-tests POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-json-document-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-json-document-tests>
      COMMAND_EXPAND_LISTS
    )
    gtest_discover_tests(reflect-cpp-json-document-tests TEST_PREFIX "yyjson_document.")
endif()

add_custom_command(TARGET reflect-cpp-json-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-json-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-json-tests>
  COMMAND_EXPAND_LISTS
)

gtest_discover_tests(reflect-cpp-json-tests)


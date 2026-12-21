project(reflect-cpp-json-tests LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")

# The direct codec regression cases exceed the MSVC COFF section limit.
if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set_source_files_properties(test_direct_json_codec.cpp PROPERTIES COMPILE_OPTIONS /bigobj)
endif()

add_executable(
    reflect-cpp-json-tests 
    ${SOURCES}
)
target_precompile_headers(reflect-cpp-json-tests PRIVATE [["rfl.hpp"]] <iostream> <string> <functional> <gtest/gtest.h>)
set_source_files_properties(
    test_qt_macro_safety.cpp
    test_wire_metadata_runtime_tu.cpp
    test_wire_metadata_docs_tu.cpp
    test_wire_metadata_order_tu.cpp
    test_wire_metadata_prose_tu.cpp
    test_wide_struct_write.cpp
    test_schema_type_fwd_decoupling.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)

target_include_directories(reflect-cpp-json-tests SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_link_libraries(reflect-cpp-json-tests PRIVATE reflectcpp_tests_crt)

add_custom_command(TARGET reflect-cpp-json-tests POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy -t $<TARGET_FILE_DIR:reflect-cpp-json-tests> $<TARGET_RUNTIME_DLLS:reflect-cpp-json-tests>
  COMMAND_EXPAND_LISTS
)

find_package(GTest)
gtest_discover_tests(reflect-cpp-json-tests)


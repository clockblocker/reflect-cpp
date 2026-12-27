project(reflect-cpp-wire-metadata-multitu-tests LANGUAGES CXX)

add_executable(
    reflect-cpp-wire-metadata-multitu-tests
    test_wire_metadata_runtime_tu.cpp
    test_wire_metadata_prose_tu.cpp
    test_wire_metadata_order_tu.cpp
    test_wire_metadata_docs_tu.cpp
)

target_link_libraries(reflect-cpp-wire-metadata-multitu-tests PRIVATE reflectcpp_tests_crt)

find_package(GTest)
gtest_discover_tests(reflect-cpp-wire-metadata-multitu-tests)

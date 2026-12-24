project(reflect-cpp-headers-only-tests LANGUAGES CXX)

add_executable(
    reflect-cpp-headers-only-tests
    test_headers_only.cpp
)

target_link_libraries(reflect-cpp-headers-only-tests PRIVATE reflectcpp::headers)

add_test(NAME headers_only COMMAND reflect-cpp-headers-only-tests)

project(reflect-cpp-no-exceptions-rtti-tests LANGUAGES CXX)

add_executable(
    reflect-cpp-no-exceptions-rtti-tests
    test_no_exceptions_rtti.cpp
    "${CMAKE_SOURCE_DIR}/src/reflectcpp.cpp"
    "${CMAKE_SOURCE_DIR}/src/reflectcpp_json.cpp"
)

target_link_libraries(reflect-cpp-no-exceptions-rtti-tests PRIVATE reflectcpp::headers)
target_compile_definitions(reflect-cpp-no-exceptions-rtti-tests PRIVATE REFLECTCPP_STATIC_DEFINE)

if (MSVC)
    target_compile_options(reflect-cpp-no-exceptions-rtti-tests PRIVATE /EHs-c- /GR- /D_HAS_EXCEPTIONS=0)
else()
    target_compile_options(reflect-cpp-no-exceptions-rtti-tests PRIVATE -fno-exceptions -fno-rtti)
endif()

add_test(NAME no_exceptions_rtti COMMAND reflect-cpp-no-exceptions-rtti-tests)

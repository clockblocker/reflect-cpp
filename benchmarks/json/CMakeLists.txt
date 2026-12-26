project(reflect-cpp-json-benchmarks LANGUAGES CXX)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "*.cpp")

add_executable(
    reflect-cpp-json-benchmarks 
    ${SOURCES}
)
target_precompile_headers(reflect-cpp-json-benchmarks PRIVATE [["rfl.hpp"]] <iostream> <string> <functional>)

target_include_directories(reflect-cpp-json-benchmarks SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")

target_link_libraries(
    reflect-cpp-json-benchmarks
    PRIVATE 
    reflectcpp
)

# yyjson is strictly an optional comparator for JSON benchmarks; native JSON
# support in reflect-cpp has zero external dependencies.
find_package(yyjson CONFIG QUIET)
if (TARGET yyjson::yyjson)
    target_link_libraries(reflect-cpp-json-benchmarks PRIVATE yyjson::yyjson)
    target_compile_definitions(reflect-cpp-json-benchmarks PRIVATE REFLECTCPP_BENCHMARK_HAS_YYJSON=1)
elseif (TARGET yyjson)
    target_link_libraries(reflect-cpp-json-benchmarks PRIVATE yyjson)
    target_compile_definitions(reflect-cpp-json-benchmarks PRIVATE REFLECTCPP_BENCHMARK_HAS_YYJSON=1)
endif ()

if (NOT MSVC)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2")
elseif (REFLECTCPP_STRICT_WARNINGS)
    # Restore /W3 for benchmark targets after top-level CMakeLists strips /W3 before setting /W4 on reflectcpp.
    add_compile_options(/W3)
endif ()

if (MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std:c++20 -O2")
else()
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++20 -Wall -O2")
endif()

add_subdirectory(all)
add_subdirectory(json)

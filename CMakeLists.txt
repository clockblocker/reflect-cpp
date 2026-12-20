cmake_minimum_required(VERSION 3.20)

if (CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(_REFLECTCPP_IS_TOP_LEVEL ON)
else ()
    set(_REFLECTCPP_IS_TOP_LEVEL OFF)
endif ()

if (_REFLECTCPP_IS_TOP_LEVEL AND NOT DEFINED CMAKE_EXPORT_COMPILE_COMMANDS)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif ()

option(REFLECTCPP_BUILD_SHARED "Build shared library" ${BUILD_SHARED_LIBS})
option(REFLECTCPP_HIDDEN_VISIBILITY "Compile static reflectcpp with hidden symbol visibility" OFF)
option(REFLECTCPP_GC_SECTIONS "Compile static reflectcpp with function/data sections for linker dead-code stripping" OFF)
option(REFLECTCPP_STRICT_WARNINGS "Enable strict compiler warnings" OFF)
option(REFLECTCPP_INSTALL "Install reflect cpp" ${_REFLECTCPP_IS_TOP_LEVEL})

option(REFLECTCPP_ALL_FORMATS "Enable all supported formats" OFF)
option(REFLECTCPP_JSON "Enable JSON support" ON) # enabled by default
option(REFLECTCPP_AVRO "Enable AVRO support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_BSON "Enable BSON support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_CAPNPROTO "Enable Cap’n Proto support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_CBOR "Enable CBOR support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_CEREAL "Enable Cereal support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_CSV "Enable CSV support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_FLEXBUFFERS "Enable flexbuffers support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_MSGPACK "Enable msgpack support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_PARQUET "Enable parquet support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_XML "Enable XML support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_TOML "Enable TOML support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_UBJSON "Enable UBJSON support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_YAML "Enable YAML support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_YAS "Enable yas support" ${REFLECTCPP_ALL_FORMATS})
option(REFLECTCPP_BOOST_SERIALIZATION "Enable Boost.Serialization support" ${REFLECTCPP_ALL_FORMATS})

option(REFLECTCPP_BUILD_BENCHMARKS "Build benchmarks" OFF)
option(REFLECTCPP_BUILD_TESTS "Build tests" OFF)
option(REFLECTCPP_CHECK_HEADERS "Make sure that all headers are self-contained" OFF)

option(REFLECTCPP_USE_BUNDLED_DEPENDENCIES "Use the bundled dependencies" ON)
option(REFLECTCPP_USE_BUNDLED_YYJSON "Use the bundled yyjson dependency" ${REFLECTCPP_USE_BUNDLED_DEPENDENCIES})
if (NOT DEFINED REFLECTCPP_YYJSON_TARGET)
    set(REFLECTCPP_YYJSON_TARGET "" CACHE STRING "Existing CMake target providing external yyjson (requires REFLECTCPP_USE_BUNDLED_YYJSON=OFF)")
endif ()

if (REFLECTCPP_USE_BUNDLED_YYJSON AND NOT "${REFLECTCPP_YYJSON_TARGET}" STREQUAL "")
    message(FATAL_ERROR
        "REFLECTCPP_YYJSON_TARGET is set to '${REFLECTCPP_YYJSON_TARGET}', but REFLECTCPP_USE_BUNDLED_YYJSON is ON. "
        "Set REFLECTCPP_USE_BUNDLED_YYJSON=OFF to link against an external yyjson target.")
endif ()

option(REFLECTCPP_USE_CPP26_REFLECTION "Use standard C++ reflection (requires C++-26)" OFF)
option(REFLECTCPP_USE_STD_EXPECTED "Use std::expected instead of the built-in Result type (requires C++-23)" OFF)

if (_REFLECTCPP_IS_TOP_LEVEL)
    if (REFLECTCPP_USE_CPP26_REFLECTION)
        if (NOT DEFINED CMAKE_CXX_STANDARD)
            set(CMAKE_CXX_STANDARD 26)
        endif ()
    elseif (REFLECTCPP_USE_STD_EXPECTED)
        if (NOT DEFINED CMAKE_CXX_STANDARD)
            set(CMAKE_CXX_STANDARD 23)
        endif ()
    else ()
        if (NOT DEFINED CMAKE_CXX_STANDARD)
            set(CMAKE_CXX_STANDARD 20)
        endif ()
    endif ()

    set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif ()

set(REFLECTCPP_USE_VCPKG_DEFAULT OFF)

if(REFLECTCPP_BUILD_BENCHMARKS)
    set(REFLECTCPP_JSON ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_AVRO ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_BSON ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_CAPNPROTO ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_CBOR ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_CEREAL ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_FLEXBUFFERS ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_MSGPACK ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_XML ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_TOML ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_UBJSON ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_YAML ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_YAS ON CACHE BOOL "" FORCE)
    set(REFLECTCPP_BOOST_SERIALIZATION ON CACHE BOOL "" FORCE)
endif()

if (
    _REFLECTCPP_IS_TOP_LEVEL AND (
        REFLECTCPP_BUILD_TESTS OR
        REFLECTCPP_BUILD_BENCHMARKS OR
        REFLECTCPP_CHECK_HEADERS OR
        (REFLECTCPP_JSON AND NOT REFLECTCPP_USE_BUNDLED_YYJSON) OR
        NOT REFLECTCPP_USE_BUNDLED_DEPENDENCIES OR
        REFLECTCPP_AVRO OR
        REFLECTCPP_BOOST_SERIALIZATION OR
        REFLECTCPP_BSON OR
        REFLECTCPP_CAPNPROTO OR
        REFLECTCPP_CBOR OR
        REFLECTCPP_CEREAL OR
        REFLECTCPP_CSV OR
        REFLECTCPP_FLEXBUFFERS OR
        REFLECTCPP_MSGPACK OR
        REFLECTCPP_PARQUET OR
        REFLECTCPP_XML OR
        REFLECTCPP_TOML OR
        REFLECTCPP_UBJSON OR
        REFLECTCPP_YAML OR
        REFLECTCPP_YAS
    )
)
    # enable vcpkg per default if features other than JSON are required
    set(REFLECTCPP_USE_VCPKG_DEFAULT ON)
endif()

if(REFLECTCPP_JSON OR REFLECTCPP_AVRO OR REFLECTCPP_CBOR OR REFLECTCPP_UBJSON)
    set(_REFLECTCPP_NEEDS_JSON_IMPL ON)
else()
    set(_REFLECTCPP_NEEDS_JSON_IMPL OFF)
endif()

option(REFLECTCPP_USE_VCPKG "Use VCPKG to download and build dependencies" ${REFLECTCPP_USE_VCPKG_DEFAULT})

if (REFLECTCPP_USE_VCPKG AND _REFLECTCPP_IS_TOP_LEVEL)
    if (REFLECTCPP_AVRO OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "avro")
    endif()

    if (REFLECTCPP_BOOST_SERIALIZATION OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "boost-serialization")
    endif()

    if (REFLECTCPP_BSON OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "bson")
    endif()

    if (REFLECTCPP_BUILD_BENCHMARKS OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "benchmarks")
    endif()

    if (REFLECTCPP_BUILD_TESTS OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "tests")
    endif()

    if (REFLECTCPP_CAPNPROTO OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "capnproto")
    endif()

    if (REFLECTCPP_CBOR OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "cbor")
    endif()

    if (REFLECTCPP_CEREAL OR REFLECTCPP_CHECK_HEADERS)
	list(APPEND VCPKG_MANIFEST_FEATURES "cereal")
    endif()

    if (REFLECTCPP_CSV OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "csv")
    endif()

    if (NOT REFLECTCPP_USE_BUNDLED_DEPENDENCIES)
        list(APPEND VCPKG_MANIFEST_FEATURES "ctre")
    endif()

    if (NOT REFLECTCPP_USE_BUNDLED_DEPENDENCIES)
        list(APPEND VCPKG_MANIFEST_FEATURES "enchantum")
    endif()

    if (REFLECTCPP_FLEXBUFFERS OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "flexbuffers")
    endif()

    if (_REFLECTCPP_NEEDS_JSON_IMPL AND NOT REFLECTCPP_USE_BUNDLED_YYJSON)
        list(APPEND VCPKG_MANIFEST_FEATURES "json")
    endif()

    if (REFLECTCPP_MSGPACK OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "msgpack")
    endif()

    if (REFLECTCPP_PARQUET OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "parquet")
    endif()

    if (REFLECTCPP_TOML OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "toml")
    endif()

    if (REFLECTCPP_UBJSON OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "ubjson")
    endif()

    if (REFLECTCPP_XML OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "xml")
    endif()

    if (REFLECTCPP_YAML OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "yaml")
    endif()

    if (REFLECTCPP_YAS OR REFLECTCPP_CHECK_HEADERS)
        list(APPEND VCPKG_MANIFEST_FEATURES "yas")
    endif()

    if (NOT DEFINED CMAKE_TOOLCHAIN_FILE OR "${CMAKE_TOOLCHAIN_FILE}" STREQUAL "")
        set(_REFLECTCPP_VCPKG_TOOLCHAIN "")
        if (DEFINED VCPKG_ROOT AND NOT "${VCPKG_ROOT}" STREQUAL "")
            file(TO_CMAKE_PATH "${VCPKG_ROOT}" _REFLECTCPP_VCPKG_ROOT)
            if (EXISTS "${_REFLECTCPP_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
                set(_REFLECTCPP_VCPKG_TOOLCHAIN "${_REFLECTCPP_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
            endif ()
        endif ()
        if (NOT _REFLECTCPP_VCPKG_TOOLCHAIN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/scripts/buildsystems/vcpkg.cmake")
            set(_REFLECTCPP_VCPKG_TOOLCHAIN "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/scripts/buildsystems/vcpkg.cmake")
        endif ()
        if (NOT _REFLECTCPP_VCPKG_TOOLCHAIN AND DEFINED ENV{VCPKG_ROOT} AND NOT "$ENV{VCPKG_ROOT}" STREQUAL "")
            file(TO_CMAKE_PATH "$ENV{VCPKG_ROOT}" _REFLECTCPP_VCPKG_ROOT)
            if (EXISTS "${_REFLECTCPP_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
                set(_REFLECTCPP_VCPKG_TOOLCHAIN "${_REFLECTCPP_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
            endif ()
        endif ()
        if (_REFLECTCPP_VCPKG_TOOLCHAIN)
            set(CMAKE_TOOLCHAIN_FILE "${_REFLECTCPP_VCPKG_TOOLCHAIN}" CACHE STRING "Vcpkg toolchain file")
        else ()
            set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/scripts/buildsystems/vcpkg.cmake" CACHE STRING "Vcpkg toolchain file")
        endif ()
    endif ()
endif ()

project(reflectcpp VERSION 0.27.1 LANGUAGES CXX)

function(_reflectcpp_strip_flags_from_string _input _out_var _token_regex)
    set(_val "${_input}")
    if (NOT "${_val}" STREQUAL "")
        set(_prev "")
        while (NOT "${_val}" STREQUAL "${_prev}")
            set(_prev "${_val}")
            string(REGEX REPLACE "(^|[ \t])(${_token_regex})([ \t]|$)" "\\1\\3" _val "${_val}")
        endwhile ()
        string(STRIP "${_val}" _val)
    endif ()
    set(${_out_var} "${_val}" PARENT_SCOPE)
endfunction()

function(_reflectcpp_strip_msvc_warning_flags _strip_wx)
    set(_rfl_token_regex "[/-]W[0-4]|[/-]Wall|[/-]w")
    if (_strip_wx)
        string(APPEND _rfl_token_regex "|[/-]WX-?")
    endif ()
    if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND _strip_wx)
        string(APPEND _rfl_token_regex "|-W[a-z][a-zA-Z0-9_=+-]*")
    endif ()

    set(_rfl_configs DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    if (DEFINED CMAKE_CONFIGURATION_TYPES)
        foreach (_rfl_cfg IN LISTS CMAKE_CONFIGURATION_TYPES)
            string(TOUPPER "${_rfl_cfg}" _rfl_cfg_upper)
            list(APPEND _rfl_configs "${_rfl_cfg_upper}")
        endforeach ()
    endif ()
    if (DEFINED CMAKE_BUILD_TYPE AND NOT "${CMAKE_BUILD_TYPE}" STREQUAL "")
        string(TOUPPER "${CMAKE_BUILD_TYPE}" _rfl_cfg_upper)
        list(APPEND _rfl_configs "${_rfl_cfg_upper}")
    endif ()
    list(REMOVE_DUPLICATES _rfl_configs)

    set(_rfl_flag_vars CMAKE_CXX_FLAGS CMAKE_C_FLAGS)
    foreach (_rfl_cfg IN LISTS _rfl_configs)
        list(APPEND _rfl_flag_vars "CMAKE_CXX_FLAGS_${_rfl_cfg}" "CMAKE_C_FLAGS_${_rfl_cfg}")
    endforeach ()
    foreach (_rfl_var IN LISTS _rfl_flag_vars)
        if (DEFINED ${_rfl_var} AND NOT "${${_rfl_var}}" STREQUAL "")
            _reflectcpp_strip_flags_from_string("${${_rfl_var}}" _rfl_cleaned "${_rfl_token_regex}")
            if (NOT "${_rfl_cleaned}" STREQUAL "${${_rfl_var}}")
                set(${_rfl_var} "${_rfl_cleaned}" PARENT_SCOPE)
            endif ()
        endif ()
    endforeach ()

    get_directory_property(_rfl_dir_opts COMPILE_OPTIONS)
    if (_rfl_dir_opts)
        set(_rfl_filtered_opts "")
        foreach (_rfl_opt IN LISTS _rfl_dir_opts)
            if ("${_rfl_opt}" MATCHES "^(${_rfl_token_regex})$")
                continue()
            elseif ("${_rfl_opt}" MATCHES "^\\$<([01]|BUILD_INTERFACE|INSTALL_INTERFACE|.+>):(${_rfl_token_regex})>$")
                continue()
            elseif ("${_rfl_opt}" MATCHES "^SHELL:(.*)$")
                _reflectcpp_strip_flags_from_string("${CMAKE_MATCH_1}" _rfl_shell_cleaned "${_rfl_token_regex}")
                if (NOT "${_rfl_shell_cleaned}" STREQUAL "")
                    list(APPEND _rfl_filtered_opts "SHELL:${_rfl_shell_cleaned}")
                endif ()
            else ()
                list(APPEND _rfl_filtered_opts "${_rfl_opt}")
            endif ()
        endforeach ()
        set_directory_properties(PROPERTIES COMPILE_OPTIONS "${_rfl_filtered_opts}")
    endif ()
endfunction()

# Strip inherited MSVC warning flags in this directory's local scope before
# add_library(reflectcpp ...) snapshots directory COMPILE_OPTIONS, so
# reflectcpp's own /W0 or /W4 never triggers MSVC D9025 override warnings
# without mutating the parent project's flags or COMPILE_OPTIONS.
if (MSVC)
    if (NOT _REFLECTCPP_IS_TOP_LEVEL AND NOT REFLECTCPP_STRICT_WARNINGS)
        _reflectcpp_strip_msvc_warning_flags(ON)
    elseif (REFLECTCPP_STRICT_WARNINGS)
        _reflectcpp_strip_msvc_warning_flags(OFF)
    endif ()
endif ()

if (_REFLECTCPP_IS_TOP_LEVEL)
    find_package(ament_cmake QUIET)
endif ()

if (REFLECTCPP_BUILD_SHARED)
    add_library(reflectcpp SHARED)
    set_target_properties(reflectcpp PROPERTIES SOVERSION ${PROJECT_VERSION})
else()
    add_library(reflectcpp STATIC)
endif()

add_library(reflectcpp::reflectcpp ALIAS reflectcpp)

# Header-only interface target for TUs using pure header reflection (e.g.
# rfl::to_view, rfl::enums) or OBJECT libraries compiled before final linking.
# Propagates core reflection (ctre/enchantum) and JSON (yyjson) headers,
# compile features, and compile definitions without linking compiled objects
# (non-JSON format backend headers such as YAML/XML/TOML are not propagated);
# final binaries/DSOs using out-of-line symbols (e.g. rfl::Generic or format
# readers/writers) must link reflectcpp::reflectcpp.
add_library(reflectcpp_headers INTERFACE)
add_library(reflectcpp::headers ALIAS reflectcpp_headers)
set_target_properties(reflectcpp_headers PROPERTIES EXPORT_NAME headers)
if (REFLECTCPP_USE_CPP26_REFLECTION)
    if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.30)
        target_compile_features(reflectcpp PUBLIC cxx_std_26)
        target_compile_features(reflectcpp_headers INTERFACE cxx_std_26)
    else ()
        target_compile_features(reflectcpp PUBLIC cxx_std_23)
        target_compile_features(reflectcpp_headers INTERFACE cxx_std_23)
        if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.25)
            set_target_properties(reflectcpp PROPERTIES CXX_STANDARD 26)
        endif ()
    endif ()
elseif (REFLECTCPP_USE_STD_EXPECTED)
    target_compile_features(reflectcpp PUBLIC cxx_std_23)
    target_compile_features(reflectcpp_headers INTERFACE cxx_std_23)
else ()
    target_compile_features(reflectcpp PUBLIC cxx_std_20)
    target_compile_features(reflectcpp_headers INTERFACE cxx_std_20)
endif ()
set_target_properties(reflectcpp PROPERTIES CXX_STANDARD_REQUIRED ON)

if (REFLECTCPP_BUILD_SHARED)
    if (REFLECTCPP_HIDDEN_VISIBILITY)
        message(WARNING
            "REFLECTCPP_HIDDEN_VISIBILITY=ON is ignored when REFLECTCPP_BUILD_SHARED=ON; "
            "shared builds require default symbol visibility for exported APIs.")
    endif ()
    if (REFLECTCPP_GC_SECTIONS)
        message(WARNING
            "REFLECTCPP_GC_SECTIONS=ON is ignored when REFLECTCPP_BUILD_SHARED=ON; "
            "per-function/data sections are only applied to static archive builds.")
    endif ()
else ()
    if (NOT _REFLECTCPP_IS_TOP_LEVEL AND NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
        set_target_properties(reflectcpp PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif ()
    if (REFLECTCPP_HIDDEN_VISIBILITY)
        set_target_properties(reflectcpp PROPERTIES
            CXX_VISIBILITY_PRESET hidden
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON
        )
    endif ()
    if (REFLECTCPP_GC_SECTIONS)
        if (MSVC)
            target_compile_options(reflectcpp PRIVATE /Gy)
        elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(reflectcpp PRIVATE -ffunction-sections -fdata-sections)
        endif ()
    endif ()
endif ()

if (NOT _REFLECTCPP_IS_TOP_LEVEL)
    set_target_properties(reflectcpp PROPERTIES
        CXX_CLANG_TIDY ""
        C_CLANG_TIDY ""
        CXX_CPPCHECK ""
        C_CPPCHECK ""
        CXX_INCLUDE_WHAT_YOU_USE ""
        C_INCLUDE_WHAT_YOU_USE ""
    )
    if (NOT REFLECTCPP_STRICT_WARNINGS)
        if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
            set_target_properties(reflectcpp PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
        endif ()
        if (MSVC)
            target_compile_options(reflectcpp PRIVATE /W0)
        elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(reflectcpp PRIVATE -Wno-error -w)
        endif ()
    endif ()
endif ()

if (MSVC)
    if (REFLECTCPP_STRICT_WARNINGS)
        target_compile_options(reflectcpp PRIVATE /W4)
    endif()
else()
    if (REFLECTCPP_STRICT_WARNINGS)
        target_compile_options(reflectcpp PRIVATE
            $<$<CONFIG:Debug>:
                -Wall -Wextra -Wpedantic -Wshadow -Wconversion
            >
        )
    endif()
endif()

if (REFLECTCPP_USE_BUNDLED_YYJSON AND _REFLECTCPP_NEEDS_JSON_IMPL)
    if (REFLECTCPP_BUILD_SHARED)
        target_compile_definitions(reflectcpp
            PRIVATE
                YYJSON_EXPORTS
            INTERFACE
                YYJSON_IMPORTS
        )
        target_compile_definitions(reflectcpp_headers INTERFACE YYJSON_IMPORTS)
    elseif (NOT WIN32)
        if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_definitions(reflectcpp PUBLIC "yyjson_api=__attribute__((visibility(\"hidden\")))")
            target_compile_definitions(reflectcpp_headers INTERFACE "yyjson_api=__attribute__((visibility(\"hidden\")))")
        else ()
            target_compile_definitions(reflectcpp PUBLIC "yyjson_api=")
            target_compile_definitions(reflectcpp_headers INTERFACE "yyjson_api=")
        endif ()
    endif ()
endif ()

if(REFLECTCPP_BUILD_SHARED)
    target_compile_definitions(reflectcpp PUBLIC RFL_BUILD_SHARED)
    target_compile_definitions(reflectcpp_headers INTERFACE RFL_BUILD_SHARED)
endif()

if(REFLECTCPP_USE_CPP26_REFLECTION)
    target_compile_definitions(reflectcpp PUBLIC REFLECTCPP_USE_CPP26_REFLECTION)
    target_compile_definitions(reflectcpp_headers INTERFACE REFLECTCPP_USE_CPP26_REFLECTION)
endif()

if(REFLECTCPP_USE_STD_EXPECTED)
    target_compile_definitions(reflectcpp PUBLIC REFLECTCPP_USE_STD_EXPECTED)
    target_compile_definitions(reflectcpp_headers INTERFACE REFLECTCPP_USE_STD_EXPECTED)
endif()

set(REFLECT_CPP_SOURCES
    src/reflectcpp.cpp
)

if (_REFLECTCPP_IS_TOP_LEVEL OR REFLECTCPP_STRICT_WARNINGS)
    set(_REFLECTCPP_INCLUDE_SYSTEM "")
else ()
    set(_REFLECTCPP_INCLUDE_SYSTEM SYSTEM)
endif ()

target_include_directories(
    reflectcpp PRIVATE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_include_directories(
    reflectcpp ${_REFLECTCPP_INCLUDE_SYSTEM} INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_include_directories(
    reflectcpp_headers ${_REFLECTCPP_INCLUDE_SYSTEM} INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)

if (REFLECTCPP_USE_BUNDLED_DEPENDENCIES)
    if (REFLECTCPP_USE_BUNDLED_YYJSON AND _REFLECTCPP_NEEDS_JSON_IMPL)
        target_include_directories(
            reflectcpp SYSTEM PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/rfl/thirdparty>
            $<INSTALL_INTERFACE:include/rfl/thirdparty>)
        target_include_directories(
            reflectcpp_headers SYSTEM INTERFACE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/rfl/thirdparty>
            $<INSTALL_INTERFACE:include/rfl/thirdparty>)
    endif ()
else ()
    if (NOT TARGET ctre::ctre)
        find_package(ctre CONFIG REQUIRED)
    endif ()
    target_link_libraries(reflectcpp PUBLIC ctre::ctre)
    target_link_libraries(reflectcpp_headers INTERFACE ctre::ctre)
endif ()

if (NOT REFLECTCPP_USE_BUNDLED_DEPENDENCIES)
    if (NOT TARGET enchantum::enchantum)
        find_package(enchantum CONFIG REQUIRED)
    endif ()
    target_link_libraries(reflectcpp PUBLIC enchantum::enchantum)
    target_link_libraries(reflectcpp_headers INTERFACE enchantum::enchantum)
endif ()

if (_REFLECTCPP_NEEDS_JSON_IMPL)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_json.cpp
    )
    if (REFLECTCPP_USE_BUNDLED_YYJSON)
        list(APPEND REFLECT_CPP_SOURCES
            src/yyjson.c
        )
        set_source_files_properties(src/yyjson.c PROPERTIES
            LANGUAGE CXX
            SKIP_PRECOMPILE_HEADERS ON
        )
        if (MSVC)
            if (REFLECTCPP_STRICT_WARNINGS)
                set_property(SOURCE src/yyjson.c APPEND PROPERTY COMPILE_OPTIONS /W0)
            endif ()
        elseif ((_REFLECTCPP_IS_TOP_LEVEL OR REFLECTCPP_STRICT_WARNINGS) AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            set_property(SOURCE src/yyjson.c APPEND PROPERTY COMPILE_OPTIONS -w)
        endif ()
        if (NOT REFLECTCPP_BUILD_SHARED AND NOT WIN32 AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            set_property(SOURCE src/yyjson.c APPEND PROPERTY COMPILE_OPTIONS -fvisibility=hidden)
        endif ()
        if (NOT REFLECTCPP_USE_BUNDLED_DEPENDENCIES)
            set_source_files_properties(src/yyjson.c PROPERTIES
                INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/include/rfl/thirdparty")
        endif ()
    else ()
        if (DEFINED REFLECTCPP_YYJSON_TARGET AND NOT "${REFLECTCPP_YYJSON_TARGET}" STREQUAL "")
            set(_REFLECTCPP_YYJSON_TARGET "${REFLECTCPP_YYJSON_TARGET}")
            if (NOT TARGET "${_REFLECTCPP_YYJSON_TARGET}")
                message(FATAL_ERROR
                    "REFLECTCPP_YYJSON_TARGET '${_REFLECTCPP_YYJSON_TARGET}' does not name an existing CMake target.")
            endif ()
            if (REFLECTCPP_INSTALL AND NOT "${_REFLECTCPP_YYJSON_TARGET}" STREQUAL "yyjson::yyjson")
                message(WARNING
                    "REFLECTCPP_YYJSON_TARGET='${_REFLECTCPP_YYJSON_TARGET}' is intended for subproject embedding; "
                    "installed reflectcpp-config.cmake resolves external yyjson via find_dependency(yyjson) (yyjson::yyjson).")
            endif ()
        else ()
            set(_REFLECTCPP_YYJSON_TARGET yyjson::yyjson)
            if (NOT TARGET yyjson::yyjson)
                find_package(yyjson CONFIG REQUIRED)
                # Promote directory-scoped imported yyjson::yyjson to global so CMake 3.20-3.25
                # resolves $<TARGET_PROPERTY:yyjson::yyjson,...> on reflectcpp::headers in parent directories.
                if (TARGET yyjson::yyjson)
                    set(_rfl_yyjson_real yyjson::yyjson)
                    get_target_property(_rfl_yyjson_aliased "${_rfl_yyjson_real}" ALIASED_TARGET)
                    if (_rfl_yyjson_aliased)
                        set(_rfl_yyjson_real "${_rfl_yyjson_aliased}")
                    endif ()
                    get_target_property(_rfl_yyjson_imported "${_rfl_yyjson_real}" IMPORTED)
                    if (_rfl_yyjson_imported)
                        set_target_properties("${_rfl_yyjson_real}" PROPERTIES IMPORTED_GLOBAL TRUE)
                    endif ()
                endif ()
            endif ()
        endif ()
        target_link_libraries(reflectcpp PUBLIC ${_REFLECTCPP_YYJSON_TARGET})
        target_include_directories(reflectcpp_headers SYSTEM INTERFACE
            $<TARGET_PROPERTY:${_REFLECTCPP_YYJSON_TARGET},INTERFACE_INCLUDE_DIRECTORIES>)
        target_compile_definitions(reflectcpp_headers INTERFACE
            $<TARGET_PROPERTY:${_REFLECTCPP_YYJSON_TARGET},INTERFACE_COMPILE_DEFINITIONS>)
    endif ()
endif ()

if (REFLECTCPP_AVRO OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_avro.cpp
    )
    if (NOT TARGET jansson::jansson)
        find_package(jansson CONFIG REQUIRED)
    endif ()
    if (REFLECTCPP_USE_VCPKG OR VCPKG_TOOLCHAIN)
        target_include_directories(reflectcpp SYSTEM PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")
        if (MSVC)
            set(_AVRO_STATIC_LIB "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/avro${CMAKE_STATIC_LIBRARY_SUFFIX}")
            if(REFLECTCPP_BUILD_SHARED)
                message(STATUS "With whole archive ${_AVRO_STATIC_LIB}")
                if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
                    set(_AVRO_WHOLE_ARCHIVE "$<LINK_LIBRARY:WHOLE_ARCHIVE,${_AVRO_STATIC_LIB}>")
                else ()
                    set(_AVRO_WHOLE_ARCHIVE "${_AVRO_STATIC_LIB}")
                endif ()
                target_link_libraries(reflectcpp
                    PUBLIC
                        ${_AVRO_WHOLE_ARCHIVE}
                        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/snappy${CMAKE_STATIC_LIBRARY_SUFFIX}"
                        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/lzma${CMAKE_STATIC_LIBRARY_SUFFIX}"
                        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/jansson${CMAKE_STATIC_LIBRARY_SUFFIX}"
                        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/zlib${CMAKE_STATIC_LIBRARY_SUFFIX}"
                )
                if (CMAKE_VERSION VERSION_LESS 3.24)
                    target_link_options(reflectcpp PRIVATE "/WHOLEARCHIVE:${_AVRO_STATIC_LIB}")
                endif ()
            else()
                target_link_libraries(reflectcpp PUBLIC "${_AVRO_STATIC_LIB}")
            endif()
        else ()
            target_link_libraries(reflectcpp PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/libavro${CMAKE_STATIC_LIBRARY_SUFFIX}")
        endif ()
    else ()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(avro REQUIRED IMPORTED_TARGET avro-c)
        target_link_libraries(reflectcpp PUBLIC PkgConfig::avro)
    endif ()
    target_link_libraries(reflectcpp PRIVATE jansson::jansson)
endif ()

if (REFLECTCPP_BSON OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_bson.cpp
    )
    if (NOT TARGET bson::static AND NOT TARGET bson::shared)
        find_package(bson CONFIG REQUIRED)
    endif ()
    target_link_libraries(reflectcpp PUBLIC $<IF:$<TARGET_EXISTS:bson::static>,bson::static,bson::shared>)
endif ()

if (REFLECTCPP_CAPNPROTO OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_capnproto.cpp
    )
    if (NOT TARGET CapnProto::capnp)
        find_package(CapnProto CONFIG REQUIRED)
    endif ()
    set(CAPNPC_LIB CapnProto::capnpc)
    if (NOT TARGET CapnProto::capnpc)
      # in some old versions, there is no alias target CapnProto::capnpc, fallback to capnc
      set(CAPNPC_LIB capnpc)
    endif()
    target_link_libraries(reflectcpp PUBLIC CapnProto::kj CapnProto::capnp ${CAPNPC_LIB} CapnProto::kj-gzip)
endif ()

if (REFLECTCPP_CBOR OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_cbor.cpp
    )
    if (NOT TARGET jsoncons::jsoncons AND NOT TARGET jsoncons)
        find_package(jsoncons CONFIG REQUIRED)
    endif ()
    if (TARGET jsoncons::jsoncons)
        target_link_libraries(reflectcpp PUBLIC jsoncons::jsoncons)
    elseif (TARGET jsoncons)
        target_link_libraries(reflectcpp PUBLIC jsoncons)
    elseif (DEFINED jsoncons_INCLUDE_DIRS AND NOT "${jsoncons_INCLUDE_DIRS}" STREQUAL "")
        foreach (_rfl_jsoncons_inc IN LISTS jsoncons_INCLUDE_DIRS)
            target_include_directories(reflectcpp SYSTEM PUBLIC "$<BUILD_INTERFACE:${_rfl_jsoncons_inc}>")
        endforeach ()
    endif ()
endif ()

if (REFLECTCPP_CEREAL OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
	src/reflectcpp_cereal.cpp
    )
    if (NOT TARGET cereal::cereal)
	find_package(cereal CONFIG REQUIRED)
    endif ()
    target_link_libraries(reflectcpp PUBLIC cereal::cereal)
endif()

if (REFLECTCPP_CSV OR REFLECTCPP_CHECK_HEADERS)
    if (NOT TARGET Arrow)
        find_package(Arrow CONFIG REQUIRED)
    endif()
    if (REFLECTCPP_USE_VCPKG OR VCPKG_TOOLCHAIN)
        target_link_libraries(reflectcpp PUBLIC "$<IF:$<BOOL:${ARROW_BUILD_STATIC}>,Arrow::arrow_static,Arrow::arrow_shared>")
    else()
        target_link_libraries(reflectcpp PUBLIC "arrow::arrow")
    endif()
endif ()

if (REFLECTCPP_FLEXBUFFERS OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_flexbuf.cpp
    )
    if (NOT TARGET flatbuffers::flatbuffers AND NOT TARGET flatbuffers)
        find_package(flatbuffers CONFIG REQUIRED)
    endif ()
    if (TARGET flatbuffers::flatbuffers)
        target_link_libraries(reflectcpp PUBLIC flatbuffers::flatbuffers)
    else ()
        target_link_libraries(reflectcpp PUBLIC flatbuffers)
    endif ()
endif ()

if (REFLECTCPP_MSGPACK OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_msgpack.cpp
    )
    if (NOT TARGET msgpack-c AND NOT TARGET msgpackc)
        find_package(msgpack-c CONFIG REQUIRED NAMES msgpack msgpack-c msgpackc)
    endif()
    target_link_libraries(reflectcpp PUBLIC $<IF:$<TARGET_EXISTS:msgpack-c>,msgpack-c,$<IF:$<TARGET_EXISTS:msgpackc>,msgpackc,msgpack-c>>)
endif ()

if (REFLECTCPP_PARQUET OR REFLECTCPP_CHECK_HEADERS)
    if (NOT TARGET Arrow)
        find_package(Arrow CONFIG REQUIRED)
    endif()
    if (REFLECTCPP_USE_VCPKG OR VCPKG_TOOLCHAIN)
        if (NOT TARGET Parquet)
            find_package(Parquet CONFIG REQUIRED)
        endif()
        target_link_libraries(reflectcpp PUBLIC "$<IF:$<BOOL:${ARROW_BUILD_STATIC}>,Arrow::arrow_static,Arrow::arrow_shared>")
        target_link_libraries(reflectcpp PUBLIC "$<IF:$<BOOL:${ARROW_BUILD_STATIC}>,Parquet::parquet_static,Parquet::parquet_shared>")
    else()
        target_link_libraries(reflectcpp PUBLIC "arrow::arrow")
    endif()
endif ()

if (REFLECTCPP_TOML OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_toml.cpp
    )
    if (NOT TARGET tomlplusplus::tomlplusplus)
        find_package(tomlplusplus REQUIRED)
    endif ()
    target_link_libraries(reflectcpp PUBLIC tomlplusplus::tomlplusplus)
endif()

if (REFLECTCPP_UBJSON OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_ubjson.cpp
    )
    if (NOT TARGET jsoncons::jsoncons AND NOT TARGET jsoncons)
        find_package(jsoncons CONFIG REQUIRED)
    endif ()
    if (TARGET jsoncons::jsoncons)
        target_link_libraries(reflectcpp PUBLIC jsoncons::jsoncons)
    elseif (TARGET jsoncons)
        target_link_libraries(reflectcpp PUBLIC jsoncons)
    elseif (DEFINED jsoncons_INCLUDE_DIRS AND NOT "${jsoncons_INCLUDE_DIRS}" STREQUAL "")
        foreach (_rfl_jsoncons_inc IN LISTS jsoncons_INCLUDE_DIRS)
            target_include_directories(reflectcpp SYSTEM PUBLIC "$<BUILD_INTERFACE:${_rfl_jsoncons_inc}>")
        endforeach ()
    endif ()
endif ()

if (REFLECTCPP_XML OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_xml.cpp
    )
    if (NOT TARGET pugixml::pugixml AND NOT TARGET pugixml)
        find_package(pugixml CONFIG REQUIRED)
    endif ()
    if (TARGET pugixml::pugixml)
        set(_rfl_pugixml_target pugixml::pugixml)
    else ()
        set(_rfl_pugixml_target pugixml)
    endif ()
    target_link_libraries(reflectcpp PUBLIC ${_rfl_pugixml_target})
    if (NOT _REFLECTCPP_IS_TOP_LEVEL AND NOT REFLECTCPP_STRICT_WARNINGS)
        # Read-only walk over non-IMPORTED (e.g. FetchContent) pugixml targets
        # so subproject builds propagate pugixml headers as SYSTEM on reflectcpp
        # without mutating parent-owned pugixml targets.
        set(_rfl_pugi_queue "${_rfl_pugixml_target}")
        set(_rfl_pugi_visited "")
        while (_rfl_pugi_queue)
            list(POP_FRONT _rfl_pugi_queue _rfl_pugi_t)
            if (NOT TARGET "${_rfl_pugi_t}")
                continue()
            endif ()
            get_target_property(_rfl_pugi_aliased "${_rfl_pugi_t}" ALIASED_TARGET)
            if (_rfl_pugi_aliased)
                set(_rfl_pugi_t "${_rfl_pugi_aliased}")
            endif ()
            if ("${_rfl_pugi_t}" IN_LIST _rfl_pugi_visited)
                continue()
            endif ()
            list(APPEND _rfl_pugi_visited "${_rfl_pugi_t}")
            get_target_property(_rfl_pugi_imported "${_rfl_pugi_t}" IMPORTED)
            if (_rfl_pugi_imported)
                continue()
            endif ()
            get_target_property(_rfl_pugi_inc "${_rfl_pugi_t}" INTERFACE_INCLUDE_DIRECTORIES)
            if (_rfl_pugi_inc)
                foreach (_rfl_pugi_dir IN LISTS _rfl_pugi_inc)
                    target_include_directories(reflectcpp SYSTEM PUBLIC "$<BUILD_INTERFACE:${_rfl_pugi_dir}>")
                endforeach ()
            endif ()
            get_target_property(_rfl_pugi_links "${_rfl_pugi_t}" INTERFACE_LINK_LIBRARIES)
            if (_rfl_pugi_links)
                foreach (_rfl_pugi_dep IN LISTS _rfl_pugi_links)
                    if (TARGET "${_rfl_pugi_dep}")
                        list(APPEND _rfl_pugi_queue "${_rfl_pugi_dep}")
                    endif ()
                endforeach ()
            endif ()
        endwhile ()
    endif ()
endif ()

if (REFLECTCPP_YAML OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_yaml.cpp
    )
    if (NOT TARGET yaml-cpp::yaml-cpp AND NOT TARGET yaml-cpp)
        find_package(yaml-cpp CONFIG REQUIRED)
    endif ()
    if (TARGET yaml-cpp::yaml-cpp)
        target_link_libraries(reflectcpp PUBLIC yaml-cpp::yaml-cpp)
    else ()
        target_link_libraries(reflectcpp PUBLIC yaml-cpp)
    endif ()
endif ()

if (REFLECTCPP_BOOST_SERIALIZATION OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_boost_serialization.cpp
    )
    if (NOT TARGET Boost::serialization)
        find_package(Boost REQUIRED COMPONENTS serialization)
    endif ()
    target_link_libraries(reflectcpp PUBLIC Boost::serialization)
endif ()

if (REFLECTCPP_YAS OR REFLECTCPP_CHECK_HEADERS)
    list(APPEND REFLECT_CPP_SOURCES
        src/reflectcpp_yas.cpp
    )
    find_path(YAS_INCLUDE_DIRS "yas/abseil_types.hpp")
    target_include_directories(reflectcpp SYSTEM PRIVATE ${YAS_INCLUDE_DIRS})
endif ()

set_target_properties(reflectcpp PROPERTIES LINKER_LANGUAGE CXX)
target_sources(reflectcpp PRIVATE ${REFLECT_CPP_SOURCES})
target_precompile_headers(reflectcpp PRIVATE [["rfl.hpp"]] <iostream> <string> <functional>)

if (REFLECTCPP_BUILD_TESTS)
    add_library(reflectcpp_tests_crt INTERFACE)
    target_link_libraries(reflectcpp_tests_crt INTERFACE reflectcpp GTest::gtest_main)

    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    add_subdirectory(tests)
endif ()

if (REFLECTCPP_BUILD_BENCHMARKS)
    if (NOT TARGET benchmark::benchmark)
        find_package(benchmark CONFIG REQUIRED)
    endif ()
    if (NOT TARGET simdjson::simdjson)
        find_package(simdjson CONFIG REQUIRED)
    endif ()
    target_link_libraries(reflectcpp PUBLIC benchmark::benchmark simdjson::simdjson)
    add_subdirectory(benchmarks)
endif ()

if(REFLECTCPP_CHECK_HEADERS)
    file(GLOB_RECURSE PROJECT_HEADERS "include/*.hpp")

    set(TEST_DIR "${CMAKE_CURRENT_BINARY_DIR}/self_contained_tests")
    file(MAKE_DIRECTORY "${TEST_DIR}")

    foreach(HEADER_FILE ${PROJECT_HEADERS})
        if(NOT HEADER_FILE MATCHES "thirdparty")
            string(MAKE_C_IDENTIFIER ${HEADER_FILE} HEADER_NAME)
            set(TEST_SOURCE_FILE "${TEST_DIR}/test_${HEADER_NAME}.cpp")

            file(GENERATE
                OUTPUT ${TEST_SOURCE_FILE}
                CONTENT "#include \"${HEADER_FILE}\"\n"
            )

            add_library(check_header_${HEADER_NAME} "${TEST_SOURCE_FILE}")

            target_include_directories(check_header_${HEADER_NAME} PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}
                ${ADDITIONAL_INCLUDE_DIRS}
            )

            add_custom_target(check_${HEADER_NAME} ALL DEPENDS check_header_${HEADER_NAME})
        endif()
    endforeach()
endif()

if (REFLECTCPP_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    configure_package_config_file(reflectcpp-config.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/reflectcpp-config.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/reflectcpp
    )
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/reflectcpp-version.cmake
        COMPATIBILITY SameMinorVersion
    )

    install(
        FILES
            "${CMAKE_CURRENT_BINARY_DIR}/reflectcpp-config.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/reflectcpp-version.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/reflectcpp"
    )

    if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.23)
        file(GLOB_RECURSE RFL_HEADERS RELATIVE ${CMAKE_CURRENT_LIST_DIR} "${CMAKE_CURRENT_LIST_DIR}/include/*" )

        target_sources(reflectcpp
            PUBLIC
            FILE_SET reflectcpp_headers
            TYPE HEADERS
            BASE_DIRS $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
            FILES ${RFL_HEADERS}
        )

        install(
            TARGETS reflectcpp
            EXPORT reflectcpp-exports
            FILE_SET reflectcpp_headers DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        )
    else ()
        install(
            TARGETS reflectcpp
            EXPORT reflectcpp-exports
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        )

        install(
            DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        )
    endif ()

    install(
        TARGETS reflectcpp_headers
        EXPORT reflectcpp-exports
    )

    install(
        EXPORT reflectcpp-exports
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/reflectcpp
        NAMESPACE reflectcpp::
    )
endif ()

if (_REFLECTCPP_IS_TOP_LEVEL)
    # Set general package information
    set(CPACK_PACKAGE_NAME "reflectcpp")
    set(CPACK_PACKAGE_VENDOR "Reflect C++ Team")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Reflect C++ library")
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
    set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
    set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR})
    set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH})
    set(CPACK_PACKAGE_CONTACT "maintainer@reflectcpp.org")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    set(CPACK_PACKAGE_DESCRIPTION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/README.md")

    # Configure generators
    set(CPACK_GENERATOR "TGZ;RPM;DEB")

    # DEB specific configuration
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    # Fix maintainer information - ensure both are set consistently
    set(CPACK_PACKAGE_CONTACT "maintainer@reflectcpp.org")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "maintainer@reflectcpp.org")
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "")

    # RPM specific configuration
    set(CPACK_RPM_PACKAGE_REQUIRES "")
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_PACKAGE_LICENSE "MIT")
    set(CPACK_RPM_PACKAGE_LICENSE "MIT")
    set(CPACK_RPM_PACKAGE_URL "https://munich-data-engineering.github.io/reflect-cpp")

    include(CPack)

    if (ament_cmake_FOUND)
        ament_package()
    endif()
endif ()


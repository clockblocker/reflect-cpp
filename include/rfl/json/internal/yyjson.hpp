#ifndef RFL_JSON_INTERNAL_YYJSON_HPP_
#define RFL_JSON_INTERNAL_YYJSON_HPP_

#if defined(REFLECTCPP_YYJSON_HIDDEN) && !defined(yyjson_api)
#if !defined(__CUDACC__) && (defined(__GNUC__) || defined(__clang__))
#define yyjson_api __attribute__((visibility("hidden")))
#else
#define yyjson_api
#endif
#endif

#if defined(REFLECTCPP_USE_BUNDLED_YYJSON)
#if REFLECTCPP_USE_BUNDLED_YYJSON
#include "../../thirdparty/yyjson.h"
#else
#include <yyjson.h>
#endif
#elif __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../../thirdparty/yyjson.h"
#endif

#endif

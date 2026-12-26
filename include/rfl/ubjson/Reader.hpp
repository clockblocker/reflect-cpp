#ifndef RFL_UBJSON_READER_HPP_
#define RFL_UBJSON_READER_HPP_

#include <exception>

#include "../Result.hpp"
#include "../internal/jsoncons_reader.hpp"

namespace rfl::ubjson {

namespace detail {

struct UBJSONInputArray {
  jsoncons::json* val_;
};

struct UBJSONInputObject {
  jsoncons::json* val_;
};

struct UBJSONInputVar {
  jsoncons::json* val_;
};

}  // namespace detail

/// Reader class for deserializing UBJSON (Universal Binary JSON) data.
class Reader : public internal::JsonconsReaderBase<
                   detail::UBJSONInputArray, detail::UBJSONInputObject,
                   detail::UBJSONInputVar,
                   /*SupportBitset=*/false,
                   /*AllowArrayFallbackForBytes=*/true,
                   /*UseDoubleFloatErrorMsg=*/false> {
 public:
  using UBJSONInputArray = detail::UBJSONInputArray;
  using UBJSONInputObject = detail::UBJSONInputObject;
  using UBJSONInputVar = detail::UBJSONInputVar;

  Reader() = default;
  ~Reader() = default;

  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType var) { T::from_ubjson_obj(var); });

  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType& _var) const noexcept {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      return T::from_ubjson_obj(_var);
    } catch (std::exception& e) {
      return error(e.what());
    }
#else
    return T::from_ubjson_obj(_var);
#endif
  }
};

}  // namespace rfl::ubjson

#endif

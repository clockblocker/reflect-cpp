#ifndef RFL_CBOR_READER_HPP_
#define RFL_CBOR_READER_HPP_

#include <exception>

#include "../Result.hpp"
#include "../internal/jsoncons_reader.hpp"

namespace rfl::cbor {

namespace detail {

struct CBORInputArray {
  jsoncons::json* val_;
};

struct CBORInputObject {
  jsoncons::json* val_;
};

struct CBORInputVar {
  jsoncons::json* val_;
};

}  // namespace detail

/// Reader class for deserializing CBOR (Concise Binary Object Representation)
/// data.
class Reader : public internal::JsonconsReaderBase<
                   detail::CBORInputArray, detail::CBORInputObject,
                   detail::CBORInputVar,
                   /*SupportBitset=*/true,
                   /*AllowArrayFallbackForBytes=*/false,
                   /*UseDoubleFloatErrorMsg=*/true> {
 public:
  using CBORInputArray = detail::CBORInputArray;
  using CBORInputObject = detail::CBORInputObject;
  using CBORInputVar = detail::CBORInputVar;

  Reader() = default;
  ~Reader() = default;

  /// Compile-time flag indicating whether type T has a custom constructor from
  /// CBOR (`T::from_cbor_obj(var)`).
  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType var) { T::from_cbor_obj(var); });

  /// Uses a type's custom constructor to deserialize from CBOR.
  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType& _var) const noexcept {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
      return T::from_cbor_obj(_var);
    } catch (std::exception& e) {
      return error(e.what());
    }
#else
    return T::from_cbor_obj(_var);
#endif
  }
};

}  // namespace rfl::cbor

#endif

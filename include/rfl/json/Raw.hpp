#ifndef RFL_JSON_RAW_HPP_
#define RFL_JSON_RAW_HPP_

#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Generic.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../common.hpp"
#include "../generic/PtrReader.hpp"
#include "../generic/Reader.hpp"
#include "../generic/Writer.hpp"
#include "../parsing/AreReaderAndWriter.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/schema/Type.hpp"
#include "Reader.hpp"
#include "Writer.hpp"

namespace rfl::json {

/// Holds a raw JSON value for passthrough serialization and deserialization
/// without converting into intermediate C++ structures.
///
/// Note on reading vs. writing:
/// - Writing emits the stored JSON text verbatim via `yyjson_mut_rawncpy`
///   without re-parsing. Construct with `Raw::from_string()` so malformed or
///   non-RFC-8259 JSON is rejected up front, or use `Raw::from_trusted_string()`
///   only for already-validated JSON text (e.g., output of `rfl::json::write`).
/// - Reading captures the parsed yyjson subtree via `yyjson_val_write_opts` with
///   strict RFC 8259 formatting (flag 0), which canonicalizes whitespace and
///   rejects non-standard values such as `NaN`/`Infinity`. Pass
///   `YYJSON_READ_BIGNUM_AS_RAW` to `rfl::json::read` if you need integers
///   wider than 64 bits preserved verbatim.
class RFL_API Raw {
 public:
  Raw() = default;

  /// Validates that `_str` contains a single strict RFC 8259 JSON value and
  /// constructs a `Raw` holding `_str` verbatim.
  static Result<Raw> from_string(std::string_view _str);

  /// Constructs a `Raw` from pre-validated JSON text without re-parsing.
  /// Empty input becomes `"null"`. Caller must guarantee `_value` is valid
  /// RFC 8259 JSON with no embedded NUL bytes.
  static Raw from_trusted_string(const std::string_view _value) {
    return Raw(_value.empty() ? std::string("null") : std::string(_value));
  }

  template <class T>
    requires std::is_same_v<T, std::string>
  static Raw from_trusted_string(T&& _value) {
    return Raw(_value.empty() ? std::string("null") : std::move(_value));
  }

  const std::string& str() const noexcept { return value_; }

  const std::string& value() const noexcept { return value_; }

  const std::string& get() const noexcept { return value_; }

  const std::string& operator*() const noexcept { return value_; }

  const std::string& operator()() const noexcept { return value_; }

  const char* c_str() const noexcept { return value_.c_str(); }

  bool operator==(const Raw&) const = default;

  static Result<Raw> from_json_obj(const Reader::YYJSONInputVar& _var);

  /// Parses the stored raw JSON text into an `rfl::Generic`.
  Result<Generic> to_generic() const;

  /// Serializes an `rfl::Generic` into an `rfl::json::Raw`.
  static Result<Raw> from_generic(const Generic& _g) noexcept;

 private:
  explicit Raw(std::string _value) : value_(std::move(_value)) {}

  std::string value_{"null"};
};

}  // namespace rfl::json

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
  requires AreReaderAndWriter<R, W, json::Raw>
struct Parser<R, W, json::Raw, ProcessorsType> {
  static_assert(
      always_false_v<R>,
      "rfl::json::Raw is only supported with rfl::json and rfl::Generic.");
};

template <class ProcessorsType>
  requires AreReaderAndWriter<json::Reader, json::Writer, json::Raw>
struct Parser<json::Reader, json::Writer, json::Raw, ProcessorsType> {
 public:
  using InputVarType = typename json::Reader::InputVarType;
  using ParentType = Parent<json::Writer>;

  static Result<json::Raw> read(const json::Reader& _r,
                                const InputVarType& _var) noexcept {
    return _r.template use_custom_constructor<json::Raw>(_var);
  }

  template <class P>
  static void write(const json::Writer& _w, const json::Raw& _raw,
                    const P& _parent) {
    using Type = std::remove_cvref_t<P>;
    if constexpr (std::is_same_v<Type, typename ParentType::Array>) {
      _w.add_raw_to_array(_raw.str(), _parent.arr_);
    } else if constexpr (std::is_same_v<Type, typename ParentType::Object>) {
      _w.add_raw_to_object(_parent.name_, _raw.str(), _parent.obj_);
    } else if constexpr (std::is_same_v<Type, typename ParentType::Root>) {
      _w.raw_as_root(_raw.str());
    } else {
      static_assert(always_false_v<Type>, "Unsupported parent type.");
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return Parser<json::Reader, json::Writer, Generic,
                  ProcessorsType>::to_schema(_definitions);
  }
};

template <class ProcessorsType>
  requires AreReaderAndWriter<generic::Reader, generic::Writer, json::Raw>
struct Parser<generic::Reader, generic::Writer, json::Raw, ProcessorsType> {
 public:
  using InputVarType = typename generic::Reader::InputVarType;

  static Result<json::Raw> read(const generic::Reader&,
                                const InputVarType& _var) noexcept {
    return json::Raw::from_generic(_var);
  }

  template <class P>
  static void write(const generic::Writer& _w, const json::Raw& _raw,
                    const P& _parent) {
    const auto g = _raw.to_generic().value();
    Parser<generic::Reader, generic::Writer, Generic, ProcessorsType>::write(
        _w, g, _parent);
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return Parser<generic::Reader, generic::Writer, Generic,
                  ProcessorsType>::to_schema(_definitions);
  }
};

template <class ProcessorsType>
  requires AreReaderAndWriter<internal::generic::PtrReader, generic::Writer,
                              json::Raw>
struct Parser<internal::generic::PtrReader, generic::Writer, json::Raw,
              ProcessorsType> {
 public:
  using InputVarType = typename internal::generic::PtrReader::InputVarType;

  static Result<json::Raw> read(const internal::generic::PtrReader&,
                                const InputVarType& _var) noexcept {
    if (!_var) {
      return error("Cannot construct rfl::json::Raw from null Generic value.");
    }
    return json::Raw::from_generic(*_var);
  }

  template <class P>
  static void write(const generic::Writer& _w, const json::Raw& _raw,
                    const P& _parent) {
    const auto g = _raw.to_generic().value();
    Parser<generic::Reader, generic::Writer, Generic, ProcessorsType>::write(
        _w, g, _parent);
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return Parser<generic::Reader, generic::Writer, Generic,
                  ProcessorsType>::to_schema(_definitions);
  }
};

}  // namespace rfl::parsing

#endif

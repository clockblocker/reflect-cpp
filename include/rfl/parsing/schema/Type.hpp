#ifndef RFL_PARSING_SCHEMA_TYPE_HPP_
#define RFL_PARSING_SCHEMA_TYPE_HPP_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../Generic.hpp"
#include "../../Object.hpp"
#include "../../Ref.hpp"
#include "../../Variant.hpp"
#include "../../common.hpp"
#include "ValidationType.hpp"

namespace rfl::parsing::schema {

struct RFL_API Type {
  struct Any {};

  struct Boolean {};

  struct Bytestring {};

  struct Vectorstring {};

  struct Int32 {};

  struct Int64 {
    bool as_string_ = false;
  };

  struct UInt32 {};

  struct UInt64 {
    bool as_string_ = false;
  };

  struct Integer {};

  struct BoundedInteger {
    std::int64_t minimum_;
    std::uint64_t maximum_;
  };

  struct Float {};

  struct Double {};

  struct String {};

  struct AnyOf {
    std::vector<Type> types_;
    /// True if a value may match only one of the types: always for a tagged
    /// union, whose alternatives differ in their tag, and for other variants
    /// when the VariantsAsOneOf processor is passed. JSON schema emits these
    /// as oneOf instead of anyOf.
    bool mutually_exclusive_ = false;
  };

  struct Deprecated {
    std::string deprecation_message_;
    /// Empty optional means no description was provided (e.g. out-of-band
    /// `rfl::FieldMeta` with only `deprecation_message`), whereas an engaged
    /// empty string preserves existing `rfl::Deprecated<"msg", "", T>` output.
    std::optional<std::string> description_;
    Ref<Type> type_;
  };

  struct Description {
    std::string description_;
    Ref<Type> type_;
  };

  struct FixedSizeTypedArray {
    size_t size_;
    Ref<Type> type_;
  };

  /// All values are assumed to be required unless explicitly stated otherwise
  /// using this or the Optional wrapper.
  struct DefaultVal {
    Ref<Type> type_;
    /// Empty when no default could be produced (distinct from "null").
    std::optional<Generic> default_value_;
  };

  struct DescribedLiteral {
    struct ValueWithDescription {
      std::string value_;
      std::string description_;
    };
    std::vector<ValueWithDescription> values_;
  };

  struct Literal {
    std::vector<std::string> values_;
  };

  struct Object {
    rfl::Object<Type> types_;
    rfl::Variant<std::shared_ptr<Type>, bool> additional_properties_;
    /// True when `rfl::NoOptionals` makes non-`DefaultVal` optional/nullable
    /// fields mandatory on the wire.
    bool all_required_ = false;
  };

  /// Marks a field as omittable on the wire without widening its value type
  /// to accept `null` (produced by `rfl::Omittable<T>` / `rfl::Partial<T>`).
  struct Omittable {
    Ref<Type> type_;
  };

  /// All values are assumed to be required unless explicitly stated otherwise
  /// using this wrapper, Omittable, or the DefaultVal wrapper.
  struct Optional {
    Ref<Type> type_;
  };

  /// Marks a field as required on the wire independently of whether its inner
  /// type is nullable (produced by `rfl::Present<T>` / `rfl::Required<T>`).
  struct Present {
    Ref<Type> type_;
  };

  /// The is necessary to resolve circular definitions. Refers to something in
  /// Definitions.
  struct Reference {
    std::string name_;
  };

  // A map with key type string.
  struct StringMap {
    Ref<Type> value_type_;
  };

  struct Tuple {
    std::vector<Type> types_;
  };

  struct TypedArray {
    Ref<Type> type_;
  };

  struct Validated {
    Ref<Type> type_;
    ValidationType validation_;
  };

  using VariantType =
      rfl::Variant<Any, Boolean, Bytestring, Vectorstring, Int32, Int64, UInt32,
                   UInt64, Integer, BoundedInteger, Float, Double, String,
                   AnyOf, DefaultVal, Deprecated, Description, DescribedLiteral,
                   FixedSizeTypedArray, Literal, Object, Omittable, Optional,
                   Present, Reference, StringMap, Tuple, TypedArray, Validated>;

  /**
   * @brief Default constructor.
   */
  Type();

  /**
   * @brief Constructor.
   *
   * @param _variant The variant to use.
   */
  Type(const VariantType& _variant);

  /**
   * @brief Move constructor from a variant.
   *
   * @param _variant The variant to move from.
   */
  Type(VariantType&& _variant) noexcept;

  /// Out-of-line per-alternative constructors so callers constructing
  /// `Type{Type::Foo{...}}` do not instantiate `Variant<25>` constructors or
  /// `~Variant<25>()` inline in every `to_schema` translation unit.
  Type(Any _v) noexcept;
  Type(Boolean _v) noexcept;
  Type(Bytestring _v) noexcept;
  Type(Vectorstring _v) noexcept;
  Type(Int32 _v) noexcept;
  Type(Int64 _v) noexcept;
  Type(UInt32 _v) noexcept;
  Type(UInt64 _v) noexcept;
  Type(Integer _v) noexcept;
  Type(BoundedInteger _v) noexcept;
  Type(Float _v) noexcept;
  Type(Double _v) noexcept;
  Type(String _v) noexcept;
  Type(AnyOf _v);
  Type(DefaultVal _v);
  Type(Deprecated _v);
  Type(Description _v);
  Type(DescribedLiteral _v);
  Type(FixedSizeTypedArray _v);
  Type(Literal _v);
  Type(Object _v);
  Type(Omittable _v);
  Type(Optional _v);
  Type(Present _v);
  Type(Reference _v);
  Type(StringMap _v);
  Type(Tuple _v);
  Type(TypedArray _v);
  Type(Validated _v);

  /**
   * @brief Copy constructor.
   */
  Type(const Type& _other);

  /**
   * @brief Move constructor.
   */
  Type(Type&& _other) noexcept;

  /**
   * @brief Destructor.
   */
  ~Type();

  /**
   * @brief Copy assignment operator.
   */
  Type& operator=(const Type& _other);

  /**
   * @brief Move assignment operator.
   */
  Type& operator=(Type&& _other) noexcept;

  /// A type can be determined to be any of the above.
  VariantType variant_;
};

/// Sets the default value of the DefaultVal node in `_schema`.
RFL_API void set_default_value(Generic _default, Type* _schema);

/// Wraps `_inner` in a `Type::Description` node.
RFL_API Type wrap_description(Type _inner, std::string _description);

/// Wraps `_inner` in a `Type::Deprecated` node.
RFL_API Type wrap_deprecated(Type _inner, std::string _deprecation_message,
                             std::optional<std::string> _description);

/// Wraps `_inner` in a `Type::DefaultVal` node with an optional default value.
RFL_API Type wrap_default_val(Type _inner,
                              std::optional<Generic> _default_value);

}  // namespace rfl::parsing::schema

#endif

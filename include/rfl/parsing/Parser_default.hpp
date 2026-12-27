#ifndef RFL_PARSING_PARSER_DEFAULT_HPP_
#define RFL_PARSING_PARSER_DEFAULT_HPP_

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Generic.hpp"
#include "../Processors.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/HasFromReflectionMethod.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/has_reflection_method_v.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/is_validator.hpp"
#include "../internal/metadata_fwd.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/ptr_cast.hpp"
#include "../internal/ptr_named_tuple_t.hpp"
#include "../internal/to_ptr_named_tuple.hpp"
#include "../to_view.hpp"
#include "AreReaderAndWriter.hpp"
#include "EffectGuard.hpp"
#include "MapParser.hpp"
#include "Parent.hpp"
#include "ReadOwnership.hpp"
#include "RecordPolicy.hpp"
#include "RecordSlots.hpp"
#include "read_and_wrap.hpp"
#include "ParserArray.hpp"
#include "ParserAtomic.hpp"
#include "ParserAtomicFlag.hpp"
#include "ParserBasicType.hpp"
#include "ParserBox.hpp"
#include "ParserBytestring.hpp"
#include "ParserCArray.hpp"
#include "ParserCommented.hpp"
#include "ParserDefaultVal.hpp"
#include "ParserDuration.hpp"
#include "ParserEnum.hpp"
#include "ParserExpected.hpp"
#include "ParserFilepath.hpp"
#include "ParserGeneric.hpp"
#include "ParserLiteral.hpp"
#include "ParserOptional.hpp"
#include "ParserPair.hpp"
#include "ParserPtr.hpp"
#include "ParserRef.hpp"
#include "ParserReferenceWrapper.hpp"
#include "ParserResult.hpp"
#include "ParserRflArray.hpp"
#include "ParserRflTuple.hpp"
#include "ParserRflVariant.hpp"
#include "ParserSharedPtr.hpp"
#include "ParserSkip.hpp"
#include "ParserSpan.hpp"
#include "ParserStringView.hpp"
#include "ParserTaggedUnion.hpp"
#include "ParserTimePoint.hpp"
#include "ParserTuple.hpp"
#include "ParserUniquePtr.hpp"
#include "ParserVariant.hpp"
#include "ParserVectorstring.hpp"
#include "ParserWString.hpp"
#include "Parser_base.hpp"
#include "VectorParser.hpp"
#include "call_destructors_where_necessary.hpp"
#include "is_string_map.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

/// Default case - anything that cannot be explicitly matched.
template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, T>
struct Parser {
 public:
  using DefaultDispatch = Parser<R, W, T, ProcessorsType>;
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /// Conservative compile-time token mask matching `Parser::read()` dispatch
  /// 1:1. Returns `TokMask::kAny` for any unproven, exotic, or custom-handled
  /// conversion so untagged variant filtering never alters first-success order.
  template <int Depth = 0>
  static consteval std::uint8_t expected_tok_mask() noexcept {
    using U = std::remove_cvref_t<T>;
    using TM = detail::TokMask;
    if constexpr (Depth >= 8 || std::is_same_v<U, Generic>) {
      return TM::kAny;
    } else if constexpr (internal::is_basic_type_v<T>) {
      if constexpr (std::is_same_v<U, bool>) {
        return TM::kBool;
      } else if constexpr (std::is_integral_v<U> && !std::is_same_v<U, char> &&
                           !std::is_same_v<U, wchar_t> &&
                           !std::is_same_v<U, char8_t> &&
                           !std::is_same_v<U, char16_t> &&
                           !std::is_same_v<U, char32_t>) {
        return TM::kInt;
      } else if constexpr (std::is_floating_point_v<U>) {
        return static_cast<std::uint8_t>(TM::kInt | TM::kFloat);
      } else if constexpr (std::is_same_v<U, std::string>) {
        return TM::kString;
      } else {
        return TM::kAny;
      }
    } else if constexpr (is_bytestring_v<T> || is_vectorstring_v<T>) {
      return TM::kString;
    } else if constexpr (is_string_map_v<T>) {
      return TM::kObject;
    } else if constexpr (is_vector_like_v<T>) {
      if constexpr (is_forward_list<U>()) {
        return detail::variant_expected_tok_mask<
            R, W, std::vector<typename U::value_type>, ProcessorsType,
            Depth + 1>();
      } else {
        return detail::treat_as_map<T, ProcessorsType>() ? TM::kObject
                                                         : TM::kArray;
      }
    } else if constexpr (is_shared_ptr_v<T> || is_unique_ptr_v<T>) {
      return static_cast<std::uint8_t>(
          TM::kNull |
          detail::variant_expected_tok_mask<R, W, typename U::element_type,
                                            ProcessorsType, Depth + 1>());
    } else if constexpr (is_optional_v<T>) {
      return static_cast<std::uint8_t>(
          TM::kNull |
          detail::variant_expected_tok_mask<R, W, typename U::value_type,
                                            ProcessorsType, Depth + 1>());
    } else if constexpr (is_box_v<T>) {
      return detail::variant_expected_tok_mask<
          R, W, typename is_box<U>::element_type, ProcessorsType, Depth + 1>();
    } else if constexpr (is_ref_v<T>) {
      return detail::variant_expected_tok_mask<
          R, W, typename is_ref<U>::element_type, ProcessorsType, Depth + 1>();
    } else if constexpr (is_array_v<T> || is_rfl_array_v<T>) {
      return TM::kArray;
    } else if constexpr (is_tuple_v<T> || is_rfl_tuple_v<T>) {
      return schemaful::IsSchemafulReader<R> ? TM::kAny : TM::kArray;
    } else if constexpr (is_pair_v<T>) {
      return detail::variant_expected_tok_mask<
          R, W, std::tuple<typename U::first_type, typename U::second_type>,
          ProcessorsType, Depth + 1>();
    } else if constexpr (is_variant_v<T> || is_rfl_variant_v<T> ||
                         is_tagged_union_v<T> || is_result_v<T> ||
                         is_expected_v<T> || is_duration_v<T> ||
                         is_filepath_v<T> ||
                         (is_skip_v<T> && !internal::has_read_reflector<T>) ||
                         is_span_v<T> || is_time_point_v<T> ||
                         is_reference_wrapper_v<T> || is_wstring_v<T> ||
                         is_string_view_v<T> || std::is_pointer_v<T> ||
                         is_c_array_v<T>) {
      return TM::kAny;
    } else if constexpr ((is_default_val_v<T> ||
                          internal::is_value_wrapper_v<T> ||
                          is_commented_v<T>) &&
                         !internal::has_read_reflector<T>) {
      if constexpr (requires { typename U::Type; }) {
        return detail::variant_expected_tok_mask<R, W, typename U::Type,
                                                 ProcessorsType, Depth + 1>();
      } else {
        return TM::kAny;
      }
    } else if constexpr (internal::enums::is_non_byte_enum<U>) {
      if constexpr (internal::has_read_reflector<U>) {
        if constexpr (requires { typename Reflector<U>::ReflType; }) {
          return detail::variant_expected_tok_mask<
              R, W, typename Reflector<U>::ReflType, ProcessorsType,
              Depth + 1>();
        } else {
          return TM::kAny;
        }
      } else if constexpr (internal::underlying_enums_v<ProcessorsType>) {
        return static_cast<std::uint8_t>(TM::kInt | TM::kBool);
      } else {
        return TM::kString;
      }
    } else if constexpr (internal::has_read_reflector<T>) {
      if constexpr (requires { typename Reflector<T>::ReflType; }) {
        return detail::variant_expected_tok_mask<
            R, W, typename Reflector<T>::ReflType, ProcessorsType, Depth + 1>();
      } else {
        return TM::kAny;
      }
    } else if constexpr ((schemaful::IsSchemafulReader<R> &&
                          internal::is_literal_v<T>) ||
                         R::template has_custom_constructor<T>) {
      return TM::kAny;
    } else if constexpr (internal::is_literal_v<T> &&
                         ParserLiteral<R, W, T, ProcessorsType>::
                             is_default_string_parser()) {
      return TM::kString;
    } else if constexpr (internal::has_reflection_type_v<T>) {
      return detail::variant_expected_tok_mask<
          R, W, std::remove_cvref_t<typename T::ReflectionType>, ProcessorsType,
          Depth + 1>();
    } else if constexpr (is_plain_aggregate_record()) {
      using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
      if constexpr (Policy::default_named_tuple_dispatch) {
        return Policy::no_field_names ? TM::kArray : TM::kObject;
      } else {
        return TM::kAny;
      }
    } else {
      return TM::kAny;
    }
  }

  /**
   * @brief Reads a value from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed value or an error.
   */
  static RFL_ALWAYS_INLINE auto read(const R& _r, const InputVarType& _var) {
    static_assert(!internal::no_duplicate_keys_v<ProcessorsType> ||
                      internal::reader_supports_no_duplicate_keys_v<R>,
                  "rfl::NoDuplicateKeys is not supported by this reader.");
    if constexpr (internal::is_basic_type_v<T>) {
      return ParserBasicType<R, W, T, Processors<>>::read(_r, _var);

    } else if constexpr (is_bytestring_v<T>) {
      return ParserBytestring<R, W, Processors<>>::read(_r, _var);

    } else if constexpr (is_vectorstring_v<T>) {
      return ParserVectorstring<R, W, Processors<>>::read(_r, _var);

    } else if constexpr (is_string_map_v<T>) {
      return MapParser<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_vector_like_v<T>) {
      return VectorParser<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_shared_ptr_v<T>) {
      return ParserSharedPtr<R, W, typename T::element_type,
                             ProcessorsType>::read(_r, _var);

    } else if constexpr (is_unique_ptr_v<T>) {
      return ParserUniquePtr<R, W, typename T::element_type,
                             ProcessorsType>::read(_r, _var);

    } else if constexpr (is_optional_v<T>) {
      return ParserOptional<R, W, typename std::remove_cvref_t<T>::value_type,
                            ProcessorsType>::read(_r, _var);

    } else if constexpr (is_box_v<T>) {
      using IsBox = is_box<std::remove_cvref_t<T>>;
      return ParserBox<R, W, typename IsBox::element_type, IsBox::copyability,
                       ProcessorsType>::read(_r, _var);

    } else if constexpr (is_ref_v<T>) {
      using IsRef = is_ref<std::remove_cvref_t<T>>;
      return ParserRef<R, W, typename IsRef::element_type,
                       ProcessorsType>::read(_r, _var);

    } else if constexpr (is_variant_v<T>) {
      return ParserVariant<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_rfl_variant_v<T>) {
      return ParserRflVariant<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_tagged_union_v<T>) {
      return ParserTaggedUnion<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_result_v<T>) {
      return ParserResult<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_expected_v<T>) {
      return ParserExpected<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_duration_v<T>) {
      using U = std::remove_cvref_t<T>;
      return ParserDuration<R, W, typename U::rep, typename U::period,
                            ProcessorsType>::read(_r, _var);

    } else if constexpr (is_filepath_v<T>) {
      return ParserFilepath<R, W, Processors<>>::read(_r, _var);

    } else if constexpr (is_skip_v<T> && !internal::has_read_reflector<T>) {
      using U = std::remove_cvref_t<T>;
      return ParserSkip<R, W, typename U::Type, U::skip_serialization_,
                        U::skip_deserialization_, ProcessorsType>::read(_r,
                                                                        _var);

    } else if constexpr (is_span_v<T>) {
      using SpanT = std::remove_cvref_t<T>;
      return ParserSpan<R, W, typename SpanT::element_type, SpanT::extent,
                        ProcessorsType>::read(_r, _var);

    } else if constexpr (is_time_point_v<T>) {
      return ParserTimePoint<R, W, typename std::remove_cvref_t<T>::duration,
                             Processors<>>::read(_r, _var);

    } else if constexpr (is_default_val_v<T> &&
                         !internal::has_read_reflector<T>) {
      return ParserDefaultVal<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (internal::is_value_wrapper_v<T> &&
                         !internal::has_read_reflector<T>) {
      using U = std::remove_cvref_t<T>;
      using Inner = std::remove_cvref_t<typename U::Type>;
      return read_and_wrap<U, Inner, R, W, ProcessorsType>(
          _r, _var, "Unknown exception while constructing wrapper.");

    } else if constexpr (is_reference_wrapper_v<T>) {
      return ParserReferenceWrapper<R, W, typename std::remove_cvref_t<T>::type,
                                    ProcessorsType>::read(_r, _var);

    } else if constexpr (is_array_v<T>) {
      using IsArray = is_array<T>;
      return ParserArray<R, W, typename IsArray::element_type, IsArray::size,
                         ProcessorsType>::read(_r, _var);

    } else if constexpr (is_rfl_array_v<T>) {
      return ParserRflArray<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_tuple_v<T>) {
      return ParserTuple<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_rfl_tuple_v<T>) {
      return ParserRflTuple<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_pair_v<T>) {
      return ParserPair<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (internal::enums::is_non_byte_enum<
                             std::remove_cvref_t<T>>) {
      return ParserEnum<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_wstring_v<T>) {
      return ParserWString<R, W, Processors<>>::read(_r, _var);

    } else if constexpr (is_string_view_v<T>) {
      return ParserStringView<R, W, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_commented_v<T> &&
                         !internal::has_read_reflector<T>) {
      return ParserCommented<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (std::is_pointer_v<T>) {
      return ParserPtr<R, W, std::remove_cvref_t<std::remove_pointer_t<T>>,
                       ProcessorsType>::read(_r, _var);

    } else if constexpr (is_c_array_v<T>) {
      using IsCArray = is_c_array<T>;
      return ParserCArray<R, W, typename IsCArray::element_type, IsCArray::size,
                          ProcessorsType>::read(_r, _var);

    } else if constexpr (internal::has_read_reflector<T>) {
      const auto wrap_in_t = [&_r](auto&& _named_tuple) -> Result<T> {
        if (!guard_observable_effect(_r)) [[unlikely]] {
          return error("Could not parse document.");
        }
        try {
          using NT = decltype(_named_tuple);
          return Reflector<T>::to(std::forward<NT>(_named_tuple));
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception in Reflector::to.");
        }
      };
      using Repr = Parser<R, W, typename Reflector<T>::ReflType, ProcessorsType>;
      return read_representation<Repr, ProcessorsType>(_r, _var, wrap_in_t);

    } else if constexpr (schemaful::IsSchemafulReader<R> &&
                         internal::is_literal_v<T>) {
      return _r.template to_basic_type<T>(_var);

    } else if constexpr (R::template has_custom_constructor<T>) {
      if (!guard_observable_effect(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      return _r.template use_custom_constructor<T>(_var);

    } else if constexpr (internal::is_literal_v<T>) {
      return ParserLiteral<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, Generic>) {
      return ParserGeneric<R, W, ProcessorsType>::read(_r, _var);

    } else {
      if constexpr (requires { R::PullSource::template obsolete_hook<T>; })
        static_assert(!R::PullSource::template obsolete_hook<T>,
                      "from_json_obj is no longer called. Use rfl::Reflector<T> "
                      "or an explicit rfl::json::read_document operation.");
      if constexpr (internal::has_reflection_type_v<T>) {
        using ReflectionType = std::remove_cvref_t<typename T::ReflectionType>;
        const auto wrap_in_t = [&_r](auto&& _named_tuple) -> Result<T> {
          (void)_r;
          try {
            using NT = decltype(_named_tuple);
            if constexpr (internal::HasFromReflectionMethod<T>) {
              if (!guard_observable_effect(_r)) [[unlikely]] {
                return error("Could not parse document.");
              }
              return T::from_reflection(std::forward<NT>(_named_tuple));
            } else if constexpr (internal::is_literal_v<T>) {
              // Unlike the constructor, from_string does not throw when the
              // string is not one of the literal's values.
              return T::from_string(_named_tuple);
            } else if constexpr (internal::is_validator_v<T>) {
              if constexpr (!is_pure_validator_constraints_v<T>) {
                if (!guard_observable_effect(_r)) [[unlikely]] {
                  return error("Could not parse document.");
                }
              }
              // Unlike the constructor, from_value does not throw when the
              // validation fails, which makes failing much cheaper.
              return T::from_value(std::forward<NT>(_named_tuple));
            } else {
              if (!guard_observable_effect(_r)) [[unlikely]] {
                return error("Could not parse document.");
              }
              return T{std::forward<NT>(_named_tuple)};
            }
          } catch (const std::exception& e) {
            return error(e.what());
          } catch (...) {
            return error("Unknown exception while constructing reflected type.");
          }
        };
        using Repr = Parser<R, W, ReflectionType, ProcessorsType>;
        return read_representation<Repr, ProcessorsType>(_r, _var, wrap_in_t);

      } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::byte>) {
        static_assert(always_false_v<T>,
                      "std::byte is not directly serializable as an enum; use "
                      "rfl::Bytestring (std::vector<std::byte>) or specialize "
                      "rfl::Reflector<std::byte>.");
        return Result<T>(error("Unsupported type."));

      } else if constexpr (internal::HasReadonlyNamedTuple<T>) {
        static_assert(
            always_false_v<T>,
            "Types with RflReadonlyTag cannot be deserialized via "
            "Parser_default::read; include rfl/parsing/ParserReadonly.hpp "
            "(for rfl::Readonly<T>) or specialize rfl::parsing::Parser / "
            "rfl::Reflector for custom structural views.");
        return Result<T>(error("Unsupported type."));

      } else {
        using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
        using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                     Policy::ignore_empty_containers,
                                     Policy::no_field_names>;
        if constexpr (!schemaful::IsSchemafulReader<R> &&
                      std::is_aggregate_v<T> && Slots::supported) {
          return read_slots(_r, _var);
        } else if constexpr (Slots::needs_seed) {
          return read_struct_with_default(_r, _var);
        } else {
          return read_struct_raw<false>(_r, _var);
        }
      }
    }
  }

  /**
   * @brief Writes a value to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _var The value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const T& _var, const P& _parent) {
    if constexpr (internal::is_basic_type_v<T>) {
      ParserBasicType<R, W, T, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_bytestring_v<T>) {
      ParserBytestring<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_vectorstring_v<T>) {
      ParserVectorstring<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_string_map_v<T>) {
      return MapParser<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_vector_like_v<T>) {
      return VectorParser<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_shared_ptr_v<T>) {
      ParserSharedPtr<R, W, typename T::element_type, ProcessorsType>::write(
          _w, _var, _parent);

    } else if constexpr (is_unique_ptr_v<T>) {
      ParserUniquePtr<R, W, typename T::element_type, ProcessorsType>::write(
          _w, _var, _parent);

    } else if constexpr (is_optional_v<T>) {
      ParserOptional<R, W, typename std::remove_cvref_t<T>::value_type,
                     ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_box_v<T>) {
      using IsBox = is_box<std::remove_cvref_t<T>>;
      ParserBox<R, W, typename IsBox::element_type, IsBox::copyability,
                ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_ref_v<T>) {
      using IsRef = is_ref<std::remove_cvref_t<T>>;
      ParserRef<R, W, typename IsRef::element_type, ProcessorsType>::write(
          _w, _var, _parent);

    } else if constexpr (is_result_v<T>) {
      ParserResult<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_expected_v<T>) {
      ParserExpected<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_variant_v<T>) {
      ParserVariant<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_rfl_variant_v<T>) {
      ParserRflVariant<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_tagged_union_v<T>) {
      ParserTaggedUnion<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_duration_v<T>) {
      using U = std::remove_cvref_t<T>;
      ParserDuration<R, W, typename U::rep, typename U::period,
                     ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_filepath_v<T>) {
      ParserFilepath<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_skip_v<T> && !internal::has_write_reflector<T>) {
      using U = std::remove_cvref_t<T>;
      ParserSkip<R, W, typename U::Type, U::skip_serialization_,
                 U::skip_deserialization_, ProcessorsType>::write(_w, _var,
                                                                  _parent);

    } else if constexpr (is_span_v<T>) {
      using SpanT = std::remove_cvref_t<T>;
      ParserSpan<R, W, typename SpanT::element_type, SpanT::extent,
                 ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_time_point_v<T>) {
      ParserTimePoint<R, W, typename std::remove_cvref_t<T>::duration,
                      Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_default_val_v<T> &&
                         !internal::has_write_reflector<T>) {
      ParserDefaultVal<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (internal::is_value_wrapper_v<T> &&
                         !internal::has_write_reflector<T>) {
      using Inner = std::remove_cvref_t<typename std::remove_cvref_t<T>::Type>;
      Parser<R, W, Inner, ProcessorsType>::write(_w, _var.value(), _parent);

    } else if constexpr (is_reference_wrapper_v<T>) {
      ParserReferenceWrapper<R, W, typename std::remove_cvref_t<T>::type,
                             ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_array_v<T>) {
      using IsArray = is_array<T>;
      ParserArray<R, W, typename IsArray::element_type, IsArray::size,
                  ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_rfl_array_v<T>) {
      ParserRflArray<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_tuple_v<T>) {
      ParserTuple<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_rfl_tuple_v<T>) {
      ParserRflTuple<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_pair_v<T>) {
      ParserPair<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (internal::enums::is_non_byte_enum<
                             std::remove_cvref_t<T>>) {
      ParserEnum<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_wstring_v<T>) {
      ParserWString<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_string_view_v<T>) {
      ParserStringView<R, W, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_commented_v<T> &&
                         !internal::has_write_reflector<T>) {
      ParserCommented<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (std::is_pointer_v<T>) {
      ParserPtr<R, W, std::remove_cvref_t<std::remove_pointer_t<T>>,
                ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_c_array_v<T>) {
      using IsCArray = is_c_array<T>;
      ParserCArray<R, W, typename IsCArray::element_type, IsCArray::size,
                   ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_atomic_v<T>) {
      ParserAtomic<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_atomic_flag_v<T>) {
      ParserAtomicFlag<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (internal::has_write_reflector<T>) {
      Parser<R, W, typename Reflector<T>::ReflType, ProcessorsType>::write(
          _w, Reflector<T>::from(_var), _parent);

    } else if constexpr (schemaful::IsSchemafulWriter<W> &&
                         internal::is_literal_v<T>) {
      ParentType::add_value(_w, _var, _parent);

    } else if constexpr (internal::is_literal_v<T>) {
      ParserLiteral<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, Generic>) {
      ParserGeneric<R, W, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (internal::has_reflection_type_v<T>) {
      using ReflectionType = std::remove_cvref_t<typename T::ReflectionType>;
      if constexpr (internal::has_reflection_method_v<T>) {
        Parser<R, W, ReflectionType, ProcessorsType>::write(
            _w, _var.reflection(), _parent);
      } else {
        const auto& [r] = _var;
        Parser<R, W, ReflectionType, ProcessorsType>::write(_w, r, _parent);
      }

    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::byte>) {
      static_assert(always_false_v<T>,
                    "std::byte is not directly serializable as an enum; use "
                    "rfl::Bytestring (std::vector<std::byte>) or specialize "
                    "rfl::Reflector<std::byte>.");

    } else if constexpr (internal::HasReadonlyNamedTuple<T>) {
      using NT = internal::readonly_named_tuple_t<T>;
      using NTP = Parser<R, W, NT, ProcessorsType>;
      using EffMeta = internal::effective_meta_target_t<T>;
      if constexpr (internal::metadata_needs_wire_processing_v<EffMeta>) {
        (void)wire::meta_any_skip_write_v<T, NT, ProcessorsType>;
      }
      if constexpr (internal::metadata_has_field_skip_write_v<EffMeta> &&
                    requires {
                      NTP::template write_for_owner<T>(_w, _var.named_tuple(),
                                                       _parent);
                    }) {
        NTP::template write_for_owner<T>(_w, _var.named_tuple(), _parent);
      } else {
        NTP::write(_w, _var.named_tuple(), _parent);
      }

    } else {
      const auto ptr_named_tuple = ProcessorsType::template process<T>(
          internal::to_ptr_named_tuple(_var));
      using PtrNamedTupleType = std::remove_cvref_t<decltype(ptr_named_tuple)>;
      using NTP = Parser<R, W, PtrNamedTupleType, ProcessorsType>;
      constexpr bool is_builtin_nt = []() consteval {
        if constexpr (requires { typename NTP::DefaultNamedTupleWrite; }) {
          return std::is_same_v<typename NTP::DefaultNamedTupleWrite, NTP>;
        } else if constexpr (requires {
                               typename NTP::DefaultNamedTupleDispatch;
                             }) {
          return std::is_same_v<typename NTP::DefaultNamedTupleDispatch, NTP>;
        } else {
          return false;
        }
      }();
      constexpr bool kNonNullOuterPtrs =
          is_builtin_nt && ProcessorsType::preserves_bindings &&
          ProcessorsType::added_prefix_fields == 0U;
      if constexpr (internal::metadata_has_field_skip_write_v<
                        internal::effective_meta_target_t<T>>) {
        if constexpr (kNonNullOuterPtrs &&
                      requires {
                        NTP::template write_for_owner<T, true>(
                            _w, ptr_named_tuple, _parent);
                      }) {
          NTP::template write_for_owner<T, true>(_w, ptr_named_tuple, _parent);
        } else if constexpr (requires {
                               NTP::template write_for_owner<T>(
                                   _w, ptr_named_tuple, _parent);
                             }) {
          NTP::template write_for_owner<T>(_w, ptr_named_tuple, _parent);
        } else {
          NTP::write(_w, ptr_named_tuple, _parent);
        }
      } else if constexpr (kNonNullOuterPtrs &&
                           requires {
                             NTP::template write_for_owner<void, true>(
                                 _w, ptr_named_tuple, _parent);
                           }) {
        NTP::template write_for_owner<void, true>(_w, ptr_named_tuple, _parent);
      } else {
        NTP::write(_w, ptr_named_tuple, _parent);
      }
    }
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` so non-schema
  /// read/write translation units do not include schema machinery (SIMP-76).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);

  /// True when `T` is a plain aggregate supported by direct in-place
  /// `RecordSlots::read_live_into` (lazy `consteval` function so write-only
  /// TUs never instantiate `RecordSlots`).
  static consteval bool supports_read_into() noexcept {
    if constexpr (!is_plain_aggregate_record()) {
      return false;
    } else {
      using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
      using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                   Policy::ignore_empty_containers,
                                   Policy::no_field_names>;
      return Slots::supported && Slots::template can_read_live<R, W>();
    }
  }

  template <class Fn>
  static bool run_record_catch(Fn&& _fn, [[maybe_unused]] std::optional<Error>& _err_out) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
#endif
      return _fn();
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    } catch (const std::exception& e) {
      _err_out.emplace(e.what());
      return false;
    } catch (...) {
      _err_out.emplace("Unknown exception while constructing record.");
      return false;
    }
#endif
  }

  /// Reads directly into an already-default-constructed live `T&` without a
  /// staging buffer or post-read move.
  static bool read_into(const R& _r, const InputVarType& _var, T& _out,
                        std::optional<Error>& _err_out) {
    using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
    using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                 Policy::ignore_empty_containers,
                                 Policy::no_field_names>;
    return run_record_catch(
        [&] { return Slots::template read_live_into<R, W>(_r, _var, _out, _err_out); },
        _err_out);
  }

  /// Opens/validates the container ONCE before invoking `_make_target()` to
  /// construct `T` in place, rolling back via `_rollback()` on error/throw.
  template <class MakeTarget, class Rollback>
  static bool read_into_lazy(const R& _r, const InputVarType& _var,
                             MakeTarget&& _make_target, Rollback&& _rollback,
                             std::optional<Error>& _err_out) {
    using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
    using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                 Policy::ignore_empty_containers,
                                 Policy::no_field_names>;
    return run_record_catch(
        [&] {
          return Slots::template read_live_into_lazy<R, W>(
              _r, _var, std::forward<MakeTarget>(_make_target),
              std::forward<Rollback>(_rollback), _err_out);
        },
        _err_out);
  }

  static consteval bool supports_read_into_raw() noexcept {
    if constexpr (!is_plain_aggregate_record()) return false;
    else {
      using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
      return RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                            Policy::ignore_empty_containers,
                            Policy::no_field_names>::supported;
    }
  }

  static bool read_into_raw_at(const R& _r, const InputVarType& _var,
                               std::remove_reference_t<T>* _dst,
                               std::optional<Error>& _err_out) {
    using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
    using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                 Policy::ignore_empty_containers,
                                 Policy::no_field_names>;
    return run_record_catch(
        [&] {
          return Slots::template read_into_raw_at<R, W>(_r, _var, _dst, _err_out);
        },
        _err_out);
  }

  template <class Vec>
  static bool read_into_raw_vec(const R& _r, const InputVarType& _var,
                                Vec& _vec, std::optional<Error>& _err_out) {
    using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
    using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                 Policy::ignore_empty_containers,
                                 Policy::no_field_names>;
    return run_record_catch(
        [&] {
          return Slots::template read_into_raw_vec<R, W>(_r, _var, _vec, _err_out);
        },
        _err_out);
  }

  /// Ordinary aggregate read bypassing any local ordered-record trial (used
  /// when a vector row already declined the ordered trial for this element).
  static Result<T> read_ordinary(const R& _r, const InputVarType& _var) {
    return read_slots_impl<false>(_r, _var);
  }

 private:
  static consteval bool is_plain_aggregate_record() noexcept {
    if constexpr (schemaful::IsSchemafulReader<R> || !std::is_aggregate_v<T> ||
                  std::is_union_v<T> || std::is_array_v<T> || is_array_v<T> ||
                  internal::is_named_tuple_v<T> ||
                  internal::HasReadonlyNamedTuple<T> ||
                  std::is_same_v<std::remove_cvref_t<T>, Generic> ||
                  internal::is_basic_type_v<T> || is_bytestring_v<T> ||
                  is_vectorstring_v<T> || is_string_map_v<T> ||
                  is_vector_like_v<T> || is_shared_ptr_v<T> ||
                  is_unique_ptr_v<T> || is_optional_v<T> || is_box_v<T> ||
                  is_ref_v<T> || is_variant_v<T> || is_rfl_variant_v<T> ||
                  is_tagged_union_v<T> || is_result_v<T> || is_expected_v<T> ||
                  is_duration_v<T> || is_filepath_v<T> || is_skip_v<T> ||
                  is_span_v<T> || is_time_point_v<T> || is_default_val_v<T> ||
                  internal::is_value_wrapper_v<T> ||
                  is_reference_wrapper_v<T> || is_rfl_array_v<T> ||
                  is_tuple_v<T> || is_rfl_tuple_v<T> || is_pair_v<T> ||
                  internal::enums::is_non_byte_enum<std::remove_cvref_t<T>> ||
                  is_wstring_v<T> || is_string_view_v<T> ||
                  is_commented_v<T> || std::is_pointer_v<T> ||
                  is_c_array_v<T> || is_atomic_v<T> || is_atomic_flag_v<T> ||
                  internal::has_read_reflector<T> ||
                  R::template has_custom_constructor<T> ||
                  internal::has_reflection_type_v<T> ||
                  std::is_same_v<std::remove_cvref_t<T>, std::byte>) {
      return false;
    } else if constexpr (requires {
                           R::PullSource::template obsolete_hook<T>;
                         }) {
      return !R::PullSource::template obsolete_hook<T>;
    } else {
      return true;
    }
  }

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
  RFL_COLD static Result<T> read_slots_catch_error(const char* _msg) {
    return error(_msg);
  }
#endif

  template <bool TryOrdered>
  static Result<T> read_slots_impl(const R& reader, const InputVarType& value) {
    using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
    using Slots = RecordSlotsFor<T, ProcessorsType, Policy::all_required,
                                 Policy::ignore_empty_containers,
                                 Policy::no_field_names>;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
#endif
      if constexpr (TryOrdered) {
        return Slots::template read<R, W>(reader, value);
      } else {
        return Slots::template read_ordinary<R, W>(reader, value);
      }
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    } catch (const std::exception& e) {
      return read_slots_catch_error(e.what());
    } catch (...) {
      return read_slots_catch_error(
          "Unknown exception while constructing record.");
    }
#endif
  }

  static Result<T> read_slots(const R& reader, const InputVarType& value) {
    return read_slots_impl<true>(reader, value);
  }

  template <class ViewType>
  static consteval bool view_all_move_assignable() noexcept {
    return []<size_t... I>(std::index_sequence<I...>) consteval {
      return (true && ... && []<size_t K>() consteval {
        using FieldVal =
            typename tuple_element_t<K, typename ViewType::Fields>::Type;
        if constexpr (!std::is_pointer_v<FieldVal>) {
          return true;
        } else {
          using Member = std::remove_pointer_t<FieldVal>;
          if constexpr (std::is_const_v<Member>) {
            return false;
          } else if constexpr (std::is_array_v<Member>) {
            using Leaf = std::remove_all_extents_t<Member>;
            return !std::is_const_v<Leaf> && std::is_move_assignable_v<Leaf>;
          } else {
            using Inner = std::remove_reference_t<
                typename internal::UnwrapField<Member>::Inner>;
            return !std::is_const_v<Inner> && std::is_move_assignable_v<Member>;
          }
        }
      }.template operator()<I>());
    }(std::make_index_sequence<ViewType::size()>{});
  }

  /// Single raw-storage struct reader shared by plain structs (`WithDefaults =
  /// false`) and defaulted structs with const members (`WithDefaults = true`),
  /// avoiding any const_cast/placement-replacement UB on live const subobjects
  /// (D8, SIMP-32).
  template <bool WithDefaults>
  static Result<T> read_struct_raw(const R& _r, const InputVarType& _var) {
    static_assert(
        !wire::detail::wire_owner_has_flatten_pointer<T>(),
        "Cannot deserialize a struct containing owning rfl::Flatten<T*>.");
    alignas(T) unsigned char buf[sizeof(T)]{};
    auto ptr = internal::ptr_cast<T*>(&buf);
    auto raw_view = to_view(*ptr);
    auto view = ProcessorsType::template process<T>(std::move(raw_view));
    using ViewType = std::remove_cvref_t<decltype(view)>;
    std::conditional_t<WithDefaults, std::optional<T>, std::monostate> seed{};
    if constexpr (WithDefaults && needs_eager_default_seed_v<T, ProcessorsType>) {
      if (!guard_observable_effect(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      try {
        seed.emplace();
      } catch (const std::exception& e) {
        return error(default_construction_error(e.what()));
      } catch (...) {
        return error(default_construction_error("unknown exception"));
      }
    }
    std::array<bool, ViewType::size()> set{};
    std::optional<Error> err;
    try {
      auto res = Parser<R, W, ViewType, ProcessorsType>::template read_view<
          T, WithDefaults>(_r, _var, &view);
      set = res.first;
      err = std::move(res.second);
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while reading struct.");
    }
    struct DestroyGuard {
      decltype(set)& set_ref;
      ViewType* view_ptr;
      ~DestroyGuard() { call_destructors_where_necessary(set_ref, view_ptr); }
    } guard{set, &view};
    if (err) [[unlikely]] {
      return error(std::move(*err));
    }
    if constexpr (WithDefaults) {
      constexpr bool has_extra =
          (wire::detail::NamedTupleIndexTraits<ViewType>::kExtraIndex <
           ViewType::size());
      bool need_fill = false;
      for (const bool s : set) {
        if (!s) {
          need_fill = true;
          break;
        }
      }
      if (need_fill || has_extra) {
        if (!seed) {
          if (!guard_observable_effect(_r)) [[unlikely]] {
            return error("Could not parse document.");
          }
          try {
            seed.emplace();
          } catch (const std::exception& e) {
            return error(default_construction_error(e.what()));
          } catch (...) {
            return error(default_construction_error("unknown exception"));
          }
        }
        auto seed_view = ProcessorsType::template process<T>(to_view(*seed));
        try {
          [&]<size_t... I>(std::index_sequence<I...>) {
            auto fill_one = [&]<size_t K>() {
              auto& dst = rfl::get<K>(view);
              auto& src = rfl::get<K>(seed_view);
              if constexpr (std::is_pointer_v<
                                std::remove_cvref_t<decltype(dst)>>) {
                using RawElem = std::remove_pointer_t<
                    std::remove_cvref_t<decltype(dst)>>;
                using Elem = std::remove_const_t<RawElem>;
                auto* dst_mut = const_cast<Elem*>(dst);
                if (!set[K]) {
                  if constexpr (internal::is_extra_fields_v<Elem> &&
                                !wire::Rules<Elem, ProcessorsType>::skip_read &&
                                !wire::skip_input_at<T, ViewType, K,
                                                     ProcessorsType>() &&
                                !wire::meta_skip_read_at<T, ViewType, K,
                                                         ProcessorsType>()) {
                    FieldStorage<R, W, ProcessorsType, Elem,
                                 Storage::raw>::initialize(dst_mut);
                    set[K] = true;
                    merge_extra_fields_presets(
                        internal::unwrap_field_value(*src),
                        internal::unwrap_field_value(*dst_mut));
                  } else {
                    // Never const_cast src: for const members, std::move(*src)
                    // has type `const Elem&&` and legally copy-constructs
                    // without mutating `*seed`'s live const subobject.
                    FieldStorage<R, W, ProcessorsType, Elem,
                                 Storage::raw>::store(dst_mut,
                                                      std::move(*src));
                    set[K] = true;
                  }
                } else if constexpr (internal::is_extra_fields_v<Elem>) {
                  merge_extra_fields_presets(
                      internal::unwrap_field_value(*src),
                      internal::unwrap_field_value(*dst_mut));
                }
              }
            };
            (fill_one.template operator()<I>(), ...);
          }(std::make_index_sequence<ViewType::size()>{});
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while initializing default fields.");
        }
      }
    }
    if constexpr (!aggregate_has_no_own_user_ctor_or_dtor<T>()) {
      if (!guard_observable_effect(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
    }
    try {
      return Result<T>(std::move(*ptr));
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while constructing record.");
    }
  }

  /// This is actually more straight-forward than the standard case - we
  /// just allocate a struct and then fill it. But it is less efficient and
  /// it assumes that all values on the struct have a default constructor,
  /// so we only use it when the DefaultIfMissing preprocessor is added.
  static Result<T> read_struct_with_default(const R& _r,
                                            const InputVarType& _var) {
    static_assert(
        !wire::detail::wire_owner_has_flatten_pointer<T>(),
        "Cannot deserialize a struct containing owning rfl::Flatten<T*>.");
    static_assert(
        std::is_default_constructible_v<T>,
        "rfl::wire::skip_input / rfl::DefaultIfMissing / rfl::DefaultVal on a "
        "struct requires the struct to be default-constructible so skipped or "
        "omitted members can preserve their default member initializers.");
    using ProbeView = std::remove_cvref_t<decltype(
        ProcessorsType::template process<T>(to_view(std::declval<T&>())))>;
    if constexpr (!view_all_move_assignable<ProbeView>()) {
      return read_struct_raw<true>(_r, _var);
    } else {
      if (!guard_observable_effect(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      try {
        // This might fail, for instance if the default value of a field does
        // not satisfy its validator. The outer handler is for this line only.
        auto t = T{};
        try {
          auto view = ProcessorsType::template process<T>(to_view(t));
          using ViewType = decltype(view);
          auto err = Parser<R, W, ViewType, ProcessorsType>::
              template read_view_with_default<T>(_r, _var, &view);
          if (err) [[unlikely]] {
            return error(std::move(*err));
          }
          return t;
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while reading struct with defaults.");
        }
      } catch (const std::exception& e) {
        return error(default_construction_error(e.what()));
      } catch (...) {
        return error(default_construction_error("unknown exception"));
      }
    }
  }

  /// The error returned by read_struct_with_default when T{} throws. On its
  /// own, the exception reads as if the input was wrong, so we name the struct
  /// and explain why it was default-constructed.
  static Error default_construction_error(const char* _what) {
    using MetaTarget = internal::effective_meta_target_t<T>;
    constexpr auto reason =
        internal::has_default_val_v<T>
            ? DefaultConstructReason::default_val
            : ((internal::default_if_missing_v<ProcessorsType> ||
                internal::effective_struct_default_if_missing_v<T> ||
                internal::metadata_has_field_defaults_v<MetaTarget>)
                   ? DefaultConstructReason::default_if_missing
                   : DefaultConstructReason::skip_input);
    return make_default_construction_error(type_name_t<T>::name_view(), reason,
                                           _what);
  }
};

}  // namespace rfl::parsing

#endif

#ifndef RFL_PARSING_PARSER_DEFAULT_HPP_
#define RFL_PARSING_PARSER_DEFAULT_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Documentation.hpp"
#include "../Generic.hpp"
#include "../Metadata.hpp"
#include "../Processors.hpp"
#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../always_false.hpp"
#include "../internal/HasFromReflectionMethod.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/flattened_field_docs.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/has_reflection_method_v.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/is_deprecated.hpp"
#include "../internal/is_description.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/is_validator.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/processed_t.hpp"
#include "../internal/ptr_cast.hpp"
#include "../internal/to_ptr_named_tuple.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "../named_tuple_t.hpp"
#include "../to_view.hpp"
#include "AreReaderAndWriter.hpp"
#include "MapParser.hpp"
#include "Parent.hpp"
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
#include "ParserOmittable.hpp"
#include "ParserOptional.hpp"
#include "ParserPair.hpp"
#include "ParserPositional.hpp"
#include "ParserPresent.hpp"
#include "ParserPtr.hpp"
#include "ParserRef.hpp"
#include "ParserReferenceWrapper.hpp"
#include "ParserRename.hpp"
#include "ParserResult.hpp"
#include "ParserRflArray.hpp"
#include "ParserRflTuple.hpp"
#include "ParserRflVariant.hpp"
#include "ParserSharedPtr.hpp"
#include "ParserShort.hpp"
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
#include "make_type_name.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "tagged_union_wrapper_no_ptr.hpp"

namespace rfl {
template <class C, class... Cs>
struct AllOf;
}  // namespace rfl

namespace rfl::parsing {

namespace validator_schema_detail {

template <class V, class ReflectionType>
concept HasSchemaTypeHook2Def =
    requires(std::map<std::string, schema::Type>* _defs) {
      {
        V::template to_schema_type<ReflectionType, schema::Type>(_defs)
      } -> std::same_as<schema::Type>;
    };

template <class V, class ReflectionType>
concept HasSchemaTypeHook1Def =
    requires(std::map<std::string, schema::Type>* _defs) {
      {
        V::template to_schema_type<ReflectionType>(_defs)
      } -> std::same_as<schema::Type>;
    };

template <class V, class ReflectionType>
concept HasSchemaTypeHook2 = requires {
  {
    V::template to_schema_type<ReflectionType, schema::Type>()
  } -> std::same_as<schema::Type>;
};

template <class V, class ReflectionType>
concept HasSchemaTypeHook1 = requires {
  {
    V::template to_schema_type<ReflectionType>()
  } -> std::same_as<schema::Type>;
};

template <class V, class ReflectionType>
concept HasDirectSchemaTypeHook =
    HasSchemaTypeHook2Def<V, ReflectionType> ||
    HasSchemaTypeHook1Def<V, ReflectionType> ||
    HasSchemaTypeHook2<V, ReflectionType> ||
    HasSchemaTypeHook1<V, ReflectionType>;

template <class V, class ReflectionType>
schema::Type invoke_direct_schema_type_hook(
    std::map<std::string, schema::Type>* _definitions) {
  if constexpr (HasSchemaTypeHook2Def<V, ReflectionType>) {
    return V::template to_schema_type<ReflectionType, schema::Type>(
        _definitions);
  } else if constexpr (HasSchemaTypeHook1Def<V, ReflectionType>) {
    return V::template to_schema_type<ReflectionType>(_definitions);
  } else if constexpr (HasSchemaTypeHook2<V, ReflectionType>) {
    return V::template to_schema_type<ReflectionType, schema::Type>();
  } else {
    return V::template to_schema_type<ReflectionType>();
  }
}

template <class V, class ReflectionType>
struct ValidatorSchemaTypeTraits {
  static constexpr std::size_t count =
      HasDirectSchemaTypeHook<V, ReflectionType> ? 1 : 0;

  static schema::Type invoke(
      std::map<std::string, schema::Type>* _definitions) {
    return invoke_direct_schema_type_hook<V, ReflectionType>(_definitions);
  }
};

template <class ReflectionType, class Head, class... Tail>
schema::Type invoke_first_schema_type_hook(
    std::map<std::string, schema::Type>* _definitions) {
  if constexpr (ValidatorSchemaTypeTraits<Head, ReflectionType>::count > 0) {
    return ValidatorSchemaTypeTraits<Head, ReflectionType>::invoke(
        _definitions);
  } else if constexpr (sizeof...(Tail) > 0) {
    return invoke_first_schema_type_hook<ReflectionType, Tail...>(_definitions);
  } else {
    return schema::Type{schema::Type::Any{}};
  }
}

template <class ReflectionType, class C, class... Cs>
struct ValidatorSchemaTypeTraits<rfl::AllOf<C, Cs...>, ReflectionType> {
  static constexpr std::size_t count =
      (ValidatorSchemaTypeTraits<C, ReflectionType>::count + ... +
       ValidatorSchemaTypeTraits<Cs, ReflectionType>::count);

  static schema::Type invoke(
      std::map<std::string, schema::Type>* _definitions) {
    return invoke_first_schema_type_hook<ReflectionType, C, Cs...>(
        _definitions);
  }
};

}  // namespace validator_schema_detail

template <class X>
struct fallback_generic_reader {
  using type = X;
};

template <class X>
  requires requires { typename X::rfl_generic_ptr_reader_tag_; }
struct fallback_generic_reader<X> {
  using type = typename X::FallbackReaderType;
};

template <class X>
struct fallback_generic_writer {
  using type = X;
};

template <class X>
  requires requires { typename X::rfl_generic_fast_writer_tag_; }
struct fallback_generic_writer<X> {
  using type = typename X::FallbackWriterType;
};

template <class P>
inline constexpr bool is_primary_parser_v = false;

template <class P>
  requires requires { typename P::rfl_is_primary_parser_t_; }
inline constexpr bool is_primary_parser_v<P> =
    std::is_same_v<typename P::rfl_is_primary_parser_t_, P>;

/// Default case - anything that cannot be explicitly matched.
template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, T>
struct Parser {
 public:
  using rfl_is_primary_parser_t_ = Parser<R, W, T, ProcessorsType>;

  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  static consteval bool use_generic_ptr_fallback() {
    if constexpr (requires { typename R::rfl_generic_ptr_reader_tag_; }) {
      using FallbackR = typename fallback_generic_reader<R>::type;
      using FallbackW = typename fallback_generic_writer<W>::type;
      return !is_primary_parser_v<
          Parser<FallbackR, FallbackW, T, ProcessorsType>>;
    } else {
      return false;
    }
  }

  static consteval bool use_generic_fast_writer_fallback() {
    if constexpr (requires { typename W::rfl_generic_fast_writer_tag_; }) {
      using FallbackR = typename fallback_generic_reader<R>::type;
      using FallbackW = typename fallback_generic_writer<W>::type;
      return !is_primary_parser_v<
          Parser<FallbackR, FallbackW, T, ProcessorsType>>;
    } else {
      return false;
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
    if constexpr (use_generic_ptr_fallback()) {
      using FallbackR = typename fallback_generic_reader<R>::type;
      using FallbackW = typename fallback_generic_writer<W>::type;
      if (!_var) {
        return Result<T>(error("rfl::Generic: Input pointer is null."));
      }
      return Parser<FallbackR, FallbackW, T, ProcessorsType>::read(FallbackR{},
                                                                   *_var);

    } else if constexpr (internal::is_basic_type_v<T>) {
      using Wire = internal::basic_wire_processors_t<R, T, ProcessorsType>;
      return ParserBasicType<R, W, T, Wire>::read(_r, _var);
    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, Generic> &&
                         internal::int64_as_string_v<ProcessorsType>) {
      using Wire = typename internal::without_decimal<ProcessorsType>::type;
      return Parser<R, W, T, Wire>::read(_r, _var);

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

    } else if constexpr (is_omittable_v<T>) {
      return ParserOmittable<R, W, typename std::remove_cvref_t<T>::Type,
                             ProcessorsType>::read(_r, _var);

    } else if constexpr (is_present_v<T>) {
      return ParserPresent<R, W, typename std::remove_cvref_t<T>::Type,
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

    } else if constexpr (is_rename_v<T>) {
      return ParserRename<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_result_v<T>) {
      return ParserResult<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_expected_v<T>) {
      return ParserExpected<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_duration_v<T>) {
      using U = std::remove_cvref_t<T>;
      return ParserDuration<R, W, U, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_filepath_v<T>) {
      return ParserFilepath<R, W, Processors<>>::template read<
          std::remove_cvref_t<T>>(_r, _var);

    } else if constexpr (is_skip_v<T>) {
      using U = std::remove_cvref_t<T>;
      return ParserSkip<R, W, typename U::Type, U::skip_serialization_,
                        U::skip_deserialization_, ProcessorsType>::read(_r,
                                                                        _var);

    } else if constexpr (is_span_v<T>) {
      return ParserSpan<R, W, typename std::remove_cvref_t<T>::element_type,
                        ProcessorsType>::read(_r, _var);

    } else if constexpr (is_time_point_v<T>) {
      return ParserTimePoint<R, W, std::remove_cvref_t<T>, Processors<>>::read(
          _r, _var);

    } else if constexpr (is_default_val_v<T>) {
      return ParserDefaultVal<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_short_v<T>) {
      return ParserShort<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (is_positional_v<T>) {
      return ParserPositional<R, W, typename std::remove_cvref_t<T>::Type,
                              ProcessorsType>::read(_r, _var);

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

    } else if constexpr (is_commented_v<T>) {
      return ParserCommented<R, W, T, ProcessorsType>::read(_r, _var);

    } else if constexpr (std::is_pointer_v<T>) {
      return ParserPtr<R, W, std::remove_cvref_t<std::remove_pointer_t<T>>,
                       ProcessorsType>::read(_r, _var);

    } else if constexpr (is_c_array_v<T>) {
      using IsCArray = is_c_array<T>;
      return ParserCArray<R, W, typename IsCArray::element_type, IsCArray::size,
                          ProcessorsType>::read(_r, _var);

    } else if constexpr (internal::has_read_reflector<T>) {
      const auto wrap_in_t = [](auto&& _named_tuple) -> Result<T> {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          using NT = decltype(_named_tuple);
          return Reflector<T>::to(std::forward<NT>(_named_tuple));
#if RFL_HAS_EXCEPTIONS
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception in Reflector::to.");
        }
#endif
      };
      return Parser<R, W, typename Reflector<T>::ReflType,
                    ProcessorsType>::read(_r, _var)
          .and_then(wrap_in_t);

    } else if constexpr (schemaful::IsSchemafulReader<R> &&
                         internal::is_literal_v<T>) {
      return _r.template to_basic_type<T>(_var);

    } else if constexpr (R::template has_custom_constructor<T>) {
      return _r.template use_custom_constructor<T>(_var);

    } else {
      if constexpr (internal::has_reflection_type_v<T>) {
        using ReflectionType = std::remove_cvref_t<typename T::ReflectionType>;
        const auto wrap_in_t = [](auto&& _named_tuple) -> Result<T> {
#if RFL_HAS_EXCEPTIONS
          try {
#endif
            using NT = decltype(_named_tuple);
            if constexpr (internal::HasFromReflectionMethod<T>) {
              return T::from_reflection(std::forward<NT>(_named_tuple));
            } else if constexpr (internal::is_literal_v<T>) {
              // Unlike the constructor, from_string does not throw when the
              // string is not one of the literal's values.
              return T::from_string(_named_tuple);
            } else if constexpr (internal::is_validator_v<T>) {
              // Unlike the constructor, from_value does not throw when the
              // validation fails, which makes failing much cheaper.
              return T::from_value(std::forward<NT>(_named_tuple));
            } else {
              return T{std::forward<NT>(_named_tuple)};
            }
#if RFL_HAS_EXCEPTIONS
          } catch (const std::exception& e) {
            return error(e.what());
          } catch (...) {
            return error(
                "Unknown exception while constructing reflected type.");
          }
#endif
        };
        return Parser<R, W, ReflectionType, ProcessorsType>::read(_r, _var)
            .and_then(wrap_in_t);

      } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::byte>) {
        static_assert(always_false_v<T>,
                      "std::byte is not directly serializable as an enum; use "
                      "rfl::Bytestring (std::vector<std::byte>) or specialize "
                      "rfl::Reflector<std::byte>.");
        return Result<T>(error("Unsupported type."));

      } else if constexpr (
          internal::default_if_missing_v<ProcessorsType> ||
          internal::metadata_struct_default_if_missing_v<
              internal::metadata_target_t<T>> ||
          internal::has_default_val_v<T> ||
          ((internal::metadata_has_field_defaults_v<
                internal::metadata_target_t<T>> ||
            internal::metadata_has_field_skip_read_v<
                internal::metadata_target_t<T>>) &&
           std::is_default_constructible_v<T>)) {
        return read_struct_with_default(_r, _var);

      } else {
        return read_struct(_r, _var);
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
    if constexpr (use_generic_fast_writer_fallback()) {
      using FallbackR = typename fallback_generic_reader<R>::type;
      using FallbackW = typename fallback_generic_writer<W>::type;
      using PType = std::remove_cvref_t<P>;
      FallbackW fw{};
      if constexpr (std::is_same_v<PType, typename ParentType::Object>) {
        typename FallbackW::OutputObjectType obj{_parent.obj_->val_};
        const auto fp = typename Parent<FallbackW>::Object{
            _parent.name_, &obj, _parent.is_attribute_};
        Parser<FallbackR, FallbackW, T, ProcessorsType>::write(fw, _var, fp);
      } else if constexpr (std::is_same_v<PType, typename ParentType::Array>) {
        typename FallbackW::OutputArrayType arr{_parent.arr_->val_};
        const auto fp = typename Parent<FallbackW>::Array{&arr};
        Parser<FallbackR, FallbackW, T, ProcessorsType>::write(fw, _var, fp);
      } else {
        Parser<FallbackR, FallbackW, T, ProcessorsType>::write(
            fw, _var, typename Parent<FallbackW>::Root{});
        ParentType::add_value(_w, std::move(fw.root()), _parent);
      }

    } else if constexpr (internal::is_basic_type_v<T>) {
      using Wire = internal::basic_wire_processors_t<R, T, ProcessorsType>;
      ParserBasicType<R, W, T, Wire>::write(_w, _var, _parent);
    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, Generic> &&
                         internal::int64_as_string_v<ProcessorsType>) {
      using Wire = typename internal::without_decimal<ProcessorsType>::type;
      return Parser<R, W, T, Wire>::write(_w, _var, _parent);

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

    } else if constexpr (is_omittable_v<T>) {
      ParserOmittable<R, W, typename std::remove_cvref_t<T>::Type,
                      ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_present_v<T>) {
      ParserPresent<R, W, typename std::remove_cvref_t<T>::Type,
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

    } else if constexpr (is_rename_v<T>) {
      ParserRename<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_duration_v<T>) {
      using U = std::remove_cvref_t<T>;
      ParserDuration<R, W, U, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_filepath_v<T>) {
      ParserFilepath<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_skip_v<T>) {
      using U = std::remove_cvref_t<T>;
      ParserSkip<R, W, typename U::Type, U::skip_serialization_,
                 U::skip_deserialization_, ProcessorsType>::write(_w, _var,
                                                                  _parent);

    } else if constexpr (is_span_v<T>) {
      ParserSpan<R, W, typename std::remove_cvref_t<T>::element_type,
                 ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_time_point_v<T>) {
      ParserTimePoint<R, W, std::remove_cvref_t<T>, Processors<>>::write(
          _w, _var, _parent);

    } else if constexpr (is_default_val_v<T>) {
      ParserDefaultVal<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_short_v<T>) {
      ParserShort<R, W, T, ProcessorsType>::write(_w, _var, _parent);

    } else if constexpr (is_positional_v<T>) {
      ParserPositional<R, W, typename std::remove_cvref_t<T>::Type,
                       ProcessorsType>::write(_w, _var, _parent);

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
      ParserStringView<R, W, Processors<>>::write(_w, _var, _parent);

    } else if constexpr (is_commented_v<T>) {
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

    } else {
      auto raw_ptr_nt = internal::to_ptr_named_tuple(_var);
      using RawPtrNT = std::remove_cvref_t<decltype(raw_ptr_nt)>;
      const auto ptr_named_tuple =
          ProcessorsType::template process<T>(std::move(raw_ptr_nt));
      using PtrNamedTupleType = std::remove_cvref_t<decltype(ptr_named_tuple)>;
      using MetaTraits = struct_meta_traits_t<T, RawPtrNT, PtrNamedTupleType>;
      Parser<R, W, PtrNamedTupleType, ProcessorsType>::template write<
          P, MetaTraits>(_w, ptr_named_tuple, _parent);
    }
  }

  /**
   * @brief Generates the schema for the type.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    using U = std::remove_cvref_t<T>;
    using Type = schema::Type;

    if constexpr (internal::is_basic_type_v<U>) {
      using Wire = internal::basic_wire_processors_t<R, U, ProcessorsType>;
      using BasicProcessors =
          std::conditional_t<internal::integer_bounds_v<ProcessorsType> &&
                                 !internal::int64_as_string_v<Wire>,
                             Processors<IntegerBounds>, Wire>;
      return ParserBasicType<R, W, U, BasicProcessors>::to_schema(_definitions);

    } else if constexpr (is_bytestring_v<U>) {
      return ParserBytestring<R, W, Processors<>>::to_schema(_definitions);

    } else if constexpr (is_vectorstring_v<U>) {
      return ParserVectorstring<R, W, Processors<>>::to_schema(_definitions);

    } else if constexpr (is_string_map_v<U>) {
      return MapParser<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_vector_like_v<U>) {
      return VectorParser<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_shared_ptr_v<U>) {
      return ParserSharedPtr<R, W, typename U::element_type,
                             ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_unique_ptr_v<U>) {
      return ParserUniquePtr<R, W, typename U::element_type,
                             ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_optional_v<U>) {
      return ParserOptional<R, W, typename U::value_type,
                            ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_omittable_v<U>) {
      return ParserOmittable<R, W, typename U::Type,
                             ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_present_v<U>) {
      return ParserPresent<R, W, typename U::Type,
                           ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_box_v<U>) {
      using IsBox = is_box<U>;
      return ParserBox<R, W, typename IsBox::element_type, IsBox::copyability,
                       ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_ref_v<U>) {
      using IsRef = is_ref<U>;
      return ParserRef<R, W, typename IsRef::element_type,
                       ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_variant_v<U>) {
      return ParserVariant<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_rfl_variant_v<U>) {
      return ParserRflVariant<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_tagged_union_v<U>) {
      return ParserTaggedUnion<R, W, U, ProcessorsType>::to_schema(
          _definitions);

    } else if constexpr (is_rename_v<U>) {
      return ParserRename<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_result_v<U>) {
      return ParserResult<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_expected_v<U>) {
      return ParserExpected<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_duration_v<U>) {
      return ParserDuration<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_filepath_v<U>) {
      return ParserFilepath<R, W, Processors<>>::to_schema(_definitions);

    } else if constexpr (is_skip_v<U>) {
      return ParserSkip<R, W, typename U::Type, U::skip_serialization_,
                        U::skip_deserialization_,
                        ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_span_v<U>) {
      return ParserSpan<R, W, typename U::element_type,
                        ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_time_point_v<U>) {
      return ParserTimePoint<R, W, U, Processors<>>::to_schema(_definitions);

    } else if constexpr (is_default_val_v<U>) {
      return ParserDefaultVal<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_short_v<U>) {
      return ParserShort<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_positional_v<U>) {
      return ParserPositional<R, W, typename U::Type,
                              ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_reference_wrapper_v<U>) {
      return ParserReferenceWrapper<R, W, typename U::type,
                                    ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_array_v<U>) {
      using IsArray = is_array<U>;
      return ParserArray<R, W, typename IsArray::element_type, IsArray::size,
                         ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_rfl_array_v<U>) {
      return ParserRflArray<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_tuple_v<U>) {
      return ParserTuple<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_rfl_tuple_v<U>) {
      return ParserRflTuple<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_pair_v<U>) {
      return ParserPair<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (internal::enums::is_non_byte_enum<U>) {
      return ParserEnum<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_wstring_v<U>) {
      return ParserWString<R, W, Processors<>>::to_schema(_definitions);

    } else if constexpr (is_string_view_v<U>) {
      return ParserStringView<R, W, Processors<>>::to_schema(_definitions);

    } else if constexpr (is_commented_v<U>) {
      return ParserCommented<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (std::is_pointer_v<U>) {
      return ParserPtr<R, W, std::remove_cvref_t<std::remove_pointer_t<U>>,
                       ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_c_array_v<U>) {
      using IsCArray = is_c_array<U>;
      return ParserCArray<R, W, typename IsCArray::element_type, IsCArray::size,
                          ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_atomic_v<T>) {
      return ParserAtomic<R, W, U, ProcessorsType>::to_schema(_definitions);

    } else if constexpr (is_atomic_flag_v<T>) {
      return ParserAtomicFlag<R, W, Processors<>>::to_schema(_definitions);

    } else if constexpr (rfl::internal::is_description_v<U>) {
      return make_description<U>(_definitions);

    } else if constexpr (rfl::internal::is_deprecated_v<U>) {
      return make_deprecated<U>(_definitions);

    } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U>) {
      return make_reference<U>(_definitions);

    } else if constexpr (internal::is_literal_v<U>) {
      return Type{Type::Literal{.values_ = U::strings()}};

    } else if constexpr (internal::is_validator_v<U>) {
      return make_validated<U>(_definitions);

    } else if constexpr (std::is_same_v<U, Generic> &&
                         internal::int64_as_string_v<ProcessorsType>) {
      using Wire = typename internal::without_decimal<ProcessorsType>::type;
      return Parser<R, W, Generic, Wire>::to_schema(_definitions);

    } else if constexpr (std::is_same_v<U, Generic> &&
                         internal::variants_as_one_of_v<ProcessorsType>) {
      // rfl::Generic's alternatives overlap (1 is both an integer and a
      // number), so its schema stays anyOf even under VariantsAsOneOf.
      return Parser<R, W, Generic,
                    internal::remove_variants_as_one_of_t<ProcessorsType>>::
          to_schema(_definitions);

    } else if constexpr (internal::has_reflection_type_v<U> ||
                         internal::has_read_reflector<U> ||
                         internal::has_write_reflector<U>) {
      return make_reference<U>(_definitions);

    } else if constexpr (std::is_same_v<U, std::byte>) {
      static_assert(always_false_v<U>,
                    "std::byte is not directly serializable as an enum; use "
                    "rfl::Bytestring (std::vector<std::byte>) or specialize "
                    "rfl::Reflector<std::byte>.");
      return Type{};

    } else {
      static_assert(rfl::always_false_v<U>, "Unsupported type.");
    }
  }

 private:
  template <class StructT, class RawNT, class ProcessedNT>
  struct StructMetaTraits {
    using MetaTarget = internal::metadata_target_t<StructT>;
    static constexpr std::size_t kRawN = RawNT::size();
    static constexpr std::size_t kProcN = ProcessedNT::size();
    static constexpr std::size_t kPrefix =
        kProcN >= kRawN ? (kProcN - kRawN) : 0U;
    static constexpr std::size_t kOffset =
        internal::metadata_field_offset_v<StructT>;

    static constexpr auto kFlags = []() consteval {
      std::array<std::string_view, kProcN> names{};
      if constexpr (kRawN > 0) {
        [&]<std::size_t... _is>(std::index_sequence<_is...>) {
          ((names[kPrefix + _is] =
                tuple_element_t<_is, typename RawNT::Fields>::name()),
           ...);
        }(std::make_index_sequence<kRawN>{});
      }
      return internal::metadata_extract_field_flags<MetaTarget, kProcN>(
          names, kPrefix + kOffset);
    }();
  };

  template <class StructT, class RawNT, class ProcessedNT>
  using struct_meta_traits_t = std::conditional_t<
      internal::metadata_has_wire_traits_v<
          internal::metadata_target_t<StructT>>,
      StructMetaTraits<StructT, RawNT, ProcessedNT>, void>;

  template <class StructT, class ProcessedNT, bool _enabled>
  struct LazySchemaMetaTraits {
    using type = void;
  };

  template <class StructT, class ProcessedNT>
  struct LazySchemaMetaTraits<StructT, ProcessedNT, true> {
    using type = StructMetaTraits<StructT, internal::ptr_named_tuple_t<StructT>,
                                  ProcessedNT>;
  };

  template <class U>
  static schema::Type make_deprecated(
      std::map<std::string, schema::Type>* _definitions) {
    return schema::wrap_deprecated(
        Parser<R, W, std::remove_cvref_t<typename U::Type>,
               ProcessorsType>::to_schema(_definitions),
        typename U::DeprecationMessage().str(), typename U::Content().str());
  }

  template <class U>
  static schema::Type make_description(
      std::map<std::string, schema::Type>* _definitions) {
    return schema::wrap_description(
        Parser<R, W, std::remove_cvref_t<typename U::Type>,
               ProcessorsType>::to_schema(_definitions),
        typename U::Content().str());
  }

  template <class U>
  static schema::Type make_reference(
      std::map<std::string, schema::Type>* _definitions) {
    using Type = schema::Type;
    const auto name = make_type_name<U, ProcessorsType>();
    const auto& key = definition_key<U, ProcessorsType>(name);

    if (_definitions->find(key) == _definitions->end()) {
      (*_definitions)[key] =
          Type{Type::Integer{}};  // Placeholder to avoid infinite loop.

      using MetaType = unwrap_tagged_union_wrapper_t<U>;
      using DocPolicy = internal::doc_policy_t<ProcessorsType>;

      if constexpr (internal::has_reflection_type_v<U>) {
        (*_definitions)[key] =
            Parser<R, W, typename U::ReflectionType, ProcessorsType>::to_schema(
                _definitions);

      } else if constexpr (internal::has_read_reflector<U> ||
                           internal::has_write_reflector<U>) {
        (*_definitions)[key] = Parser<R, W, typename Reflector<U>::ReflType,
                                       ProcessorsType>::to_schema(_definitions);

      } else {
        using NamedTupleType = internal::processed_t<U, ProcessorsType>;
        // The schema takes the default values of rfl::DefaultVal fields from
        // a default-constructed instance. A tagged union wrapper holds its
        // alternative through a pointer that U{} leaves null, so we construct
        // the wrapper that holds the alternative by value instead.
        using DefaultsType = tagged_union_wrapper_no_ptr_t<U>;

        constexpr bool kHasDirectDocs =
            internal::has_any_doc_lookup_v<MetaType, DocPolicy>;
        constexpr bool kHasFlattenDocs =
            internal::has_flattened_substruct_docs_v<MetaType, DocPolicy>;
        using FlattenOwner =
            std::conditional_t<kHasFlattenDocs, MetaType, void>;

        internal::FieldDocLookup doc_lookup;
        std::span<const std::string_view> raw_names_span;
        if constexpr (kHasDirectDocs) {
          internal::assert_valid_constexpr_catalog_docs<MetaType, DocPolicy>();
          doc_lookup = internal::make_field_doc_lookup<MetaType, DocPolicy>();
        }
        if constexpr (kHasDirectDocs || kHasFlattenDocs) {
          if constexpr (!internal::all_marker_processors_v<ProcessorsType> ||
                        internal::metadata_has_field_renames_v<MetaType>) {
            using RawNT = internal::ptr_named_tuple_t<U>;
            if constexpr (RawNT::size() > 0 &&
                          NamedTupleType::size() >= RawNT::size()) {
              // Processors such as rfl::AddStructName prepend synthetic fields
              // before U's real members. Shift raw_names by the prefix length
              // so index i aligns with NamedTupleType's field i.
              static constexpr auto raw_names =
                  []<size_t... _is>(std::index_sequence<_is...>) {
                    constexpr size_t prefix =
                        NamedTupleType::size() - RawNT::size();
                    std::array<std::string_view, NamedTupleType::size()> arr{};
                    ((arr[prefix + _is] =
                          tuple_element_t<_is, typename RawNT::Fields>::name()),
                     ...);
                    return arr;
                  }(std::make_index_sequence<RawNT::size()>());
              raw_names_span = raw_names;
            }
          }
        }
        constexpr std::size_t kFlattenOffset = []() consteval -> std::size_t {
          if constexpr (!kHasFlattenDocs ||
                        internal::all_marker_processors_v<ProcessorsType>) {
            return 0;
          } else {
            using RawNT = internal::ptr_named_tuple_t<U>;
            constexpr std::size_t kPrefix =
                NamedTupleType::size() >= RawNT::size()
                    ? (NamedTupleType::size() - RawNT::size())
                    : 0;
            return kPrefix + internal::metadata_field_offset_v<U>;
          }
        }();
        using SchemaMetaTraits = typename LazySchemaMetaTraits<
            U, NamedTupleType,
            internal::metadata_has_wire_traits_v<MetaType>>::type;
        constexpr bool kNeedSchemaDefaults =
            internal::has_default_val_v<U> ||
            ((internal::metadata_struct_default_if_missing_v<MetaType> ||
              internal::metadata_has_field_defaults_v<MetaType> ||
              internal::metadata_has_field_skip_read_v<MetaType>) &&
             std::is_default_constructible_v<DefaultsType>);
        if constexpr (kNeedSchemaDefaults) {
          static_assert(
              requires { DefaultsType{}; },
              "A struct with rfl::DefaultVal fields must be "
              "default-constructible, because the default values "
              "come from a default-constructed instance.");
          auto defaults = DefaultsType{};
          auto view =
              ProcessorsType::template process<DefaultsType>(to_view(defaults));
          (*_definitions)[key] =
              Parser<R, W, NamedTupleType, ProcessorsType>::
                  template to_schema_with_docs<decltype(view), SchemaMetaTraits,
                                               FlattenOwner, kFlattenOffset>(
                      _definitions, &view, doc_lookup, raw_names_span);
        } else {
          (*_definitions)[key] =
              Parser<R, W, NamedTupleType, ProcessorsType>::
                  template to_schema_with_docs<void, SchemaMetaTraits,
                                               FlattenOwner, kFlattenOffset>(
                      _definitions, static_cast<void*>(nullptr), doc_lookup,
                      raw_names_span);
        }
      }

      if constexpr (has_struct_doc_v<MetaType, DocPolicy>) {
        auto desc = struct_doc<MetaType, DocPolicy>();
        if (!desc.empty()) {
          (*_definitions)[key] = schema::wrap_description(
              std::move((*_definitions)[key]), std::move(desc));
        }
      }
    }
    return Type{Type::Reference{name}};
  }

  template <class U>
  static schema::Type make_validated(
      std::map<std::string, schema::Type>* _definitions) {
    using Type = schema::Type;
    using ReflectionType = std::remove_cvref_t<typename U::ReflectionType>;
    using ValidationType = std::remove_cvref_t<typename U::ValidationType>;
    using HookTraits =
        validator_schema_detail::ValidatorSchemaTypeTraits<ValidationType,
                                                           ReflectionType>;
    static_assert(
        HookTraits::count <= 1,
        "At most one validator in rfl::AllOf / rfl::Validator may define "
        "to_schema_type().");
    auto base_type = [&]() -> Type {
      if constexpr (HookTraits::count == 1) {
        return HookTraits::invoke(_definitions);
      } else {
        return Parser<R, W, ReflectionType, ProcessorsType>::to_schema(
            _definitions);
      }
    }();
    return Type{Type::Validated{
        .type_ = Ref<Type>::make(std::move(base_type)),
        .validation_ = ValidationType::template to_schema<ReflectionType>()}};
  }

  /// The way this works is that we allocate space on the stack in this size
  /// of the struct in which we then write the individual fields using views
  /// and placement new. This is how we deal with the fact that some fields
  /// might not be default-constructible.
  static RFL_ALWAYS_INLINE Result<T> read_struct(const R& _r,
                                                 const InputVarType& _var) {
    alignas(T) unsigned char buf[sizeof(T)]{};
    auto ptr = internal::ptr_cast<T*>(&buf);
    auto raw_view = to_view(*ptr);
    using RawViewType = std::remove_cvref_t<decltype(raw_view)>;
    auto view = ProcessorsType::template process<T>(std::move(raw_view));
    using ViewType = std::remove_cvref_t<decltype(view)>;
    using MetaTraits = struct_meta_traits_t<T, RawViewType, ViewType>;
    auto [set, err] =
        Parser<R, W, ViewType, ProcessorsType>::template read_view<MetaTraits>(
            _r, _var, &view);
    if (err) [[unlikely]] {
      call_destructors_where_necessary(set, &view);
      return error(std::move(*err));
    }
    auto res = Result<T>(std::move(*ptr));
    call_destructors_where_necessary(set, &view);
    return res;
  }

  /// This is actually more straight-forward than the standard case - we
  /// just allocate a struct and then fill it. But it is less efficient and
  /// it assumes that all values on the struct have a default constructor,
  /// so we only use it when the DefaultIfMissing preprocessor is added.
  static Result<T> read_struct_with_default(const R& _r,
                                            const InputVarType& _var) {
    static_assert(
        (!internal::has_default_val_v<T> &&
         !internal::metadata_struct_default_if_missing_v<
             internal::metadata_target_t<T>>) ||
            requires { T{}; },
        "A struct with rfl::DefaultVal fields or "
        "rfl::WireMetadata<T>::default_if_missing / "
        "rfl::Metadata<T>::default_if_missing = true must be "
        "default-constructible, because the default values come "
        "from a default-constructed instance.");
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      // This might fail, for instance if the default value of a field does not
      // satisfy its validator. The outer handler is for this line only.
      auto t = T{};
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        auto raw_view = to_view(t);
        using RawViewType = std::remove_cvref_t<decltype(raw_view)>;
        auto view = ProcessorsType::template process<T>(std::move(raw_view));
        using ViewType = std::remove_cvref_t<decltype(view)>;
        using MetaTraits = struct_meta_traits_t<T, RawViewType, ViewType>;
        auto err = Parser<R, W, ViewType, ProcessorsType>::
            template read_view_with_default<MetaTraits>(_r, _var, &view);
        if (err) [[unlikely]] {
          return error(std::move(*err));
        }
        return t;
#if RFL_HAS_EXCEPTIONS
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
#endif
  }

  /// The error returned by read_struct_with_default when T{} throws. On its
  /// own, the exception reads as if the input was wrong, so we name the struct
  /// and explain why it was default-constructed.
  RFL_COLD static Error default_construction_error(const char* _what) {
    using MetaTarget = internal::metadata_target_t<T>;
    const std::string reason =
        internal::has_default_val_v<T>
            ? "it contains rfl::DefaultVal"
            : ((internal::metadata_struct_default_if_missing_v<MetaTarget> ||
                internal::metadata_has_field_defaults_v<MetaTarget> ||
                internal::metadata_has_field_skip_read_v<MetaTarget>)
                   ? "rfl::WireMetadata<T> / rfl::Metadata<T> enables default values"
                   : "it is read with rfl::DefaultIfMissing");
    return Error(
        "Could not default-construct " + type_name_t<T>().str() +
        ", which is required because " + reason +
        ". Give every field a valid default value. Original error: " + _what);
  }
};

}  // namespace rfl::parsing

#endif

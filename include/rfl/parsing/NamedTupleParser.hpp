#ifndef RFL_PARSING_NAMEDTUPLEPARSER_HPP_
#define RFL_PARSING_NAMEDTUPLEPARSER_HPP_

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/emit_record.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/unwrap_field.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "RecordSlots.hpp"
#include "ViewReader.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "supports_comments.hpp"

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

namespace output_detail {

/// Writers that must know the exact number of emitted object entries before
/// writing the first key (e.g. MessagePack, UBJSON) opt in by setting
/// `static constexpr bool requires_exact_object_size = true;`.
template <class W>
inline constexpr bool requires_exact_object_size_v = []() consteval {
  if constexpr (requires { W::requires_exact_object_size; }) {
    return static_cast<bool>(W::requires_exact_object_size);
  } else {
    return false;
  }
}();

}  // namespace output_detail

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
class NamedTupleParser {
 public:
  using InputObjectType = typename R::InputObjectType;
  using InputArrayType = typename R::InputArrayType;
  using InputVarType = typename R::InputVarType;

  using OutputObjectType = typename W::OutputObjectType;
  using OutputArrayType = typename W::OutputArrayType;
  using OutputVarType = typename W::OutputVarType;

  using OutputObjectOrArrayType =
      std::conditional_t<_no_field_names, OutputArrayType, OutputObjectType>;

  using ParentType = Parent<W>;
  using NamedTupleType = NamedTuple<FieldTypes...>;
  static constexpr bool ignore_empty_containers_ = _ignore_empty_containers;
  static constexpr bool all_required_ = _all_required;
  static constexpr bool no_field_names_ = _no_field_names;

  static constexpr size_t size_ = NamedTupleType::size();

  /**
   * @brief Reads a named tuple from the input, evaluating `wire::skip_input`
   * against `Owner` (allowing structural wrappers to preserve owner-scoped
   * wire rules).
   */
  template <class Owner>
  static Result<NamedTupleType> read_for_owner(const R& _r,
                                               const InputVarType& _var) {
    using Slots =
        RecordSlotsFor<NamedTupleType, ProcessorsType, _all_required,
                       _ignore_empty_containers, _no_field_names, Owner>;
    try {
      return Slots::template read<R, W>(_r, _var);
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while reading named tuple.");
    }
  }

  /**
   * @brief Reads a named tuple from the input.
   */
  static Result<NamedTupleType> read(const R& _r, const InputVarType& _var) {
    return read_for_owner<NamedTupleType>(_r, _var);
  }

  template <class Owner = void, bool FromRecord = false>
  static auto read_view(const R& reader, const InputVarType& input,
                        NamedTupleType* view) {
    return read_view_fields<R, W, ProcessorsType, _all_required,
                            _ignore_empty_containers, _no_field_names,
                            Storage::raw, Owner, FromRecord>(
        reader, input, *view, std::make_index_sequence<size_>{});
  }

  template <class Owner = void>
  static auto read_view_with_default(const R& reader, const InputVarType& input,
                                     NamedTupleType* view) {
    return read_view_fields<R, W, ProcessorsType, _all_required,
                            _ignore_empty_containers, _no_field_names,
                            Storage::live, Owner>(
        reader, input, *view, std::make_index_sequence<size_>{});
  }

  /**
   * @brief Writes a named tuple through the single shared declaration-order D3
   * emission policy (`internal::emit_record_fields`).
   */
  template <class Owner, bool NonNullOuterPtrs = false, class P>
  static RFL_ALWAYS_INLINE void write_for_owner(
      const W& _w, const NamedTuple<FieldTypes...>& _tup, const P& _parent) {
    if constexpr (_no_field_names) {
      auto arr = ParentType::add_array(_w, size_, _parent);
      build_object<Owner, NonNullOuterPtrs>(
          _w, _tup, &arr, std::make_integer_sequence<int, size_>());
      _w.end_array(&arr);
    } else if constexpr (output_detail::requires_exact_object_size_v<W>) {
      write_counted_object<Owner, NonNullOuterPtrs>(
          _w, _tup, _parent, std::make_integer_sequence<int, size_>());
    } else {
      auto obj = ParentType::add_object(_w, size_, _parent);
      build_object<Owner, NonNullOuterPtrs>(
          _w, _tup, &obj, std::make_integer_sequence<int, size_>());
      _w.end_object(&obj);
    }
  }

  template <class P>
  static void write(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                    const P& _parent) {
    write_for_owner<void>(_w, _tup, _parent);
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` so non-schema
  /// read/write translation units do not include schema machinery (SIMP-76).
  template <typename Owner = void, typename View = void>
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions,
      View* _view = nullptr);

 private:
  struct ParserWriterSink {
    const W& writer;

    template <class U>
    static consteval bool is_custom_writer() noexcept {
      using P = Parser<R, W, U, ProcessorsType>;
      if constexpr (requires { typename P::DefaultDispatch; }) {
        return !std::is_same_v<typename P::DefaultDispatch, P>;
      } else {
        return true;
      }
    }

    template <internal::StringLiteral Name, int PriorState = -1>
    static auto make_static_parent(OutputObjectOrArrayType* _ptr) {
      if constexpr (_no_field_names) {
        return typename ParentType::Array{_ptr};
      } else if constexpr (requires(const W& w, typename W::OutputObjectType* o) {
                             w.template add_null_to_object_static<Name, PriorState>(o);
                           }) {
        return typename ParentType::template StaticObject<Name, PriorState>{_ptr};
      } else if constexpr (HasPreparedKey<W>) {
        return ParentType::Object::template from_static<Name>(_ptr);
      } else {
        return typename ParentType::Object{Name.string_view(), _ptr};
      }
    }

    template <class Parent>
    static auto as_attribute(const Parent& _parent) {
      if constexpr (_no_field_names) {
        return _parent;
      } else {
        return _parent.as_attribute();
      }
    }

    template <class LeafT, class Parent>
    RFL_ALWAYS_INLINE void write_leaf(const LeafT& leaf, const Parent& parent,
                                      const std::string* comment) const {
      using U = std::remove_cvref_t<LeafT>;
      if constexpr (internal::is_basic_type_v<U> &&
                    !internal::has_write_reflector<U> &&
                    !is_custom_writer<U>()) {
        ParentType::add_value(writer, leaf, parent);
      } else if constexpr (ParentType::template is_static_object_v<Parent> &&
                           !internal::is_static_object_safe_builtin<
                               U, ParserWriterSink>()) {
        Parser<R, W, U, ProcessorsType>::write(writer, leaf,
                                               parent.to_object());
      } else {
        Parser<R, W, U, ProcessorsType>::write(writer, leaf, parent);
      }
      if constexpr (supports_comments<W>) {
        if (comment != nullptr) {
          ParentType::add_comment(writer, *comment, parent);
        }
      }
    }

    template <class Parent>
    RFL_ALWAYS_INLINE void write_null(const Parent& parent,
                                      const std::string* comment) const {
      ParentType::add_null(writer, parent);
      if constexpr (supports_comments<W>) {
        if (comment != nullptr) {
          ParentType::add_comment(writer, *comment, parent);
        }
      }
    }

    template <class V>
    void write_extra(const std::string& k, const V& v,
                     OutputObjectOrArrayType* _ptr) const {
      const auto parent = make_dynamic_parent(k, _ptr);
      Parser<R, W, std::remove_cvref_t<V>, ProcessorsType>::write(writer, v,
                                                                  parent);
    }
  };

  template <class V>
  static consteval bool is_static_skip() noexcept {
    return internal::is_static_skip_field<
        V, ProcessorsType, _all_required, _ignore_empty_containers,
        _no_field_names, schemaful::IsSchemafulWriter<W>, ParserWriterSink>();
  }

  template <class T>
  struct RemoveAllPointers {
    using type = std::remove_cvref_t<T>;
  };
  template <class T>
  struct RemoveAllPointers<T*> {
    using type = typename RemoveAllPointers<std::remove_cv_t<T>>::type;
  };
  template <class T>
  using remove_all_pointers_t =
      typename RemoveAllPointers<std::remove_cvref_t<T>>::type;

  template <int _i, class Owner, class V>
  static std::size_t counted_field_entries(const V& value) {
    using U = std::remove_cvref_t<V>;
    if constexpr (is_static_skip<U>()) {
      return 0U;
    } else if constexpr (wire::Rules<remove_all_pointers_t<U>, ProcessorsType,
                                     _all_required,
                                     _ignore_empty_containers>::omit_omittable &&
                         !_no_field_names &&
                         !schemaful::IsSchemafulWriter<W>) {
      return internal::is_counted_omittable_absent<
                 U, ProcessorsType, _all_required, _ignore_empty_containers,
                 _no_field_names, schemaful::IsSchemafulWriter<W>,
                 ParserWriterSink>(value)
                 ? 0U
                 : 1U;
    } else if constexpr (internal::is_extra_field_slot_v<U>) {
      const auto* extra_ptr = internal::deref_extra_slot(value);
      return extra_ptr ? internal::unwrap_field_value(*extra_ptr).size() : 0U;
    } else {
      return 1U;
    }
  }

  template <int _i, class Owner>
  static void validate_extra_if_present(const NamedTuple<FieldTypes...>& _tup) {
    {
      using FieldType = internal::nth_element_t<_i, FieldTypes...>;
      using ValueType = std::remove_cvref_t<typename FieldType::Type>;
      if constexpr (internal::is_extra_field_slot_v<ValueType> &&
                    !is_static_skip<ValueType>()) {
        const auto* extra_ptr = internal::deref_extra_slot(rfl::get<_i>(_tup));
        if (!extra_ptr) {
          return;
        }
        internal::check_extra_collisions<NamedTupleType>(
            internal::unwrap_field_value(*extra_ptr));
      }
    }
  }

  template <class Owner, bool NonNullOuterPtrs = false, class P, int... _is>
  static void write_counted_object(const W& _w,
                                   const NamedTuple<FieldTypes...>& _tup,
                                   const P& _parent,
                                   std::integer_sequence<int, _is...>) {
    static_assert(
        _all_required,
        "Counted writers (`requires_exact_object_size`) currently require "
        "`_all_required = true` (e.g. MessagePack, UBJSON) so exact map "
        "counts are known without buffering or repeating conversions.");
    // Check ExtraFields collisions BEFORE emitting the object header so a
    // colliding key never produces a truncated binary stream.
    (validate_extra_if_present<_is, Owner>(_tup), ...);
    const std::size_t exact_count =
        (counted_field_entries<_is, Owner>(rfl::get<_is>(_tup)) + ... +
         std::size_t{0});
    auto obj = ParentType::add_object(_w, exact_count, _parent);
    build_object<Owner, NonNullOuterPtrs>(
        _w, _tup, &obj, std::integer_sequence<int, _is...>{},
        /*skip_extra_check=*/true);
    _w.end_object(&obj);
  }

  template <class Owner, bool NonNullOuterPtrs = false, int... _is>
  static RFL_ALWAYS_INLINE void build_object(
      const W& _w, const NamedTuple<FieldTypes...>& _tup,
      OutputObjectOrArrayType* _ptr, std::integer_sequence<int, _is...> _seq,
      const bool skip_extra_check = false) {
    ParserWriterSink sink{_w};
    internal::emit_record_fields<NamedTupleType, ProcessorsType, _all_required,
                                 _ignore_empty_containers, _no_field_names,
                                 schemaful::IsSchemafulWriter<W>, Owner,
                                 NonNullOuterPtrs>(sink, _tup, _ptr,
                                                   skip_extra_check, _seq);
  }

  static auto make_dynamic_parent(const std::string_view& _name,
                                  OutputObjectOrArrayType* _ptr) {
    if constexpr (_no_field_names) {
      return typename ParentType::Array{_ptr};
    } else {
      return typename ParentType::Object{_name, _ptr};
    }
  }
};

}  // namespace rfl::parsing

#endif

#ifndef RFL_PARSING_PARENT_HPP_
#define RFL_PARSING_PARENT_HPP_

#include <string_view>
#include <type_traits>

#include "../always_false.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "supports_attributes.hpp"
#include "supports_comments.hpp"

namespace rfl::parsing {

/// Opt-in capability for format writers that pre-encode static wire keys
/// locally at compile time (e.g. JSON quoted+escaped keys, MessagePack/CBOR
/// length-prefixed binary keys). Format bytes stay local to the writer and
/// never leak into shared reflection metadata.
template <class W>
concept HasPreparedKey = requires {
  typename W::PreparedKeyType;
} && requires(const typename W::PreparedKeyType& pk) {
  { pk.valid() } -> std::convertible_to<bool>;
};

/// Opt-in capability for JSON writers that accept pre-validated raw JSON text
/// directly without building an intermediate DOM.
template <class W>
concept HasRawJsonWriter = requires(const W& w, std::string_view raw,
                                    typename W::OutputArrayType* arr,
                                    typename W::OutputObjectType* obj,
                                    std::string_view key) {
  w.raw_json_as_root(raw);
  w.add_raw_json_to_array(raw, arr);
  w.add_raw_json_to_object(key, raw, obj);
};

template <class W>
struct Parent {
  using OutputArrayType = typename W::OutputArrayType;
  using OutputObjectType = typename W::OutputObjectType;
  using OutputVarType = typename W::OutputVarType;

  struct Array {
    OutputArrayType* arr_;
  };

  // The key and value of a typed map entry are serialized in that order.
  template <class T>
  struct MapEntry {
    T* entry_;
  };

  // For schemaful formats only.
  template <class T>
  struct Map {
    std::string_view name_;
    T* map_;
  };

  struct EmptyPreparedKey {
    constexpr bool valid() const noexcept { return false; }
  };

  template <class WriterT, bool HasKey = HasPreparedKey<WriterT>>
  struct PreparedKeyOf {
    using type = EmptyPreparedKey;
  };
  template <class WriterT>
  struct PreparedKeyOf<WriterT, true> {
    using type = typename WriterT::PreparedKeyType;
  };

  using StoredPreparedKey = typename PreparedKeyOf<W>::type;

  struct Object {
    std::string_view name_;
    OutputObjectType* obj_;
    bool is_attribute_ = false;
    [[no_unique_address]] StoredPreparedKey prepared_{};

    Object as_attribute() const {
      return Object{name_, obj_, true, prepared_};
    }

    template <internal::StringLiteral Name>
    static Object from_static(OutputObjectType* obj) noexcept {
      if constexpr (HasPreparedKey<W>) {
        return Object{Name.string_view(), obj, false,
                      W::template prepare_key<Name>()};
      } else {
        return Object{Name.string_view(), obj, false, {}};
      }
    }
  };

  template <internal::StringLiteral Name, int PriorState = -1>
  struct StaticObject {
    static constexpr auto kName = Name;
    static constexpr int kPrior = PriorState;
    OutputObjectType* obj_;
    bool is_attribute_ = false;
    StaticObject as_attribute() const { return StaticObject{obj_, true}; }
    Object to_object() const noexcept {
      Object o = Object::template from_static<Name>(obj_);
      o.is_attribute_ = is_attribute_;
      return o;
    }
  };

  template <class T>
  struct is_static_object : std::false_type {};
  template <internal::StringLiteral Name, int PriorState>
  struct is_static_object<StaticObject<Name, PriorState>> : std::true_type {};
  template <class T>
  static constexpr bool is_static_object_v =
      is_static_object<std::remove_cvref_t<T>>::value;

  // For schemaful formats only.
  template <class T>
  struct Union {
    size_t index_;
    T* union_;
  };

  struct Root {};

  /**
   * @brief Adds an array to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @param _w The writer to use.
   * @param _size The size of the array.
   * @param _parent The parent object.
   * @return The new array.
   */
  template <class ParentType>
  RFL_ALWAYS_INLINE static OutputArrayType add_array(const W& _w,
                                                     const size_t _size,
                                                     const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      return _w.template add_array_to_object_static<Type::kName, Type::kPrior>(_size, _parent.obj_);
    } else if constexpr (std::is_same<Type, Array>()) {
      return _w.add_array_to_array(_size, _parent.arr_);

    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_array_to_map_entry(_size, _parent.entry_);

    } else if constexpr (std::is_same<Type, Object>()) {
      if constexpr (HasPreparedKey<W> &&
                    requires {
                      _w.add_array_to_object(_parent.name_, _parent.prepared_,
                                             _size, _parent.obj_);
                    }) {
        if (_parent.prepared_.valid()) {
          return _w.add_array_to_object(_parent.name_, _parent.prepared_, _size,
                                        _parent.obj_);
        }
      } else if constexpr (HasPreparedKey<W> &&
                           requires {
                             _w.add_array_to_object(_parent.prepared_, _size,
                                                    _parent.obj_);
                           }) {
        if (_parent.prepared_.valid()) {
          return _w.add_array_to_object(_parent.prepared_, _size, _parent.obj_);
        }
      }
      return _w.add_array_to_object(_parent.name_, _size, _parent.obj_);

    } else if constexpr (std::is_same<Type, Root>()) {
      return _w.array_as_root(_size);

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      if constexpr (std::is_same<Type, Map<typename W::OutputMapType>>()) {
        return _w.add_array_to_map(_parent.name_, _size, _parent.map_);
      } else if constexpr (std::is_same<Type,
                                        Union<typename W::OutputUnionType>>()) {
        return _w.add_array_to_union(_parent.index_, _size, _parent.union_);
      } else {
        static_assert(always_false_v<Type>, "Unsupported option.");
      }

    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  template <class ParentType>
  RFL_ALWAYS_INLINE static void add_empty_array(const W& _w,
                                                const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      _w.template add_empty_array_to_object_static<Type::kName, Type::kPrior>(_parent.obj_);
      return;
    } else if constexpr (std::is_same_v<Type, Object> && HasPreparedKey<W> &&
                  requires {
                    _w.add_empty_array_to_object(_parent.name_, _parent.prepared_,
                                                 _parent.obj_);
                  }) {
      if (_parent.prepared_.valid()) {
        _w.add_empty_array_to_object(_parent.name_, _parent.prepared_, _parent.obj_);
        return;
      }
      _w.add_empty_array_to_object(_parent.name_, _parent.obj_);
      return;
    } else if constexpr (std::is_same_v<Type, Array> &&
                         requires { _w.add_empty_array_to_array(_parent.arr_); }) {
      _w.add_empty_array_to_array(_parent.arr_);
      return;
    } else if constexpr (std::is_same_v<Type, Root> &&
                         requires { _w.empty_array_as_root(); }) {
      _w.empty_array_as_root();
      return;
    } else {
      auto arr = add_array(_w, std::size_t{0}, _parent);
      _w.end_array(&arr);
    }
  }

  template <class ParentType>
  RFL_ALWAYS_INLINE static void add_empty_object(const W& _w,
                                                 const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      _w.template add_empty_object_to_object_static<Type::kName, Type::kPrior>(_parent.obj_);
      return;
    } else if constexpr (std::is_same_v<Type, Object> && HasPreparedKey<W> &&
                  requires {
                    _w.add_empty_object_to_object(_parent.name_, _parent.prepared_,
                                                  _parent.obj_);
                  }) {
      if (_parent.prepared_.valid()) {
        _w.add_empty_object_to_object(_parent.name_, _parent.prepared_, _parent.obj_);
        return;
      }
      _w.add_empty_object_to_object(_parent.name_, _parent.obj_);
      return;
    } else if constexpr (std::is_same_v<Type, Array> &&
                         requires { _w.add_empty_object_to_array(_parent.arr_); }) {
      _w.add_empty_object_to_array(_parent.arr_);
      return;
    } else if constexpr (std::is_same_v<Type, Root> &&
                         requires { _w.empty_object_as_root(); }) {
      _w.empty_object_as_root();
      return;
    } else {
      auto obj = add_object(_w, std::size_t{0}, _parent);
      _w.end_object(&obj);
    }
  }

  /// Adds a fixed-size array, omitting its length when the writer supports it.
  template <class ParentType>
  static OutputArrayType add_fixed_array(const W& _w, const size_t _size,
                                         const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (!requires { _w.fixed_array_as_root(_size); }) {
      return add_array(_w, _size, _parent);
    } else if constexpr (is_static_object_v<Type>) {
      return add_fixed_array(_w, _size, _parent.to_object());
    } else if constexpr (std::is_same_v<Type, Array>) {
      return _w.add_fixed_array_to_array(_size, _parent.arr_);
    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_fixed_array_to_map_entry(_size, _parent.entry_);
    } else if constexpr (std::is_same_v<Type, Object>) {
      return _w.add_fixed_array_to_object(_parent.name_, _size, _parent.obj_);
    } else if constexpr (std::is_same_v<Type, Root>) {
      return _w.fixed_array_as_root(_size);
    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      if constexpr (std::is_same_v<Type, Map<typename W::OutputMapType>>) {
        return _w.add_fixed_array_to_map(_parent.name_, _size, _parent.map_);
      } else if constexpr (std::is_same_v<Type,
                                          Union<typename W::OutputUnionType>>) {
        return _w.add_fixed_array_to_union(_parent.index_, _size,
                                           _parent.union_);
      } else {
        static_assert(always_false_v<Type>, "Unsupported option.");
      }
    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  /**
   * @brief Adds a comment to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @param _w The writer to use.
   * @param _comment The comment to add.
   * @param _parent The parent object.
   */
  template <class ParentType>
  static void add_comment(const W& _w, std::string_view _comment,
                          const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (supports_comments<W>) {
      if constexpr (std::is_same<Type, Array>()) {
        _w.add_comment_to_array(_comment, _parent.arr_);

      } else if constexpr (std::is_same<Type, Object>() ||
                           is_static_object_v<Type>) {
        _w.add_comment_to_object(_comment, _parent.obj_);
      }
    }
  }

  /**
   * @brief Adds a map to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @param _w The writer to use.
   * @param _size The size of the map.
   * @param _parent The parent object.
   * @return The new map.
   */
  template <class ParentType>
  static auto add_map(const W& _w, const size_t _size,
                      const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      return add_map(_w, _size, _parent.to_object());
    } else if constexpr (std::is_same<Type, Array>()) {
      return _w.add_map_to_array(_size, _parent.arr_);

    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_map_to_map_entry(_size, _parent.entry_);

    } else if constexpr (std::is_same<Type, Map<typename W::OutputMapType>>()) {
      return _w.add_map_to_map(_parent.name_, _size, _parent.map_);

    } else if constexpr (std::is_same<Type, Object>()) {
      return _w.add_map_to_object(_parent.name_, _size, _parent.obj_);

    } else if constexpr (std::is_same<Type,
                                      Union<typename W::OutputUnionType>>()) {
      return _w.add_map_to_union(_parent.index_, _size, _parent.union_);

    } else if constexpr (std::is_same<Type, Root>()) {
      return _w.map_as_root(_size);

    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  /**
   * @brief Adds an object to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @param _w The writer to use.
   * @param _size The size of the object.
   * @param _parent The parent object.
   * @return The new object.
   */
  template <class ParentType>
  RFL_ALWAYS_INLINE static OutputObjectType add_object(
      const W& _w, const size_t _size, const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      return _w.template add_object_to_object_static<Type::kName, Type::kPrior>(_size, _parent.obj_);
    } else if constexpr (std::is_same<Type, Array>()) {
      return _w.add_object_to_array(_size, _parent.arr_);

    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_object_to_map_entry(_size, _parent.entry_);

    } else if constexpr (std::is_same<Type, Object>()) {
      if constexpr (HasPreparedKey<W> &&
                    requires {
                      _w.add_object_to_object(_parent.name_, _parent.prepared_,
                                              _size, _parent.obj_);
                    }) {
        if (_parent.prepared_.valid()) {
          return _w.add_object_to_object(_parent.name_, _parent.prepared_,
                                         _size, _parent.obj_);
        }
      } else if constexpr (HasPreparedKey<W> &&
                           requires {
                             _w.add_object_to_object(_parent.prepared_, _size,
                                                     _parent.obj_);
                           }) {
        if (_parent.prepared_.valid()) {
          return _w.add_object_to_object(_parent.prepared_, _size,
                                         _parent.obj_);
        }
      }
      return _w.add_object_to_object(_parent.name_, _size, _parent.obj_);

    } else if constexpr (std::is_same<Type, Root>()) {
      return _w.object_as_root(_size);

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      if constexpr (std::is_same<Type, Map<typename W::OutputMapType>>()) {
        return _w.add_object_to_map(_parent.name_, _size, _parent.map_);
      } else if constexpr (std::is_same<Type,
                                        Union<typename W::OutputUnionType>>()) {
        return _w.add_object_to_union(_parent.index_, _size, _parent.union_);
      } else {
        static_assert(always_false_v<Type>, "Unsupported option.");
      }

    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  /**
   * @brief Adds a null value to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @param _w The writer to use.
   * @param _parent The parent object.
   * @return The new null value.
   */
  template <class ParentType>
  RFL_ALWAYS_INLINE static OutputVarType add_null(const W& _w,
                                                  const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      if constexpr (supports_attributes<std::remove_cvref_t<W>>) {
        return add_null(_w, _parent.to_object());
      } else {
        return _w.template add_null_to_object_static<Type::kName, Type::kPrior>(_parent.obj_);
      }
    } else if constexpr (std::is_same<Type, Array>()) {
      return _w.add_null_to_array(_parent.arr_);

    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_null_to_map_entry(_parent.entry_);

    } else if constexpr (std::is_same<Type, Object>()) {
      if constexpr (supports_attributes<std::remove_cvref_t<W>>) {
        return _w.add_null_to_object(_parent.name_, _parent.obj_,
                                     _parent.is_attribute_);
      } else {
        if constexpr (HasPreparedKey<W> &&
                      requires {
                        _w.add_null_to_object(_parent.name_, _parent.prepared_,
                                              _parent.obj_);
                      }) {
          if (_parent.prepared_.valid()) {
            return _w.add_null_to_object(_parent.name_, _parent.prepared_,
                                         _parent.obj_);
          }
        } else if constexpr (HasPreparedKey<W> &&
                             requires {
                               _w.add_null_to_object(_parent.prepared_,
                                                     _parent.obj_);
                             }) {
          if (_parent.prepared_.valid()) {
            return _w.add_null_to_object(_parent.prepared_, _parent.obj_);
          }
        }
        return _w.add_null_to_object(_parent.name_, _parent.obj_);
      }

    } else if constexpr (std::is_same<Type, Root>()) {
      return _w.null_as_root();

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      if constexpr (std::is_same<Type, Map<typename W::OutputMapType>>()) {
        return _w.add_null_to_map(_parent.name_, _parent.map_);
      } else if constexpr (std::is_same<Type,
                                        Union<typename W::OutputUnionType>>()) {
        return _w.add_null_to_union(_parent.index_, _parent.union_);
      } else {
        static_assert(always_false_v<Type>, "Unsupported option.");
      }

    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  /**
   * @brief Adds a union to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @param _w The writer to use.
   * @param _parent The parent object.
   * @return The new union.
   */
  template <class ParentType>
  static auto add_union(const W& _w, const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      return add_union(_w, _parent.to_object());
    } else if constexpr (std::is_same<Type, Array>()) {
      return _w.add_union_to_array(_parent.arr_);

    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_union_to_map_entry(_parent.entry_);

    } else if constexpr (std::is_same<Type, Map<typename W::OutputMapType>>()) {
      return _w.add_union_to_map(_parent.name_, _parent.map_);

    } else if constexpr (std::is_same<Type, Object>()) {
      return _w.add_union_to_object(_parent.name_, _parent.obj_);

    } else if constexpr (std::is_same<Type,
                                      Union<typename W::OutputUnionType>>()) {
      return _w.add_union_to_union(_parent.index_, _parent.union_);

    } else if constexpr (std::is_same<Type, Root>()) {
      return _w.union_as_root();

    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  /**
   * @brief Adds a value to the parent.
   *
   * @tparam ParentType The type of the parent.
   * @tparam T The type of the value.
   * @param _w The writer to use.
   * @param _var The value to add.
   * @param _parent The parent object.
   * @return The new value.
   */
  template <class ParentType, class T>
  RFL_ALWAYS_INLINE static OutputVarType add_value(const W& _w, const T& _var,
                                                   const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      if constexpr (supports_attributes<std::remove_cvref_t<W>>) {
        return add_value(_w, _var, _parent.to_object());
      } else {
        return _w.template add_value_to_object_static<Type::kName, Type::kPrior>(_var, _parent.obj_);
      }
    } else if constexpr (std::is_same<Type, Array>()) {
      return _w.add_value_to_array(_var, _parent.arr_);

    } else if constexpr (is_map_entry<Type>()) {
      return _w.add_value_to_map_entry(_var, _parent.entry_);

    } else if constexpr (std::is_same<Type, Object>()) {
      if constexpr (supports_attributes<std::remove_cvref_t<W>>) {
        return _w.add_value_to_object(_parent.name_, _var, _parent.obj_,
                                      _parent.is_attribute_);
      } else {
        if constexpr (HasPreparedKey<W> &&
                      requires {
                        _w.add_value_to_object(_parent.name_, _parent.prepared_,
                                               _var, _parent.obj_);
                      }) {
          if (_parent.prepared_.valid()) {
            return _w.add_value_to_object(_parent.name_, _parent.prepared_,
                                          _var, _parent.obj_);
          }
        } else if constexpr (HasPreparedKey<W> &&
                             requires {
                               _w.add_value_to_object(_parent.prepared_, _var,
                                                      _parent.obj_);
                             }) {
          if (_parent.prepared_.valid()) {
            return _w.add_value_to_object(_parent.prepared_, _var,
                                          _parent.obj_);
          }
        }
        return _w.add_value_to_object(_parent.name_, _var, _parent.obj_);
      }

    } else if constexpr (std::is_same<Type, Root>()) {
      return _w.value_as_root(_var);

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      if constexpr (std::is_same<Type, Map<typename W::OutputMapType>>()) {
        return _w.add_value_to_map(_parent.name_, _var, _parent.map_);
      } else if constexpr (std::is_same<Type,
                                        Union<typename W::OutputUnionType>>()) {
        return _w.add_value_to_union(_parent.index_, _var, _parent.union_);
      } else {
        static_assert(always_false_v<Type>, "Unsupported option.");
      }

    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

  /// Emits a pre-validated raw JSON slice directly into a supporting writer,
  /// preserving compiled `PreparedKeyType` fast paths on objects.
  template <class ParentType>
    requires HasRawJsonWriter<W>
  RFL_ALWAYS_INLINE static OutputVarType add_raw_json(
      const W& _w, const std::string_view _raw, const ParentType& _parent) {
    using Type = std::remove_cvref_t<ParentType>;
    if constexpr (is_static_object_v<Type>) {
      return _w.add_raw_json_to_object(Type::kName.string_view(), _raw, _parent.obj_);
    } else if constexpr (std::is_same_v<Type, Array>) {
      return _w.add_raw_json_to_array(_raw, _parent.arr_);
    } else if constexpr (std::is_same_v<Type, Object>) {
      if constexpr (HasPreparedKey<W> &&
                    requires {
                      _w.add_raw_json_to_object(_parent.name_,
                                                _parent.prepared_, _raw,
                                                _parent.obj_);
                    }) {
        if (_parent.prepared_.valid()) {
          return _w.add_raw_json_to_object(_parent.name_, _parent.prepared_,
                                           _raw, _parent.obj_);
        }
      } else if constexpr (HasPreparedKey<W> &&
                           requires {
                             _w.add_raw_json_to_object(_parent.prepared_, _raw,
                                                       _parent.obj_);
                           }) {
        if (_parent.prepared_.valid()) {
          return _w.add_raw_json_to_object(_parent.prepared_, _raw,
                                           _parent.obj_);
        }
      }
      return _w.add_raw_json_to_object(_parent.name_, _raw, _parent.obj_);
    } else if constexpr (std::is_same_v<Type, Root>) {
      return _w.raw_json_as_root(_raw);
    } else {
      static_assert(always_false_v<Type>, "Unsupported option.");
    }
  }

 private:
  template <class T>
  static constexpr bool is_map_entry() {
    if constexpr (requires { typename W::OutputMapEntryType; }) {
      return std::is_same_v<T, MapEntry<typename W::OutputMapEntryType>>;
    } else {
      return false;
    }
  }
};

}  // namespace rfl::parsing

#endif

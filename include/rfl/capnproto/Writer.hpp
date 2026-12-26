#ifndef RFL_CAPNPROTO_WRITER_HPP_
#define RFL_CAPNPROTO_WRITER_HPP_

#include <capnp/dynamic.h>
#include <kj/array.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Bytestring.hpp"
#include "../Vectorstring.hpp"
#include "../always_false.hpp"
#include "../common.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/ptr_cast.hpp"

namespace rfl::capnproto {

class RFL_API Writer {
 public:
  struct CapnProtoOutputArray {
    capnp::DynamicList::Builder val_;
    size_t ix_ = 0;
  };

  struct CapnProtoOutputMap {
    capnp::DynamicStruct::Builder val_;
    capnp::DynamicList::Builder entries_;
    capnp::StructSchema::Field key_field_;
    capnp::StructSchema::Field value_field_;
    size_t ix_ = 0;
  };

  struct CapnProtoOutputObject {
    capnp::DynamicStruct::Builder val_;
  };

  struct CapnProtoOutputUnion {
    capnp::DynamicStruct::Builder val_;
  };

  struct CapnProtoOutputVar {
    capnp::DynamicValue::Builder val_;
  };

  using OutputArrayType = CapnProtoOutputArray;
  using OutputMapType = CapnProtoOutputMap;
  using OutputObjectType = CapnProtoOutputObject;
  using OutputUnionType = CapnProtoOutputUnion;
  using OutputVarType = CapnProtoOutputVar;

  Writer(capnp::DynamicStruct::Builder* _root);

  ~Writer();

  template <class T>
  OutputArrayType array_as_root(const T /*_size*/) const {
    static_assert(always_false_v<T>,
                  "In Cap'n Proto, root values must always be structs.");
    throw std::runtime_error("Unsupported.");
  }

  template <class T>
  OutputMapType map_as_root(const T /*_size*/) const {
    static_assert(always_false_v<T>,
                  "In Cap'n Proto, root values must always be structs.");
    throw std::runtime_error("Unsupported.");
  }

  Writer::OutputObjectType object_as_root(const size_t _size) const;

  template <class T = int>
  OutputVarType null_as_root() const {
    static_assert(always_false_v<T>,
                  "In Cap'n Proto, root values must always be structs.");
    throw std::runtime_error("Unsupported.");
  }

  template <class T = int>
  OutputUnionType union_as_root() const {
    static_assert(always_false_v<T>,
                  "In Cap'n Proto, root values must always be structs.");
    throw std::runtime_error("Unsupported.");
  }

  template <class T>
  OutputVarType value_as_root(const T& /*_var*/) const {
    static_assert(always_false_v<T>,
                  "In Cap'n Proto, root values must always be structs.");
    throw std::runtime_error("Unsupported.");
  }

  OutputArrayType add_array_to_array(const size_t _size,
                                     OutputArrayType* _parent) const;

  OutputArrayType add_array_to_map(const std::string_view& _name,
                                   const size_t _size,
                                   OutputMapType* _parent) const;

  OutputArrayType add_array_to_object(const std::string_view& _name,
                                      const size_t _size,
                                      OutputObjectType* _parent) const;

  OutputArrayType add_array_to_union(const size_t _index, const size_t _size,
                                     OutputUnionType* _parent) const;

  OutputMapType add_map_to_array(const size_t _size,
                                 OutputArrayType* _parent) const;

  OutputMapType add_map_to_map(const std::string_view& _name,
                               const size_t _size,
                               OutputMapType* _parent) const;

  OutputMapType add_map_to_object(const std::string_view& _name,
                                  const size_t _size,
                                  OutputObjectType* _parent) const;

  OutputMapType add_map_to_union(const size_t _index, const size_t _size,
                                 OutputUnionType* _parent) const;

  OutputObjectType add_object_to_array(const size_t _size,
                                       OutputArrayType* _parent) const;

  OutputObjectType add_object_to_map(const std::string_view& _name,
                                     const size_t _size,
                                     OutputMapType* _parent) const;

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const size_t _size,
                                        OutputObjectType* _parent) const;

  OutputObjectType add_object_to_union(const size_t _index, const size_t _size,
                                       OutputUnionType* _parent) const;

  OutputUnionType add_union_to_array(OutputArrayType* _parent) const;

  OutputUnionType add_union_to_map(const std::string_view& _name,
                                   OutputMapType* _parent) const;

  OutputUnionType add_union_to_object(const std::string_view& _name,
                                      OutputObjectType* _parent) const;

  OutputUnionType add_union_to_union(const size_t _index,
                                     OutputUnionType* _parent) const;

  OutputVarType add_null_to_array(OutputArrayType* _parent) const;

  OutputVarType add_null_to_map(const std::string_view& _name,
                                OutputMapType* _parent) const;

  OutputVarType add_null_to_object(const std::string_view& _name,
                                   OutputObjectType* _parent) const;

  OutputVarType add_null_to_union(const size_t _index,
                                  OutputUnionType* _parent) const;

  template <class T>
  OutputVarType add_value_to_array(const T& _var,
                                   OutputArrayType* _parent) const {
    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++),
                        capnp::Text::Reader(_var.data(), _var.size()));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>,
                                      rfl::Bytestring>() ||
                         std::is_same<std::remove_cvref_t<T>,
                                      rfl::Vectorstring>()) {
      const auto array_ptr = kj::ArrayPtr<const kj::byte>(
          internal::ptr_cast<const unsigned char*>(_var.data()), _var.size());
      _parent->val_.set(safe_size_to_uint(_parent->ix_++),
                        capnp::Data::Reader(array_ptr));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++), _var);

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, float>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++), _var);

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, double>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++), _var);

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++),
                        static_cast<double>(_var));

    } else if constexpr (std::is_unsigned<std::remove_cvref_t<T>>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++),
                        static_cast<std::uint64_t>(_var));

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      _parent->val_.set(safe_size_to_uint(_parent->ix_++),
                        static_cast<std::int64_t>(_var));

    } else if constexpr (internal::is_literal_v<T>) {
      return add_value_to_array(_var.value(), _parent);

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
    return OutputVarType{};
  }

  template <class T>
  OutputVarType add_value_to_map(const std::string_view& _name, const T& _var,
                                 OutputMapType* _parent) const {
    auto entry = next_map_entry(_name, _parent);
    set_field_value(entry, _parent->value_field_, _var);
    return OutputVarType{};
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      _parent->val_.set(to_kj_string_ptr(_name),
                        capnp::Text::Reader(_var.data(), _var.size()));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>,
                                      rfl::Bytestring>() ||
                         std::is_same<std::remove_cvref_t<T>,
                                      rfl::Vectorstring>()) {
      const auto array_ptr = kj::ArrayPtr<const kj::byte>(
          internal::ptr_cast<const unsigned char*>(_var.data()), _var.size());
      _parent->val_.set(to_kj_string_ptr(_name),
                        capnp::Data::Reader(array_ptr));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      _parent->val_.set(to_kj_string_ptr(_name), _var);

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, float>()) {
      _parent->val_.set(to_kj_string_ptr(_name), _var);

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, double>()) {
      _parent->val_.set(to_kj_string_ptr(_name), _var);

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      _parent->val_.set(to_kj_string_ptr(_name), static_cast<double>(_var));

    } else if constexpr (std::is_unsigned<std::remove_cvref_t<T>>()) {
      _parent->val_.set(to_kj_string_ptr(_name),
                        static_cast<std::uint64_t>(_var));

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      _parent->val_.set(to_kj_string_ptr(_name),
                        static_cast<std::int64_t>(_var));

    } else if constexpr (internal::is_literal_v<T>) {
      return add_value_to_object(_name, _var.value(), _parent);

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
    return OutputVarType{};
  }

  template <class T>
  OutputVarType add_value_to_union(const size_t _index, const T& _var,
                                   OutputUnionType* _parent) const {
    const auto field =
        _parent->val_.getSchema().getFields()[safe_size_to_uint(_index)];
    set_field_value(_parent->val_, field, _var);
    return OutputVarType{};
  }

  void end_array(OutputArrayType* /*_arr*/) const {}

  void end_map(OutputMapType* /*_obj*/) const {}

  void end_object(OutputObjectType* /*_obj*/) const {}

 private:
  static unsigned int safe_size_to_uint(const size_t _size) {
    if (_size >
        static_cast<size_t>((std::numeric_limits<unsigned int>::max)())) {
      throw std::overflow_error(
          "size_t value is too big to fit into an unsigned int.");
    }
    return static_cast<unsigned int>(_size);
  }

  static capnp::DynamicStruct::Builder next_map_entry(
      const std::string_view _name, OutputMapType* _parent) {
    auto entry = _parent->entries_[safe_size_to_uint(_parent->ix_++)]
                     .as<capnp::DynamicStruct>();
    auto key_buf =
        entry.init(_parent->key_field_, safe_size_to_uint(_name.size()))
            .as<capnp::Text>();
    if (!_name.empty()) {
      std::memcpy(key_buf.begin(), _name.data(), _name.size());
    }
    return entry;
  }

  template <class T>
  static void set_field_value(capnp::DynamicStruct::Builder& _dst,
                              const capnp::StructSchema::Field _field,
                              const T& _var) {
    using Type = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<Type, std::string>) {
      _dst.set(_field, capnp::Text::Reader(_var.data(), _var.size()));
    } else if constexpr (std::is_same_v<Type, rfl::Bytestring> ||
                         std::is_same_v<Type, rfl::Vectorstring>) {
      const auto array_ptr = kj::ArrayPtr<const kj::byte>(
          internal::ptr_cast<const unsigned char*>(_var.data()), _var.size());
      _dst.set(_field, capnp::Data::Reader(array_ptr));
    } else if constexpr (std::is_same_v<Type, bool>) {
      _dst.set(_field, _var);
    } else if constexpr (std::is_same_v<Type, float>) {
      _dst.set(_field, _var);
    } else if constexpr (std::is_same_v<Type, double>) {
      _dst.set(_field, _var);
    } else if constexpr (std::is_floating_point_v<Type>) {
      _dst.set(_field, static_cast<double>(_var));
    } else if constexpr (std::is_unsigned_v<Type>) {
      _dst.set(_field, static_cast<std::uint64_t>(_var));
    } else if constexpr (std::is_integral_v<Type>) {
      _dst.set(_field, static_cast<std::int64_t>(_var));
    } else if constexpr (internal::is_literal_v<T>) {
      set_field_value(_dst, _field, _var.value());
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  kj::StringPtr to_kj_string_ptr(const std::string_view& _str) const {
    return kj::StringPtr(_str.data(), _str.size());
  }

 private:
  capnp::DynamicStruct::Builder* root_;
};

}  // namespace rfl::capnproto

#endif

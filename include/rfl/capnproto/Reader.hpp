#ifndef RFL_CAPNPROTO_READER_HPP_
#define RFL_CAPNPROTO_READER_HPP_

#include <capnp/dynamic.h>
#include <capnp/schema.h>
#include <kj/exception.h>

#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../Vectorstring.hpp"
#include "../always_false.hpp"
#include "../common.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/ptr_cast.hpp"

namespace rfl::capnproto {

class RFL_API Reader {
 public:
  struct CapNProtoInputArray {
    capnp::DynamicList::Reader val_;
  };

  struct CapNProtoInputMap {
    capnp::DynamicStruct::Reader val_;
  };

  struct CapNProtoInputObject {
    capnp::DynamicStruct::Reader val_;
  };

  struct CapNProtoInputUnion {
    capnp::DynamicStruct::Reader val_;
  };

  struct CapNProtoInputVar {
    capnp::DynamicValue::Reader val_;
  };

  using InputArrayType = CapNProtoInputArray;
  using InputObjectType = CapNProtoInputObject;
  using InputMapType = CapNProtoInputMap;
  using InputUnionType = CapNProtoInputUnion;
  using InputVarType = CapNProtoInputVar;

  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType var) { T::from_capnproto_obj(var); });

  bool is_empty(const InputVarType& _var) const noexcept {
    return _var.val_.getType() == capnp::DynamicValue::VOID;
  }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    const auto type = _var.val_.getType();
    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      if (type != capnp::DynamicValue::TEXT) {
        return error("Could not cast to string.");
      }
      const auto text = _var.val_.as<capnp::Text>();
      return std::string(text.cStr(), text.size());

    } else if constexpr (std::is_same<std::remove_cvref_t<T>,
                                      rfl::Bytestring>() ||
                         std::is_same<std::remove_cvref_t<T>,
                                      rfl::Vectorstring>()) {
      using VectorType = std::remove_cvref_t<T>;
      using ValueType = typename VectorType::value_type;
      if (type != capnp::DynamicValue::DATA) {
        if constexpr (std::is_same<std::remove_cvref_t<T>, rfl::Bytestring>()) {
          return error("Could not cast to bytestring.");
        } else {
          return error("Could not cast to vectorstring.");
        }
      }
      const auto data = _var.val_.as<capnp::Data>();
      const auto begin = internal::ptr_cast<const ValueType*>(data.begin());
      return VectorType(begin, begin + data.size());

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      if (type != capnp::DynamicValue::BOOL) {
        return error("Could not cast to boolean.");
      }
      return _var.val_.as<bool>();

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      if (type != capnp::DynamicValue::FLOAT) {
        return error("Could not cast to float.");
      }
      return static_cast<T>(_var.val_.as<double>());

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      switch (type) {
        case capnp::DynamicValue::INT:
          return static_cast<T>(_var.val_.as<int64_t>());

        case capnp::DynamicValue::UINT:
          return static_cast<T>(_var.val_.as<uint64_t>());

        default:
          return error("Could not cast to an integer.");
      }

    } else if constexpr (internal::is_literal_v<T>) {
      if (type != capnp::DynamicValue::ENUM) {
        return error("Could not cast to an enum.");
      }
      return T::from_value(_var.val_.as<capnp::DynamicEnum>().getRaw());

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  rfl::Result<InputArrayType> to_array(
      const InputVarType& _var) const noexcept {
    if (_var.val_.getType() != capnp::DynamicValue::LIST) {
      return error("Could not cast to a list.");
    }
    return InputArrayType{_var.val_.as<capnp::DynamicList>()};
  }

  rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept {
    if (_var.val_.getType() != capnp::DynamicValue::STRUCT) {
      return error("Could not cast to a struct.");
    }
    return InputObjectType{_var.val_.as<capnp::DynamicStruct>()};
  }

  rfl::Result<InputMapType> to_map(const InputVarType& _var) const noexcept {
    if (_var.val_.getType() != capnp::DynamicValue::STRUCT) {
      return error("Could not cast to a map.");
    }
    return InputMapType{_var.val_.as<capnp::DynamicStruct>()};
  }

  rfl::Result<InputUnionType> to_union(
      const InputVarType& _var) const noexcept {
    if (_var.val_.getType() != capnp::DynamicValue::STRUCT) {
      return error("Could not cast to a struct.");
    }
    return InputUnionType{_var.val_.as<capnp::DynamicStruct>()};
  }

  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    try {
      if constexpr (requires { _array_reader.reserve(_arr.val_.size()); }) {
        if (auto err = _array_reader.reserve(_arr.val_.size())) {
          return err;
        }
      }
      for (auto element : _arr.val_) {
        auto err = _array_reader.read(InputVarType{std::move(element)});
        if (err) {
          return err;
        }
      }
      return std::nullopt;
    } catch (const kj::Exception& e) {
      return Error{e.getDescription().cStr()};
    } catch (const std::exception& e) {
      return Error{e.what()};
    } catch (...) {
      return Error{"Unknown Cap'n Proto error."};
    }
  }

  template <class MapReader>
  std::optional<Error> read_map(const MapReader& _map_reader,
                                const InputMapType& _map) const noexcept {
    try {
      const auto map_schema = _map.val_.getSchema();
      const auto map_fields = map_schema.getFields();
      const auto entries_field =
          (map_fields.size() > 0 &&
           std::string_view(map_fields[0].getProto().getName().cStr(),
                            map_fields[0].getProto().getName().size()) ==
               "entries")
              ? map_fields[0]
              : map_schema.getFieldByName("entries");
      const auto entries =
          _map.val_.get(entries_field).as<capnp::DynamicList>();
      const auto entry_schema =
          entries.getSchema().getElementType().asStruct();
      const auto entry_fields = entry_schema.getFields();
      const auto key_field =
          (entry_fields.size() > 0 &&
           std::string_view(entry_fields[0].getProto().getName().cStr(),
                            entry_fields[0].getProto().getName().size()) ==
               "key")
              ? entry_fields[0]
              : entry_schema.getFieldByName("key");
      const auto value_field =
          (entry_fields.size() > 1 &&
           std::string_view(entry_fields[1].getProto().getName().cStr(),
                            entry_fields[1].getProto().getName().size()) ==
               "value")
              ? entry_fields[1]
              : entry_schema.getFieldByName("value");
      for (auto entry : entries) {
        auto s = entry.template as<capnp::DynamicStruct>();
        const auto key = s.get(key_field).as<capnp::Text>();
        _map_reader.read(std::string_view(key.cStr(), key.size()),
                         InputVarType{s.get(value_field)});
      }
      return std::nullopt;
    } catch (const kj::Exception& e) {
      return Error{e.getDescription().cStr()};
    } catch (const std::exception& e) {
      return Error{e.what()};
    } catch (...) {
      return Error{"Unknown Cap'n Proto error."};
    }
  }

  struct PositionalFieldGetter {
    const capnp::DynamicStruct::Reader* obj_;
    capnp::StructSchema::FieldList fields_;

    InputVarType operator()(const std::size_t _i) const {
      return InputVarType{obj_->get(fields_[static_cast<unsigned int>(_i)])};
    }
  };

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    try {
      const auto fields = _obj.val_.getSchema().getFields();
      if constexpr (requires(const PositionalFieldGetter& _getter) {
                      ObjectReader::size();
                      _object_reader.read_positional(_getter);
                    }) {
        if (fields.size() == ObjectReader::size()) {
          const PositionalFieldGetter getter{&_obj.val_, fields};
          return _object_reader.read_positional(getter);
        }
      } else if constexpr (requires {
                             std::make_integer_sequence<
                                 int, ObjectReader::size()>{};
                           }) {
        if (fields.size() == ObjectReader::size()) {
          [&]<int... Is>(std::integer_sequence<int, Is...>) {
            (_object_reader.read(std::integral_constant<int, Is>{},
                                 InputVarType{_obj.val_.get(fields[Is])}),
             ...);
          }(std::make_integer_sequence<int, ObjectReader::size()>{});
          return std::nullopt;
        }
      }
      int i = 0;
      for (auto field : fields) {
        _object_reader.read(i++, InputVarType{_obj.val_.get(field)});
      }
      return std::nullopt;
    } catch (const kj::Exception& e) {
      return Error{e.getDescription().cStr()};
    } catch (const std::exception& e) {
      return Error{e.what()};
    } catch (...) {
      return Error{"Unknown Cap'n Proto error."};
    }
  }

  template <class VariantType, class UnionReaderType>
  rfl::Result<VariantType> read_union(
      const InputUnionType& _union) const noexcept {
    try {
      const auto opt_pair = identify_discriminant(_union);
      if (!opt_pair) {
        return error("Could not get the discriminant.");
      }
      const auto& [field, disc] = *opt_pair;
      return UnionReaderType::read(*this, disc,
                                   InputVarType{_union.val_.get(field)});
    } catch (const kj::Exception& e) {
      return error(e.getDescription().cStr());
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown Cap'n Proto error.");
    }
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType& _var) const noexcept {
    try {
      return T::from_capnproto_obj(_var);
    } catch (const kj::Exception& e) {
      return error(e.getDescription().cStr());
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown Cap'n Proto error.");
    }
  }

 private:
  std::optional<std::pair<capnp::StructSchema::Field, size_t>>
  identify_discriminant(const InputUnionType& _union) const noexcept;
};

}  // namespace rfl::capnproto

#endif

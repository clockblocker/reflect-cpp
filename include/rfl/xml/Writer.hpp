#ifndef RFL_XML_WRITER_HPP_
#define RFL_XML_WRITER_HPP_

#include <charconv>
#include <pugixml.hpp>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

#include "../Ref.hpp"
#include "../always_false.hpp"
#include "../common.hpp"

namespace rfl::xml {

/// Writer class for serializing C++ objects to XML (Extensible Markup Language) format.
/// This class provides the interface for converting C++ objects into XML text.
/// Uses the pugixml library for XML generation. XML supports both elements (nodes)
/// and attributes, providing flexibility in how data is represented.
struct RFL_API Writer {
  /// Represents an XML array being constructed during serialization.
  /// In XML, arrays are represented as multiple sibling elements with the same name.
  /// Stores the element name and parent node handle where array elements will be added.
  struct XMLOutputArray {
    XMLOutputArray(const std::string_view& _name,
                   const pugi::xml_node _node) noexcept
        : name_(_name), node_(_node) {}
    XMLOutputArray(const std::string_view& _name,
                   const Ref<pugi::xml_node>& _node) noexcept
        : name_(_name), node_(*_node) {}
    std::string_view name_;
    pugi::xml_node node_;
  };

  /// Represents an XML object being constructed during serialization.
  /// Wraps the non-owning pugixml node handle that will contain child elements and attributes.
  struct XMLOutputObject {
    XMLOutputObject(const pugi::xml_node _node) noexcept : node_(_node) {}
    XMLOutputObject(const Ref<pugi::xml_node>& _node) noexcept
        : node_(*_node) {}
    pugi::xml_node node_;
  };

  /// Represents an XML value being constructed during serialization.
  /// Wraps the non-owning pugixml node handle representing the value.
  struct XMLOutputVar {
    XMLOutputVar(const pugi::xml_node _node) noexcept : node_(_node) {}
    XMLOutputVar(const Ref<pugi::xml_node>& _node) noexcept : node_(*_node) {}
    pugi::xml_node node_;
  };

  using OutputArrayType = XMLOutputArray;
  using OutputObjectType = XMLOutputObject;
  using OutputVarType = XMLOutputVar;

  /// Constructs an XML Writer with the specified root node and name.
  /// @param _root Reference to the pugixml node that will serve as the document root
  /// @param _root_name The name for the root element
  Writer(const Ref<pugi::xml_node>& _root, const std::string& _root_name);

  ~Writer();

  /// Creates an XML array as the root element of the output.
  /// @param _size The expected size (unused, reserved for future optimization)
  /// @return An output array that can be populated with elements
  OutputArrayType array_as_root(const size_t _size) const;

  /// Creates an XML object as the root element of the output.
  /// @param _size The expected size (unused, reserved for future optimization)
  /// @return An output object that can be populated with child elements and attributes
  OutputObjectType object_as_root(const size_t _size) const;

  /// Creates a null value as the root element of the output.
  /// @return An output variable representing the null value
  OutputVarType null_as_root() const;

  /// Creates a value as the root element of the output.
  /// Supports basic types like strings, numbers, and booleans.
  /// @tparam T The type of the value to serialize
  /// @param _var The value to write as the root element
  /// @return An output variable representing the serialized value
  template <class T>
  OutputVarType value_as_root(const T& _var) const {
    return format_and_emit(_var, [this](const std::string_view _sv) {
      return value_as_root_impl(_sv);
    });
  }

  /// Adds a nested array to a parent array.
  /// Creates a new sibling element with the same name as the parent array.
  /// @param _size The expected size (unused, reserved for future optimization)
  /// @param _parent Pointer to the parent array to add to
  /// @return An output array that can be populated with elements
  OutputArrayType add_array_to_array(const size_t _size,
                                     OutputArrayType* _parent) const;

  /// Adds a nested array to a parent object with the specified field name.
  /// @param _name The name of the field in the parent object (used as element name)
  /// @param _size The expected size (unused, reserved for future optimization)
  /// @param _parent Pointer to the parent object to add to
  /// @return An output array that can be populated with elements
  OutputArrayType add_array_to_object(const std::string_view& _name,
                                      const size_t _size,
                                      OutputObjectType* _parent) const;

  /// Adds an XML comment to a parent array.
  /// @param _comment The comment text to add
  /// @param _parent Pointer to the parent array to add the comment to
  void add_comment_to_array(const std::string_view& _comment,
                            OutputArrayType* _parent) const;

  /// Adds an XML comment to a parent object.
  /// @param _comment The comment text to add
  /// @param _parent Pointer to the parent object to add the comment to
  void add_comment_to_object(const std::string_view& _comment,
                             OutputObjectType* _parent) const;

  /// Adds a nested object to a parent array.
  /// Creates a new sibling element with the same name as the parent array.
  /// @param _size The expected size (unused, reserved for future optimization)
  /// @param _parent Pointer to the parent array to add to
  /// @return An output object that can be populated with child elements and attributes
  OutputObjectType add_object_to_array(const size_t _size,
                                       OutputArrayType* _parent) const;

  /// Adds a nested object to a parent object with the specified field name.
  /// @param _name The name of the field in the parent object (used as element name)
  /// @param _size The expected size (unused, reserved for future optimization)
  /// @param _parent Pointer to the parent object to add to
  /// @return An output object that can be populated with child elements and attributes
  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const size_t _size,
                                        OutputObjectType* _parent) const;

  /// Adds a value to a parent array.
  /// Creates a new sibling element with the same name as the parent array.
  /// Supports basic types like strings, numbers, and booleans.
  /// @tparam T The type of the value to add
  /// @param _var The value to add to the array
  /// @param _parent Pointer to the parent array to add to
  /// @return An output variable representing the added value
  template <class T>
  OutputVarType add_value_to_array(const T& _var,
                                   OutputArrayType* _parent) const {
    return format_and_emit(_var, [this, _parent](const std::string_view _sv) {
      return add_value_to_array_impl(_sv, _parent);
    });
  }

  /// Adds a value to a parent object with the specified field name.
  /// Can be added as either a child element or an attribute.
  /// Supports basic types like strings, numbers, and booleans.
  /// @tparam T The type of the value to add
  /// @param _name The name of the field in the parent object
  /// @param _var The value to add to the object
  /// @param _parent Pointer to the parent object to add to
  /// @param _is_attribute If true, adds as an XML attribute; if false, adds as a child element
  /// @return An output variable representing the added value
  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var, OutputObjectType* _parent,
                                    const bool _is_attribute = false) const {
    return format_and_emit(
        _var, [this, _name, _parent, _is_attribute](const std::string_view _sv) {
          return add_value_to_object_impl(_name, _sv, _parent, _is_attribute);
        });
  }

  /// Adds a null value to a parent array.
  /// @param _parent Pointer to the parent array to add to
  /// @return An output variable representing the null value
  OutputVarType add_null_to_array(OutputArrayType* _parent) const;

  /// Adds a null value to a parent object with the specified field name.
  /// Can be added as either a child element or an attribute.
  /// @param _name The name of the field in the parent object
  /// @param _parent Pointer to the parent object to add to
  /// @param _is_attribute If true, adds as an XML attribute; if false, adds as a child element
  /// @return An output variable representing the null value
  OutputVarType add_null_to_object(const std::string_view& _name,
                                   OutputObjectType* _parent,
                                   const bool _is_attribute = false) const;

  /// Finalizes an XML array after all elements have been added.
  /// This is a no-op for XML as arrays don't need explicit finalization.
  /// @param _arr Pointer to the array to finalize
  void end_array(OutputArrayType* _arr) const;

  /// Finalizes an XML object after all fields have been added.
  /// This is a no-op for XML as objects don't need explicit finalization.
  /// @param _obj Pointer to the object to finalize
  void end_object(OutputObjectType* _obj) const;

 private:
  template <class T, class Fn>
  OutputVarType format_and_emit(const T& _val, Fn&& _fn) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, std::string>) {
      return _fn(std::string_view(_val));
    } else if constexpr (std::is_same_v<U, bool>) {
      return _fn(_val ? std::string_view("true") : std::string_view("false"));
    } else if constexpr (std::is_integral_v<U>) {
      if constexpr (sizeof(U) <= sizeof(unsigned long long)) {
        using Target = std::conditional_t<
            std::is_same_v<U, wchar_t> || std::is_same_v<U, char8_t> ||
                std::is_same_v<U, char16_t> || std::is_same_v<U, char32_t>,
            std::conditional_t<std::is_signed_v<U>, long long,
                               unsigned long long>,
            U>;
        char buf[32];
        const auto val = static_cast<Target>(_val);
        const auto res = std::to_chars(buf, buf + sizeof(buf), val);
        if (res.ec == std::errc{}) [[likely]] {
          return _fn(
              std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
        }
        const auto str = std::to_string(val);
        return _fn(std::string_view(str));
      } else {
        // Wider extended integrals (e.g. GNU __int128): format in base 10
        // without relying on std::to_chars extensions or undersized buffers.
        char buf[64];
        char* p = buf + sizeof(buf);
        bool negative = false;
        using UnsignedU = std::make_unsigned_t<U>;
        UnsignedU mag = 0;
        if constexpr (std::is_signed_v<U>) {
          if (_val < 0) {
            negative = true;
            // Negate in unsigned arithmetic to avoid signed overflow on MIN.
            mag = static_cast<UnsignedU>(0) - static_cast<UnsignedU>(_val);
          } else {
            mag = static_cast<UnsignedU>(_val);
          }
        } else {
          mag = _val;
        }
        do {
          *--p = static_cast<char>('0' + static_cast<int>(mag % 10));
          mag /= 10;
        } while (mag != 0 && p > buf);
        if (negative && p > buf) {
          *--p = '-';
        }
        return _fn(
            std::string_view(p, static_cast<size_t>((buf + sizeof(buf)) - p)));
      }
    } else if constexpr (std::is_floating_point_v<U>) {
      const auto str = std::to_string(_val);
      return _fn(std::string_view(str));
    } else {
      static_assert(always_false_v<T>, "Unsupported type");
    }
  }

  OutputVarType value_as_root_impl(const std::string_view _str) const;

  OutputVarType add_value_to_array_impl(const std::string_view _str,
                                        OutputArrayType* _parent) const;

  OutputVarType add_value_to_object_impl(
      const std::string_view& _name, const std::string_view _str,
      OutputObjectType* _parent, const bool _is_attribute = false) const;

 public:
  Ref<pugi::xml_node> root_;

  std::string root_name_;
};

}  // namespace rfl::xml

#endif  // RFL_XML_WRITER_HPP_

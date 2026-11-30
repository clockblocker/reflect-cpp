#ifndef RFL_XML_READER_HPP_
#define RFL_XML_READER_HPP_

#include <array>
#include <charconv>
#include <cstddef>
#include <exception>
#include <optional>
#include <pugixml.hpp>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../parsing/is_view_reader.hpp"

namespace rfl::xml {

/// Reader class for deserializing XML (Extensible Markup Language) data.
/// This class provides the interface for parsing XML format into C++ objects.
/// Uses the pugixml library for XML parsing. XML has a hierarchical structure
/// with elements (nodes) and attributes, both of which can be mapped to object fields.
struct Reader {
  /// Represents an XML array during deserialization.
  /// In XML, arrays are represented as multiple sibling elements with the same name.
  /// Wraps a pugixml node representing the first element in the array, and
  /// optionally a pre-grouped span of all same-named sibling nodes collected by
  /// read_object().
  struct XMLInputArray {
    XMLInputArray(pugi::xml_node _node) : node_(_node) {}
    XMLInputArray(pugi::xml_node _node,
                  std::span<const pugi::xml_node> _siblings)
        : node_(_node), siblings_(_siblings) {}
    pugi::xml_node node_;
    std::span<const pugi::xml_node> siblings_{};
  };

  /// Represents an XML object during deserialization.
  /// Wraps a pugixml node that can contain child elements and attributes.
  struct XMLInputObject {
    XMLInputObject(pugi::xml_node _node) : node_(_node) {}
    pugi::xml_node node_;
  };

  /// Represents a variant XML value during deserialization.
  /// Can hold either an XML node (element) or an XML attribute.
  /// This distinction is unique to XML format.
  struct XMLInputVar {
    XMLInputVar() : node_or_attribute_(pugi::xml_node()) {}
    XMLInputVar(pugi::xml_attribute _attr) : node_or_attribute_(_attr) {}
    XMLInputVar(pugi::xml_node _node) : node_or_attribute_(_node) {}
    XMLInputVar(pugi::xml_node _node,
                std::span<const pugi::xml_node> _siblings)
        : node_or_attribute_(_node), siblings_(_siblings) {}
    std::variant<pugi::xml_node, pugi::xml_attribute> node_or_attribute_;
    std::span<const pugi::xml_node> siblings_{};
  };

  using InputArrayType = XMLInputArray;
  using InputObjectType = XMLInputObject;
  using InputVarType = XMLInputVar;

  /// Compile-time flag indicating whether type T has a custom constructor from XML.
  /// Currently not implemented for XML format (always false).
  template <class T>
  static constexpr bool has_custom_constructor = false;

  /// Retrieves an element from an XML array by index.
  /// In XML, arrays are represented as sibling elements with the same name.
  /// @param _idx The zero-based index of the element to retrieve
  /// @param _arr The XML array (first element of same-named siblings) to read from
  /// @return Result containing the element at the specified index, or an error if out of bounds
  rfl::Result<InputVarType> get_field_from_array(
      const size_t _idx, const InputArrayType& _arr) const noexcept {
    if (!_arr.siblings_.empty()) {
      if (_idx < _arr.siblings_.size()) {
        return InputVarType(_arr.siblings_[_idx]);
      }
      return error("Index " + std::to_string(_idx) + " out of bounds.");
    }
    const auto name = _arr.node_.name();
    size_t i = 0;
    for (auto node = _arr.node_; node; node = node.next_sibling(name), ++i) {
      if (i == _idx) {
        return InputVarType(node);
      }
    }
    return error("Index " + std::to_string(_idx) + " out of bounds.");
  }

  /// Retrieves a field from an XML object by name.
  /// Looks for a child element with the specified name.
  /// @param _name The name of the child element to retrieve
  /// @param _obj The XML object to read from
  /// @return Result containing the field value, or an error if field is not found
  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept {
    const auto node = _obj.node_.child(_name.c_str());
    if (!node) {
      return error("Object contains no field named '" + _name + "'.");
    }
    return InputVarType(node);
  }

  /// Checks if an XML value is empty or null.
  /// @param _var The XML value (node or attribute) to check
  /// @return true if the value is empty/null, false otherwise
  bool is_empty(const InputVarType& _var) const noexcept {
    const auto wrap = [](const auto& _node) { return !_node; };
    return std::visit(cast_as_node, _var.node_or_attribute_)
        .transform(wrap)
        .value_or(false);
  }

  /// Converts an XML value to a basic C++ type.
  /// Supports strings, booleans (as "true"/"false" or "1"/"0"), 
  /// floating-point numbers, and integers. Reads text content from nodes
  /// or values from attributes.
  /// @tparam T The target C++ type
  /// @param _var The XML value (node or attribute) to convert
  /// @return Result containing the converted value, or an error if conversion fails
  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    const auto get_value = [](const auto& _n) -> std::string {
      using Type = std::remove_cvref_t<decltype(_n)>;
      if constexpr (std::is_same<Type, pugi::xml_node>()) {
        return std::string(_n.child_value());
      } else {
        return std::string(_n.value());
      }
    };

    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      return std::visit(get_value, _var.node_or_attribute_);

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      const auto val = std::visit(get_value, _var.node_or_attribute_);
      if (val == "true" || val == "1") {
        return true;
      } else if (val == "false" || val == "0") {
        return false;
      } else {
        return error("Could not cast '" + val + "' to boolean.");
      }

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      const auto str = std::visit(get_value, _var.node_or_attribute_);
      try {
        return static_cast<T>(std::stod(str));
      } catch (std::exception& e) {
        return error("Could not cast '" + std::string(str) +
                     "' to floating point value.");
      }

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      const auto str = std::visit(get_value, _var.node_or_attribute_);
      T value;
      const auto [ptr, ec] =
          std::from_chars(str.data(), str.data() + str.size(), value);
      if (ec != std::errc() || ptr != str.data() + str.size()) {
        return error("Could not cast '" + std::string(str) + "' to integer.");
      }
      return value;

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  /// Converts an XML value to an array.
  /// The node must be castable (not an attribute).
  /// @param _var The XML value to convert
  /// @return Result containing the array, or an error if value is an attribute
  rfl::Result<InputArrayType> to_array(const InputVarType& _var) const noexcept {
    const auto wrap = [&](const auto& _node) {
      return InputArrayType(_node, _var.siblings_);
    };
    return std::visit(cast_as_node, _var.node_or_attribute_).transform(wrap);
  }

  /// Reads all elements from an XML array using a provided array reader.
  /// Iterates through all sibling elements with the same name.
  /// @tparam ArrayReader Type that provides a read() method for processing elements
  /// @param _array_reader The reader object used to process each array element
  /// @param _arr The XML array to read from
  /// @return std::nullopt on success, or an Error if reading fails
  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    if (!_arr.siblings_.empty()) {
      if constexpr (requires { _array_reader.reserve(_arr.siblings_.size()); }) {
        if (auto err = _array_reader.reserve(_arr.siblings_.size())) {
          return err;
        }
      }
      for (const auto& node : _arr.siblings_) {
        auto err = _array_reader.read(InputVarType(node));
        if (err) {
          return err;
        }
      }
      return std::nullopt;
    }
    const auto name = _arr.node_.name();
    for (auto node = _arr.node_; node; node = node.next_sibling(name)) {
      auto err = _array_reader.read(InputVarType(node));
      if (err) {
        return err;
      }
    }
    return std::nullopt;
  }

  /// Reads all fields from an XML object using a provided object reader.
  /// Groups same-named child elements in a single O(N) pass preserving
  /// first-occurrence tag order and document order within each group, then
  /// processes attributes and optionally the text content.
  /// If the reader is a view reader, also provides access to "xml_content" field.
  /// @tparam ObjectReader Type that provides a read() method for processing fields
  /// @param _object_reader The reader object used to process each field
  /// @param _obj The XML object to read from
  /// @return std::nullopt on success, or an Error if reading fails
  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    auto child = _obj.node_.first_child();
    while (child && child.type() != pugi::node_element) {
      child = child.next_sibling();
    }

    if (child) {
      SmallGroupedSiblings small;
      std::array<size_t, kSmallSiblingCap> small_group_ids;
      size_t last_gid = 0;
      bool interleaved = false;
      pugi::xml_node overflow_child;

      if (collect_small_groups(child, small, small_group_ids, last_gid,
                               interleaved, overflow_child)) {
        for (size_t g = 0; g < small.group_count; ++g) {
          const auto& group = small.groups[g];
          const auto slice = std::span<const pugi::xml_node>(
              small.nodes.data() + group.offset, group.count);
          _object_reader.read(group.name, InputVarType(slice[0], slice));
        }
      } else {
        const auto grouped = group_child_elements_heap(
            small.nodes,
            std::span<const SiblingGroup>(small.groups.data(),
                                          small.group_count),
            small_group_ids, last_gid, interleaved, overflow_child);
        for (const auto& group : grouped.groups) {
          const auto slice = std::span<const pugi::xml_node>(
              grouped.nodes.data() + group.offset, group.count);
          _object_reader.read(group.name, InputVarType(slice[0], slice));
        }
      }
    }

    for (auto attr = _obj.node_.first_attribute(); attr;
         attr = attr.next_attribute()) {
      _object_reader.read(std::string_view(attr.name()), InputVarType(attr));
    }

    if constexpr (parsing::is_view_reader_v<ObjectReader>) {
      _object_reader.read(std::string_view("xml_content"),
                          InputVarType(_obj.node_));
    }

    return std::nullopt;
  }

  /// Converts an XML value to an object.
  /// The node must be castable (not an attribute).
  /// @param _var The XML value to convert
  /// @return Result containing the object, or an error if value is an attribute
  rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept {
    const auto wrap = [](const auto& _node) { return InputObjectType(_node); };
    return std::visit(cast_as_node, _var.node_or_attribute_).transform(wrap);
  }

  /// Uses a type's custom constructor to deserialize from XML.
  /// Currently not implemented for XML format.
  /// @tparam T The type to construct
  /// @return Error indicating this feature is not yet implemented
  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType&) const noexcept {
    return error("TODO");
  }

 private:
  static constexpr size_t kSmallSiblingCap = 8;
  static constexpr size_t kLinearGroupScanCap = 16;

  struct SiblingGroup {
    std::string_view name;
    size_t offset;
    size_t count;
  };

  struct SmallGroupedSiblings {
    std::array<pugi::xml_node, kSmallSiblingCap> nodes;
    std::array<SiblingGroup, kSmallSiblingCap> groups;
    size_t group_count = 0;
  };

  struct HeapGroupedSiblings {
    std::vector<pugi::xml_node> nodes;
    std::vector<SiblingGroup> groups;
  };

  /// Fast stack-only path for XML objects with at most kSmallSiblingCap child
  /// elements. Returns true when all element children fit in _small (scattering
  /// in place if non-contiguous tags appeared); returns false and sets
  /// _overflow_child when more than kSmallSiblingCap elements exist.
  static bool collect_small_groups(
      pugi::xml_node _first_element, SmallGroupedSiblings& _small,
      std::array<size_t, kSmallSiblingCap>& _group_ids, size_t& _last_gid,
      bool& _interleaved, pugi::xml_node& _overflow_child) noexcept {
    size_t node_count = 0;
    size_t group_count = 0;
    size_t last_gid = 0;
    bool interleaved = false;

    auto child = _first_element;
    for (; child; child = child.next_sibling()) {
      if (child.type() != pugi::node_element) {
        continue;
      }
      if (node_count == kSmallSiblingCap) {
        break;
      }
      const std::string_view name(child.name());
      size_t gid = group_count;
      if (group_count > 0 && _small.groups[last_gid].name == name) {
        gid = last_gid;
      } else {
        for (size_t i = 0; i < group_count; ++i) {
          if (i != last_gid && _small.groups[i].name == name) {
            gid = i;
            interleaved = true;
            break;
          }
        }
        if (gid == group_count) {
          _small.groups[gid] = SiblingGroup{name, node_count, 0};
          ++group_count;
        }
      }
      ++_small.groups[gid].count;
      _small.nodes[node_count] = child;
      _group_ids[node_count] = gid;
      ++node_count;
      last_gid = gid;
    }

    _small.group_count = group_count;
    _last_gid = last_gid;
    _interleaved = interleaved;

    if (child) {
      _overflow_child = child;
      return false;
    }

    if (interleaved) {
      std::array<size_t, kSmallSiblingCap> write_pos;
      size_t offset = 0;
      for (size_t g = 0; g < group_count; ++g) {
        _small.groups[g].offset = offset;
        write_pos[g] = offset;
        offset += _small.groups[g].count;
      }
      std::array<pugi::xml_node, kSmallSiblingCap> scattered;
      for (size_t i = 0; i < node_count; ++i) {
        scattered[write_pos[_group_ids[i]]++] = _small.nodes[i];
      }
      _small.nodes = scattered;
    }
    return true;
  }

  /// Heap spillover path for XML objects with more than kSmallSiblingCap child
  /// elements. Groups all remaining sibling elements by tag name in O(N) time,
  /// preserving first-occurrence tag order and document order within each group.
  static HeapGroupedSiblings group_child_elements_heap(
      const std::array<pugi::xml_node, kSmallSiblingCap>& _initial_nodes,
      const std::span<const SiblingGroup> _initial_groups,
      const std::array<size_t, kSmallSiblingCap>& _initial_group_ids,
      size_t _last_gid, bool _interleaved, pugi::xml_node _next_child) {
    HeapGroupedSiblings result;
    result.nodes.reserve(kSmallSiblingCap * 4);
    result.nodes.insert(result.nodes.end(), _initial_nodes.begin(),
                        _initial_nodes.end());
    result.groups.reserve(kLinearGroupScanCap);
    result.groups.insert(result.groups.end(), _initial_groups.begin(),
                         _initial_groups.end());

    std::vector<size_t> raw_group_ids;
    if (_interleaved) {
      raw_group_ids.reserve(kSmallSiblingCap * 4);
      raw_group_ids.insert(raw_group_ids.end(), _initial_group_ids.begin(),
                           _initial_group_ids.end());
    }

    auto enable_interleaved = [&]() {
      if (_interleaved) {
        return;
      }
      _interleaved = true;
      raw_group_ids.resize(result.nodes.size());
      for (size_t g = 0; g < result.groups.size(); ++g) {
        const auto& grp = result.groups[g];
        for (size_t k = 0; k < grp.count; ++k) {
          raw_group_ids[grp.offset + k] = g;
        }
      }
    };

    std::unordered_map<std::string_view, size_t> group_index;

    for (auto child = _next_child; child; child = child.next_sibling()) {
      if (child.type() != pugi::node_element) {
        continue;
      }
      const std::string_view name(child.name());
      size_t gid = result.groups.size();

      if (result.groups[_last_gid].name == name) {
        gid = _last_gid;
      } else if (!group_index.empty()) {
        const auto [it, inserted] =
            group_index.try_emplace(name, result.groups.size());
        if (inserted) {
          result.groups.push_back(SiblingGroup{name, result.nodes.size(), 0});
        } else {
          gid = it->second;
          enable_interleaved();
        }
      } else {
        for (size_t i = 0; i < result.groups.size(); ++i) {
          if (i != _last_gid && result.groups[i].name == name) {
            gid = i;
            enable_interleaved();
            break;
          }
        }
        if (gid == result.groups.size()) {
          result.groups.push_back(SiblingGroup{name, result.nodes.size(), 0});
          if (result.groups.size() > kLinearGroupScanCap) {
            group_index.reserve(result.groups.size() * 2);
            for (size_t i = 0; i < result.groups.size(); ++i) {
              group_index.emplace(result.groups[i].name, i);
            }
          }
        }
      }

      ++result.groups[gid].count;
      result.nodes.push_back(child);
      if (_interleaved) {
        raw_group_ids.push_back(gid);
      }
      _last_gid = gid;
    }

    if (_interleaved) {
      std::vector<size_t> write_pos(result.groups.size());
      size_t offset = 0;
      for (size_t g = 0; g < result.groups.size(); ++g) {
        result.groups[g].offset = offset;
        write_pos[g] = offset;
        offset += result.groups[g].count;
      }
      std::vector<pugi::xml_node> scattered(result.nodes.size());
      for (size_t i = 0; i < result.nodes.size(); ++i) {
        scattered[write_pos[raw_group_ids[i]]++] = result.nodes[i];
      }
      result.nodes = std::move(scattered);
    }

    return result;
  }

  /// XML-only helper function. This is needed because XML distinguishes between
  /// nodes and attributes.
  static rfl::Result<pugi::xml_node> cast_as_node(
      const std::variant<pugi::xml_node, pugi::xml_attribute>&
          _node_or_attribute) {
    const auto cast = [](const auto& _n) -> Result<pugi::xml_node> {
      using Type = std::remove_cvref_t<decltype(_n)>;
      if constexpr (std::is_same<Type, pugi::xml_node>()) {
        return _n;
      } else {
        return error("Field '" + std::string(_n.name()) + "' is an attribute.");
      }
    };
    return std::visit(cast, _node_or_attribute);
  }
};

}  // namespace rfl::xml

#endif

#ifndef RFL_XML_READER_HPP_
#define RFL_XML_READER_HPP_

#include <array>
#include <charconv>
#include <cstddef>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <pugixml.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/cold.hpp"
#include "../internal/parse_float_c_locale.hpp"
#include "../parsing/is_view_reader.hpp"

namespace rfl::xml {

/// Reader class for deserializing XML (Extensible Markup Language) data.
/// This class provides the interface for parsing XML format into C++ objects.
/// Uses the pugixml library for XML parsing. XML has a hierarchical structure
/// with elements (nodes) and attributes, both of which can be mapped to object fields.
struct Reader {
 private:
  struct ArrayScanContext;

 public:
  /// Represents an XML array during deserialization.
  /// In XML, arrays are represented as multiple sibling elements with the same name.
  /// Wraps a pugixml node representing the first element in the array.
  struct XMLInputArray {
    XMLInputArray(pugi::xml_node _node) : node_(_node) {}
    XMLInputArray(pugi::xml_node _node, ArrayScanContext* _scan_ctx)
        : node_(_node), scan_ctx_(_scan_ctx) {}
    pugi::xml_node node_;
    ArrayScanContext* scan_ctx_ = nullptr;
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
    XMLInputVar(pugi::xml_node _node, ArrayScanContext* _scan_ctx)
        : node_or_attribute_(_node), scan_ctx_(_scan_ctx) {}
    std::variant<pugi::xml_node, pugi::xml_attribute> node_or_attribute_;
    ArrayScanContext* scan_ctx_ = nullptr;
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
    if (_var.scan_ctx_ != nullptr && _var.scan_ctx_->state != 0) [[unlikely]] {
      cancel_array_consumption(_var.scan_ctx_);
    }
    const auto get_cstr = [](const auto& _n) noexcept -> const char* {
      using Type = std::remove_cvref_t<decltype(_n)>;
      if constexpr (std::is_same<Type, pugi::xml_node>()) {
        return _n.child_value();
      } else {
        return _n.value();
      }
    };

    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      return std::string(std::visit(get_cstr, _var.node_or_attribute_));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      const std::string_view val(std::visit(get_cstr, _var.node_or_attribute_));
      if (val == "true" || val == "1") {
        return true;
      } else if (val == "false" || val == "0") {
        return false;
      } else {
        return error("Could not cast '" + std::string(val) + "' to boolean.");
      }

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      const std::string_view str(std::visit(get_cstr, _var.node_or_attribute_));
      std::remove_cvref_t<T> value{};
      if (!internal::parse_float_c_locale(str, value)) {
        return error("Could not cast '" + std::string(str) +
                     "' to floating point value.");
      }
      return value;

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      using U = std::remove_cvref_t<T>;
      const std::string_view str(std::visit(get_cstr, _var.node_or_attribute_));
      if constexpr (std::is_same_v<U, wchar_t> || std::is_same_v<U, char8_t> ||
                    std::is_same_v<U, char16_t> ||
                    std::is_same_v<U, char32_t>) {
        using WideInt = std::conditional_t<std::is_signed_v<U>, long long,
                                           unsigned long long>;
        WideInt tmp{};
        const auto [ptr, ec] =
            std::from_chars(str.data(), str.data() + str.size(), tmp);
        if (ec != std::errc() || ptr != str.data() + str.size() ||
            tmp < static_cast<WideInt>((std::numeric_limits<U>::min)()) ||
            tmp > static_cast<WideInt>((std::numeric_limits<U>::max)())) {
          return error("Could not cast '" + std::string(str) + "' to integer.");
        }
        return static_cast<U>(tmp);
      } else {
        U value{};
        const auto [ptr, ec] =
            std::from_chars(str.data(), str.data() + str.size(), value);
        if (ec != std::errc() || ptr != str.data() + str.size()) {
          return error("Could not cast '" + std::string(str) + "' to integer.");
        }
        return value;
      }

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
      return InputArrayType(_node, _var.scan_ctx_);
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
    if (_arr.scan_ctx_ != nullptr && _arr.node_.type() == pugi::node_element) {
      auto* ctx = _arr.scan_ctx_;
      if (!ctx->index) {
        const std::string_view name(_arr.node_.name());
        size_t run_len = 1;
        pugi::xml_node after = _arr.node_.next_sibling();
        while (after && after.type() == pugi::node_element &&
               std::string_view(after.name()) == name) {
          ++run_len;
          after = after.next_sibling();
        }
        if (!after) {
          // Fast path: contiguous run reaches the end of parent's children.
          // Zero heap allocations and no run index needed.
          if constexpr (requires { _array_reader.reserve(run_len); }) {
            if (auto err = _array_reader.reserve(run_len)) {
              return err;
            }
          }
          auto node = _arr.node_;
          for (size_t i = 0; i < run_len; ++i, node = node.next_sibling()) {
            auto err = _array_reader.read(InputVarType(node));
            if (err) {
              return err;
            }
          }
          ctx->state = 1;
          return std::nullopt;
        }
        // Build the lazy run index once for this object starting from
        // `_arr.node_` through all remaining siblings.
        ctx->index = build_lazy_run_index(_arr.node_, run_len, after);
        ctx->state = 2;
        ctx->current_run_idx = 0;
      }

      if (ctx->current_run_idx >= 0) {
        auto& index = *ctx->index;
        const size_t start_idx = static_cast<size_t>(ctx->current_run_idx);
        size_t total_count = 0;
        for (int ri = static_cast<int>(start_idx); ri >= 0;
             ri = index.at(static_cast<size_t>(ri)).next_same) {
          total_count += index.at(static_cast<size_t>(ri)).count;
        }
        if constexpr (requires { _array_reader.reserve(total_count); }) {
          if (auto err = _array_reader.reserve(total_count)) {
            return err;
          }
        }
        for (int ri = static_cast<int>(start_idx); ri >= 0;
             ri = index.at(static_cast<size_t>(ri)).next_same) {
          const auto& run = index.at(static_cast<size_t>(ri));
          auto node = run.first;
          for (size_t i = 0; i < run.count; ++i, node = node.next_sibling()) {
            auto err = _array_reader.read(InputVarType(node));
            if (err) {
              return err;
            }
          }
        }
        for (int ri = static_cast<int>(start_idx); ri >= 0;
             ri = index.at(static_cast<size_t>(ri)).next_same) {
          index.at(static_cast<size_t>(ri)).consumed = true;
        }
        ctx->consumed_as_array = true;
        return std::nullopt;
      }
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
  /// Processes child elements, attributes, and optionally the text content.
  /// The object reader's read() method is called for each child and attribute.
  /// If the reader is a view reader, also provides access to "xml_content" field.
  /// @tparam ObjectReader Type that provides a read() method for processing fields
  /// @param _object_reader The reader object used to process each field
  /// @param _obj The XML object to read from
  /// @return std::nullopt on success, or an Error if reading fails
  template <class ObjectReader>
  static bool is_stopped(const ObjectReader& _object_reader) noexcept {
    if constexpr (requires { _object_reader.stopped(); }) {
      return _object_reader.stopped();
    } else {
      return false;
    }
  }

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    ArrayScanContext ctx;

    for (auto child = _obj.node_.first_child(); child;
         child = child.next_sibling()) {
      if (is_stopped(_object_reader)) return std::nullopt;
      _object_reader.read(std::string_view(child.name()),
                          InputVarType(child, &ctx));
      if (ctx.state != 0) [[unlikely]] {
        if (ctx.state == 2) {
          read_object_remaining_runs(_object_reader, &ctx);
        }
        break;
      }
    }

    for (auto attr = _obj.node_.first_attribute(); attr;
         attr = attr.next_attribute()) {
      if (is_stopped(_object_reader)) return std::nullopt;
      _object_reader.read(std::string_view(attr.name()), InputVarType(attr));
    }

    if constexpr (parsing::is_view_reader_v<ObjectReader>) {
      if (is_stopped(_object_reader)) return std::nullopt;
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
    if (_var.scan_ctx_ != nullptr && _var.scan_ctx_->state != 0) [[unlikely]] {
      cancel_array_consumption(_var.scan_ctx_);
    }
    const auto wrap = [](const auto& _node) { return InputObjectType(_node); };
    return std::visit(cast_as_node, _var.node_or_attribute_).transform(wrap);
  }

  /// Uses a type's custom constructor to deserialize from XML.
  /// Currently not implemented for XML format.
  /// @tparam T The type to construct
  /// @param _var The XML value to deserialize from
  /// @return Error indicating this feature is not yet implemented
  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const noexcept {
    return error("TODO");
  }

 private:
  struct SiblingRun {
    std::string_view name{};
    pugi::xml_node first{};
    size_t count = 0;
    int next_same = -1;
    bool is_element = false;
    bool consumed = false;
  };

  struct LazyRunIndex {
    static constexpr size_t kInlineCap = 24;
    static constexpr size_t kLinearCap = 16;

    std::array<SiblingRun, kInlineCap> inline_runs_{};
    std::vector<SiblingRun> heap_runs_{};
    std::unordered_map<std::string_view, int> tag_tail_{};
    size_t count_ = 0;

    size_t size() const noexcept { return count_; }

    SiblingRun& at(const size_t _idx) noexcept {
      return heap_runs_.empty() ? inline_runs_[_idx] : heap_runs_[_idx];
    }

    const SiblingRun& at(const size_t _idx) const noexcept {
      return heap_runs_.empty() ? inline_runs_[_idx] : heap_runs_[_idx];
    }

    int push_run(const SiblingRun& _run) {
      const int idx = static_cast<int>(count_);
      if (heap_runs_.empty()) {
        if (count_ < kInlineCap) {
          inline_runs_[count_++] = _run;
          return idx;
        }
        heap_runs_.reserve(kInlineCap * 2);
        heap_runs_.insert(heap_runs_.end(), inline_runs_.begin(),
                          inline_runs_.end());
      }
      heap_runs_.push_back(_run);
      ++count_;
      return idx;
    }

    void link_tag(const std::string_view _name, const int _new_idx) {
      if (!tag_tail_.empty()) {
        auto [it, inserted] = tag_tail_.try_emplace(_name, _new_idx);
        if (!inserted) {
          at(static_cast<size_t>(it->second)).next_same = _new_idx;
          it->second = _new_idx;
        }
        return;
      }
      for (int i = _new_idx - 1; i >= 0; --i) {
        auto& prev = at(static_cast<size_t>(i));
        if (prev.is_element && prev.name == _name) {
          prev.next_same = _new_idx;
          return;
        }
      }
      if (count_ > kLinearCap) {
        tag_tail_.reserve(count_ * 2);
        for (size_t i = 0; i < count_; ++i) {
          const auto& r = at(i);
          if (r.is_element) {
            tag_tail_[r.name] = static_cast<int>(i);
          }
        }
      }
    }

    void build(pugi::xml_node _first, const size_t _first_count,
               pugi::xml_node _after_first) {
      const std::string_view first_name(_first.name());
      push_run(SiblingRun{.name = first_name,
                          .first = _first,
                          .count = _first_count,
                          .next_same = -1,
                          .is_element = true,
                          .consumed = false});

      for (auto cur = _after_first; cur;) {
        if (cur.type() != pugi::node_element) {
          auto nxt = cur.next_sibling();
          push_run(SiblingRun{.name = {},
                              .first = cur,
                              .count = 1,
                              .next_same = -1,
                              .is_element = false,
                              .consumed = false});
          cur = nxt;
          continue;
        }
        const std::string_view name(cur.name());
        size_t len = 1;
        auto nxt = cur.next_sibling();
        while (nxt && nxt.type() == pugi::node_element &&
               std::string_view(nxt.name()) == name) {
          ++len;
          nxt = nxt.next_sibling();
        }
        const int idx = push_run(SiblingRun{.name = name,
                                            .first = cur,
                                            .count = len,
                                            .next_same = -1,
                                            .is_element = true,
                                            .consumed = false});
        link_tag(name, idx);
        cur = nxt;
      }
    }
  };

  struct ArrayScanContext {
    std::unique_ptr<LazyRunIndex> index{};
    int current_run_idx = -1;
    unsigned char state = 0;  // 0 = normal, 1 = consumed-to-end, 2 = indexed
    bool consumed_as_array = false;
  };

  /// Reverts array sibling consumption when an array alternative succeeded in
  /// read_array() (e.g., std::array/std::tuple/validated vector) but was
  /// rejected post-read_array() and a variant fell back to a scalar or object.
  static RFL_COLD void cancel_array_consumption(
      ArrayScanContext* _ctx) noexcept {
    if (_ctx->state == 1) {
      _ctx->state = 0;
    } else if (_ctx->state == 2 && _ctx->consumed_as_array &&
               _ctx->current_run_idx >= 0) {
      auto& index = *_ctx->index;
      for (int ri = _ctx->current_run_idx; ri >= 0;
           ri = index.at(static_cast<size_t>(ri)).next_same) {
        index.at(static_cast<size_t>(ri)).consumed = false;
      }
      _ctx->consumed_as_array = false;
    }
  }

  static RFL_COLD std::unique_ptr<LazyRunIndex> build_lazy_run_index(
      pugi::xml_node _first, const size_t _first_count,
      pugi::xml_node _after_first) {
    auto index = std::make_unique<LazyRunIndex>();
    index->build(_first, _first_count, _after_first);
    return index;
  }

  template <class ObjectReader>
  static RFL_COLD void read_object_remaining_runs(
      const ObjectReader& _object_reader, ArrayScanContext* _ctx) noexcept {
    auto& index = *_ctx->index;
    if (!_ctx->consumed_as_array) {
      const auto& run0 = index.at(0);
      auto node = run0.first.next_sibling();
      for (size_t k = 1; k < run0.count; ++k, node = node.next_sibling()) {
        if (is_stopped(_object_reader)) {
          return;
        }
        _object_reader.read(run0.name, InputVarType(node));
      }
    }
    for (size_t ri = 1; ri < index.size(); ++ri) {
      if (is_stopped(_object_reader)) {
        return;
      }
      const auto& run = index.at(ri);
      if (run.consumed) {
        continue;
      }
      if (!run.is_element) {
        _object_reader.read(std::string_view(run.first.name()),
                            InputVarType(run.first));
        continue;
      }
      _ctx->consumed_as_array = false;
      _ctx->current_run_idx = static_cast<int>(ri);
      _object_reader.read(run.name, InputVarType(run.first, _ctx));
      if (!_ctx->consumed_as_array && run.count > 1) {
        auto node = run.first.next_sibling();
        for (size_t k = 1; k < run.count; ++k, node = node.next_sibling()) {
          if (is_stopped(_object_reader)) {
            return;
          }
          _object_reader.read(run.name, InputVarType(node));
        }
      }
    }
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

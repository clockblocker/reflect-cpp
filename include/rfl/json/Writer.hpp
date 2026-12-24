#ifndef RFL_JSON_WRITER_HPP_
#define RFL_JSON_WRITER_HPP_

#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../common.hpp"
#include "../internal/base64.hpp"

namespace rfl::json {

/// Append-only syntax sink. The shared parser decides when a field is
/// emitted. No placeholder or speculative key is published for an omission.
class RFL_API Writer {
 public:
  struct OutputArrayType {
    bool empty = true;
  };
  struct OutputObjectType {
    bool empty = true;
  };
  struct OutputVarType {};

  explicit Writer(unsigned flags = 0);
  std::string finish() && { return std::move(out_); }

  OutputArrayType array_as_root(size_t) const {
    open('[');
    return {};
  }
  OutputObjectType object_as_root(size_t) const {
    open('{');
    return {};
  }
  OutputVarType null_as_root() const {
    out_ += "null";
    return {};
  }
  template <class T>
  OutputVarType value_as_root(const T& value) const {
    if constexpr (std::is_same_v<T, Bytestring>) {
      quote(rfl::internal::encode_base64(value));
    } else if constexpr (std::is_same_v<T, bool>) {
      out_ += value ? "true" : "false";
    } else if constexpr (std::is_integral_v<T>) {
      char buffer[32];
      const auto [end, ec] =
          std::to_chars(buffer, buffer + sizeof(buffer), value);
      if (ec != std::errc{}) throw std::runtime_error("Cannot encode integer.");
      out_.append(buffer, end);
    } else if constexpr (std::is_floating_point_v<T>) {
      number(static_cast<double>(value));
    } else {
      quote(value);
    }
    return {};
  }

  OutputArrayType add_array_to_array(size_t n, OutputArrayType* p) const {
    separate(p->empty);
    return array_as_root(n);
  }
  OutputObjectType add_object_to_array(size_t n, OutputArrayType* p) const {
    separate(p->empty);
    return object_as_root(n);
  }
  OutputArrayType add_array_to_object(std::string_view k, size_t n,
                                      OutputObjectType* p) const {
    key(k, p);
    return array_as_root(n);
  }
  OutputObjectType add_object_to_object(std::string_view k, size_t n,
                                        OutputObjectType* p) const {
    key(k, p);
    return object_as_root(n);
  }
  OutputVarType add_null_to_object(std::string_view k,
                                   OutputObjectType* p) const {
    key(k, p);
    return null_as_root();
  }
  OutputVarType add_null_to_array(OutputArrayType* p) const {
    separate(p->empty);
    return null_as_root();
  }
  template <class T>
  OutputVarType add_value_to_array(const T& v, OutputArrayType* p) const {
    separate(p->empty);
    return value_as_root(v);
  }
  template <class T>
  OutputVarType add_value_to_object(std::string_view k, const T& v,
                                    OutputObjectType* p) const {
    key(k, p);
    return value_as_root(v);
  }
  void end_object(OutputObjectType* p) const { close('}', p->empty); }
  void end_array(OutputArrayType* p) const { close(']', p->empty); }

 private:
  void open(char c) const;
  void close(char c, bool empty) const;
  void indent() const;
  void separate(bool& empty) const;
  void key(std::string_view name, OutputObjectType* p) const;
  void quote(std::string_view value) const;
  void number(double value) const;
  mutable std::string out_;
  mutable size_t depth_ = 0;
  unsigned spaces_ = 0;
};
}  // namespace rfl::json
#endif

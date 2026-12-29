#ifndef RFL_PARSING_PARSER_SPAN_HPP_
#define RFL_PARSING_PARSER_SPAN_HPP_

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/allow_raw_ptrs_v.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "ReadOwnership.hpp"

namespace rfl::parsing {

template <class T>
struct is_span : std::false_type {};

template <class T, size_t Extent>
struct is_span<std::span<T, Extent>> : std::true_type {};

template <class T>
constexpr bool is_span_v = is_span<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, std::size_t Extent, class ProcessorsType>
struct ParserSpan {
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;
  using SpanType = std::span<T, Extent>;
  using Elem = std::remove_cvref_t<T>;

  /**
   * @brief Reads a span from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed span or an error.
   */
  static Result<SpanType> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (!internal::allow_raw_ptrs_v<ProcessorsType>) {
      static_assert(
          always_false_v<R>,
          "Reading into std::span is dangerous and "
          "therefore unsupported. "
          "Please consider using std::vector instead or wrapping "
          "std::vector in rfl::Box or rfl::Ref."
          "If you absolutely must use std::span, "
          "you can pass the rfl::AllowRawPtrs processor. "
          "Please note that it is then YOUR responsibility "
          "to delete the allocated memory. Please also refer "
          "to the related documentation (in the section on processors).");
      return error("Unsupported.");
    } else {
      const auto make_span = [&_r](auto&& _seq) -> Result<SpanType> {
        if constexpr (Extent != std::dynamic_extent) {
          if (_seq.size() != Extent) {
            return error("Expected " + std::to_string(Extent) +
                         " elements for fixed-extent std::span, got " +
                         std::to_string(_seq.size()) + ".");
          }
        }
        std::unique_ptr<Elem[]> data(new (std::nothrow) Elem[_seq.size()]);
        if (!data) {
          return error("Failed to allocate memory for std::span.");
        }
        for (std::size_t i = 0; i < _seq.size(); ++i) {
          data[i] = std::move(_seq[i]);
        }
        if constexpr (Extent != std::dynamic_extent) {
          return SpanType(provisional(_r, std::move(data)), Extent);
        } else {
          return SpanType(provisional(_r, std::move(data)), _seq.size());
        }
      };

      if constexpr (std::is_same_v<Elem, char>) {
        return guarded_parser_read<Parser<R, W, std::string, ProcessorsType>>(
                   _r, _var)
            .and_then(make_span);
      } else if constexpr (std::is_same_v<Elem, std::byte>) {
        return guarded_parser_read<Parser<R, W, Bytestring, ProcessorsType>>(
                   _r, _var)
            .and_then(make_span);
      } else if constexpr (Extent != std::dynamic_extent) {
        return guarded_parser_read<
                   Parser<R, W, std::array<Elem, Extent>, ProcessorsType>>(
                   _r, _var)
            .and_then(make_span);
      } else {
        return guarded_parser_read<
                   Parser<R, W, std::vector<Elem>, ProcessorsType>>(_r, _var)
            .and_then(make_span);
      }
    }
  }

  /**
   * @brief Writes a span to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _span The span to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const SpanType& _span, const P& _parent) {
    if constexpr (std::is_same_v<Elem, std::byte>) {
      Parser<R, W, Bytestring, ProcessorsType>::write(
          _w, Bytestring(_span.begin(), _span.end()), _parent);
    } else if constexpr (std::is_same_v<Elem, char>) {
      Parser<R, W, std::string, ProcessorsType>::write(
          _w, std::string(_span.begin(), _span.end()), _parent);
    } else {
      auto arr = [&]() {
        if constexpr (Extent != std::dynamic_extent) {
          return ParentType::add_fixed_array(_w, Extent, _parent);
        } else {
          return ParentType::add_array(_w, _span.size(), _parent);
        }
      }();
      const auto new_parent = typename ParentType::Array{&arr};
      for (const auto& v : _span) {
        Parser<R, W, Elem, ProcessorsType>::write(_w, v, new_parent);
      }
      _w.end_array(&arr);
    }
  }
};

}  // namespace rfl::parsing

#endif

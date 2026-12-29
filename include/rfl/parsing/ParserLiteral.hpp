#ifndef RFL_PARSING_PARSER_LITERAL_HPP_
#define RFL_PARSING_PARSER_LITERAL_HPP_

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/CleanAsciiStringView.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"

namespace rfl::parsing {

template <class R, class W, class T, class ProcessorsType>
struct ParserLiteral {
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;

  static consteval bool is_default_string_parser() noexcept {
    using StrParser = Parser<R, W, std::string, ProcessorsType>;
    if constexpr (requires { typename StrParser::DefaultDispatch; }) {
      return std::is_same_v<typename StrParser::DefaultDispatch, StrParser>;
    } else {
      return false;
    }
  }

  static Result<T> read(const R& _r, const InputVarType& _var) {
    if constexpr (is_default_string_parser() &&
                  requires(const InputVarType& v, std::string_view& sv) {
                    v.try_clean_string_view(sv);
                  }) {
      std::string_view sv;
      if (_var.try_clean_string_view(sv)) [[likely]] {
        return T::from_string(sv);
      }
    }
    return guarded_parser_read<Parser<R, W, std::string, ProcessorsType>>(_r,
                                                                          _var)
        .and_then([](const std::string& _s) { return T::from_string(_s); });
  }

  template <class P>
  static void write(const W& _w, const T& _var, const P& _parent) {
    if constexpr (is_default_string_parser() &&
                  requires { requires W::kDirectStringViewWrite; }) {
      constexpr bool kAllCleanAscii = []() consteval {
        for (std::size_t i = 0U; i < T::kNames.size(); ++i) {
          if (!internal::is_clean_ascii_json_sv(T::kNames[i])) {
            return false;
          }
        }
        return true;
      }();
      if constexpr (kAllCleanAscii &&
                    requires { requires W::kDirectCleanAsciiWrite; }) {
        ParentType::add_value(
            _w, internal::CleanAsciiStringView{_var.string_view()}, _parent);
      } else {
        ParentType::add_value(_w, _var.string_view(), _parent);
      }
    } else {
      Parser<R, W, std::string, ProcessorsType>::write(_w, _var.name(),
                                                       _parent);
    }
  }
};

}  // namespace rfl::parsing

#endif

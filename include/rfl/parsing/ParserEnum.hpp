#ifndef RFL_PARSING_PARSER_ENUM_HPP_
#define RFL_PARSING_PARSER_ENUM_HPP_

#include <type_traits>

#include "../Result.hpp"
#include "../enums.hpp"
#include "../internal/CleanAsciiStringView.hpp"
#include "../internal/enum_names_only_v.hpp"
#include "../internal/enums/is_scoped_enum.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/underlying_enums_v.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "call_destructors_where_necessary.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"

namespace rfl::parsing {

/// Default case - anything that cannot be explicitly matched.
template <class R, class W, class T, class ProcessorsType>
struct ParserEnum {
 public:
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads an enum from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed enum or an error.
   */
  static Result<T> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::has_read_reflector<T>) {
      const auto wrap_in_t = [&_r](auto&& _named_tuple) -> Result<T> {
        if (!guard_observable_effect(_r)) [[unlikely]] {
          return error("Could not parse document.");
        }
        try {
          using NT = decltype(_named_tuple);
          return Reflector<T>::to(std::forward<NT>(_named_tuple));
        } catch (std::exception& e) {
          return error(e.what());
        }
      };
      return guarded_parser_read<
                 Parser<R, W, typename Reflector<T>::ReflType, ProcessorsType>>(
                 _r, _var)
          .and_then(wrap_in_t);

    } else if constexpr (internal::underlying_enums_v<ProcessorsType> ||
                         schemaful::IsSchemafulReader<R>) {
      static_assert(internal::enums::is_scoped_enum<T>,
                    "The enum must be a scoped enum in order to retrieve "
                    "the underlying value.");
      return _r.template to_basic_type<std::underlying_type_t<T>>(_var)
          .transform([](const auto _val) { return static_cast<T>(_val); });
    } else if constexpr (requires(const InputVarType& v,
                                  std::string_view& sv) {
                           v.try_clean_string_view(sv);
                         }) {
      std::string_view sv;
      if (_var.try_clean_string_view(sv)) [[likely]] {
        return rfl::string_to_enum<T, internal::enum_names_only_v<ProcessorsType>,
                                   ProcessorsType>(sv);
      }
      return _r.template to_basic_type<std::string>(_var).and_then(
          rfl::string_to_enum<T, internal::enum_names_only_v<ProcessorsType>,
                              ProcessorsType>);
    } else {
      return _r.template to_basic_type<std::string>(_var).and_then(
          rfl::string_to_enum<T, internal::enum_names_only_v<ProcessorsType>,
                              ProcessorsType>);
    }
  }

  /**
   * @brief Writes an enum to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _var The enum value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const T& _var, const P& _parent) {
    if constexpr (internal::has_write_reflector<T>) {
      Parser<R, W, typename Reflector<T>::ReflType, ProcessorsType>::write(
          _w, Reflector<T>::from(_var), _parent);
    } else if constexpr (internal::underlying_enums_v<ProcessorsType> ||
                         schemaful::IsSchemafulWriter<W>) {
      const auto val = static_cast<std::underlying_type_t<T>>(_var);
      ParentType::add_value(_w, val, _parent);
    } else if constexpr (requires { requires W::kDirectStringViewWrite; } &&
                         !internal::enums::is_flag_enum<
                             std::remove_cvref_t<T>>) {
      using CleanE = std::remove_cvref_t<T>;
      constexpr auto kTransform =
          internal::enum_name_transform_v<ProcessorsType>;
      std::string_view sv;
      if (internal::try_enum_to_single_wire_view<T, kTransform>(_var, sv))
          [[likely]] {
        constexpr bool kEntriesCleanAscii = []() consteval {
          if constexpr (internal::has_custom_enum_names_for_transform_v<
                            CleanE, kTransform>) {
            return false;
          } else {
            using Entries = internal::enums::EnumEntries<CleanE>;
            for (std::size_t i = 0U; i < Entries::kEntryCount; ++i) {
              if (!internal::is_clean_ascii_json_sv(Entries::name_at(i))) {
                return false;
              }
            }
            return true;
          }
        }();
        if constexpr (kEntriesCleanAscii &&
                      requires { requires W::kDirectCleanAsciiWrite; }) {
          ParentType::add_value(_w, internal::CleanAsciiStringView{sv},
                                _parent);
        } else if constexpr (internal::has_custom_enum_names_for_transform_v<
                                 CleanE, kTransform> &&
                             requires { requires W::kDirectCleanAsciiWrite; }) {
          if (internal::get_cached_enum_wire_cache<CleanE, kTransform>()
                  .all_clean_ascii) [[likely]] {
            ParentType::add_value(_w, internal::CleanAsciiStringView{sv},
                                  _parent);
          } else {
            ParentType::add_value(_w, sv, _parent);
          }
        } else {
          ParentType::add_value(_w, sv, _parent);
        }
      } else {
        const auto str = rfl::enum_to_string<T, ProcessorsType>(_var);
        ParentType::add_value(_w, str, _parent);
      }
    } else {
      const auto str = rfl::enum_to_string<T, ProcessorsType>(_var);
      ParentType::add_value(_w, str, _parent);
    }
  }
};

}  // namespace rfl::parsing

#endif

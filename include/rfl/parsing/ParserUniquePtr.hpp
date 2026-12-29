#ifndef RFL_PARSING_PARSER_UNIQUE_PTR_HPP_
#define RFL_PARSING_PARSER_UNIQUE_PTR_HPP_

#include <concepts>
#include <memory>
#include <new>
#include <optional>
#include <type_traits>
#include <utility>

#include "../Ref.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../atomic/is_atomic.hpp"
#include "../atomic/remove_atomic_t.hpp"
#include "../atomic/set_atomic.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_field_names_v.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/UniquePtrReader.hpp"

namespace rfl::parsing {

template <class T>
struct is_unique_ptr : std::false_type {};

template <class T>
struct is_unique_ptr<std::unique_ptr<T>> : std::true_type {};

template <class T>
constexpr bool is_unique_ptr_v = is_unique_ptr<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, class ProcessorsType>
struct ParserUniquePtr {
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a unique_ptr from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed unique_ptr or an error.
   */
  static Result<std::unique_ptr<T>> read(const R& _r,
                                         const InputVarType& _var) noexcept {
    if constexpr (atomic::is_atomic_v<T>) {
      using RemoveAtomicT = std::unique_ptr<atomic::remove_atomic_t<T>>;

      static_assert(!internal::has_default_val_v<RemoveAtomicT>,
                    "Atomic types cannot be mixed with rfl::DefaultVal");
      static_assert(!internal::default_if_missing_v<ProcessorsType>,
                    "Atomic types cannot be mixed with rfl::DefaultIfMissing");

      if (!guard_heap_allocation<T>(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      return guarded_parser_read<Parser<R, W, RemoveAtomicT, ProcessorsType>>(
                 _r, _var)
          .transform([](auto&& _t) {
            if (!_t) {
              return std::unique_ptr<T>();
            }
            auto atomic_unique_ptr = std::make_unique<T>();
            atomic::set_atomic(std::move(*_t), atomic_unique_ptr.get());
            return atomic_unique_ptr;
          });

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using S = schemaful::UniquePtrReader<R, W, std::remove_cvref_t<T>,
                                           ProcessorsType>;
      const auto to_unique = [&](const auto& _u) -> Result<std::unique_ptr<T>> {
        return _r.template read_union<std::unique_ptr<T>, S>(_u);
      };
      return _r.to_union(_var).and_then(to_unique);

    } else {
      if (_r.is_empty(_var)) {
        return std::unique_ptr<T>();
      }
      if (!guard_heap_allocation<T>(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      using ElemT = std::remove_cvref_t<T>;
      using ElemParser = Parser<R, W, ElemT, ProcessorsType>;
      constexpr bool kCanDirectHeapRaw =
          !std::is_const_v<T> &&
          !has_class_new_or_delete_v<ElemT> &&
          alignof(ElemT) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__ &&
          internal::max_depth_v<ProcessorsType> == 0U &&
          !internal::no_field_names_v<ProcessorsType> &&
          !std::is_trivially_move_constructible_v<ElemT> &&
          is_default_parser_v<R, W, ElemT, ProcessorsType> &&
          requires(const R& r, const InputVarType& v, ElemT* dst,
                   std::optional<Error>& err) {
            { v.is_object() } -> std::convertible_to<bool>;
            { ElemParser::supports_read_into_raw() } -> std::same_as<bool>;
            ElemParser::read_into_raw_at(r, v, dst, err);
          };
      if constexpr (kCanDirectHeapRaw) {
        if constexpr (ElemParser::supports_read_into_raw()) {
          if (!_var.is_object()) [[unlikely]] {
            return error("Could not cast to object!");
          }
          void* const raw_mem = ::operator new(sizeof(ElemT), std::nothrow);
          if (raw_mem == nullptr) [[unlikely]] {
            return error("Allocation failed.");
          }
          std::optional<Error> err;
          auto* const dst = static_cast<ElemT*>(raw_mem);
          if (!ElemParser::read_into_raw_at(_r, _var, dst, err)) [[unlikely]] {
            ::operator delete(raw_mem);
            return error(std::move(*err));
          }
          return std::unique_ptr<T>(std::launder(dst));
        }
      }
      return guarded_parser_read<ElemParser>(_r, _var)
          .transform([](T&& _t) { return std::make_unique<T>(std::move(_t)); });
    }
  }

  /**
   * @brief Writes a unique_ptr to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _s The unique_ptr to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const std::unique_ptr<T>& _s,
                    const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      auto u = ParentType::add_union(_w, _parent);
      using UnionType = typename ParentType::template Union<decltype(u)>;
      auto p =
          UnionType{.index_ = static_cast<size_t>(_s ? 0 : 1), .union_ = &u};
      if (_s) {
        Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, *_s, p);
      } else {
        ParentType::add_null(_w, p);
      }
    } else {
      if (_s) {
        Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, *_s,
                                                                    _parent);
      } else {
        ParentType::add_null(_w, _parent);
      }
    }
  }

};

}  // namespace rfl::parsing

#endif

#ifndef RFL_PARSING_FIELDSTORAGE_HPP_
#define RFL_PARSING_FIELDSTORAGE_HPP_

#include <memory>
#include <optional>

#include "../internal/is_array.hpp"
#include "RecordReader.hpp"

namespace rfl::parsing {

enum class Storage { slot, raw, live };

// No DTO type or field index in these functions. A hundred records containing
// int share the same conversion. Never write into a disengaged optional.
template <class R, class W, class P, class Member, Storage Mode>
struct FieldStorage {
  using T = std::remove_cv_t<Member>;
  using Input = typename R::InputVarType;
  using Target = std::conditional_t<Mode == Storage::slot, std::optional<T>, T>;

  static void initialize(void* address) {
    auto* p = static_cast<Target*>(address);
    if constexpr (Mode == Storage::slot)
      p->emplace();
    else
      ::new (p) T();
  }

  template <class U, class V>
  static void store(U* p, V&& value) {
    if constexpr (Mode == Storage::slot) {
      p->emplace(std::move(value));
    } else if constexpr (std::is_array_v<U>) {
      if constexpr (internal::is_array_v<V>) {
        store(p, std::move(value.arr_));
      } else {
        for (size_t i = 0; i < std::extent_v<U>; ++i)
          store(&(*p)[i], std::move(value[i]));
      }
    } else if constexpr (Mode == Storage::raw) {
      std::construct_at(p, std::move(value));
    } else if constexpr (!std::is_const_v<Member> &&
                         std::is_assignable_v<U&, V&&>) {
      *p = std::move(value);
    } else {
      static_assert(
          std::is_nothrow_constructible_v<U, V&&>,
          "Replacement of a live nonassignable field must not throw.");
      std::destroy_at(p);
      std::construct_at(p, std::move(value));
    }
  }

  static std::optional<Error> convert(const R& reader, const Input& value,
                                      void* address, std::string_view name) {
    auto* p = static_cast<Target*>(address);
    if constexpr (internal::is_extra_fields_v<T>) {
      auto result = Parser<R, W, typename T::Type, P>::read(reader, value);
      if (!result) return std::move(result).error();
      if constexpr (Mode == Storage::slot)
        (**p).emplace(std::string(name), std::move(*result));
      else
        p->emplace(std::string(name), std::move(*result));
    } else {
      auto result = Parser<R, W, T, P>::read(reader, value);
      if (!result) return std::move(result).error();
      store(p, std::move(*result));
    }
    return {};
  }

  static consteval bool can_initialize() {
    if constexpr (internal::is_default_val_v<T>) {
      using Value = typename internal::default_val_t<T>::Type;
      return std::is_default_constructible_v<Value> &&
             std::is_default_constructible_v<T>;
    } else
      return std::is_default_constructible_v<T>;
  }

  template <bool All, bool IgnoreEmpty, bool FromRecord = false,
            bool Skip = false>
  static consteval auto describe(std::string_view name) {
    using Rules = wire::Rules<T, P, All, IgnoreEmpty>;
    using Field = typename RecordReader<R, P>::Field;
    Field field{name, nullptr, nullptr, Rules::required && !Skip, Rules::extra};
    if constexpr (!Skip &&
                  !(Rules::skip_read && (FromRecord || Mode == Storage::live)))
      field.convert = convert;
    if constexpr (Mode != Storage::live && !Skip && !Rules::required &&
                  (!FromRecord || Rules::extra)) {
      if constexpr (can_initialize())
        field.initialize = initialize;
      else
        field.required = true;
    }
    return field;
  }
};
}  // namespace rfl::parsing
#endif

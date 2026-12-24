#ifndef RFL_PARSING_RECORDSLOTS_HPP_
#define RFL_PARSING_RECORDSLOTS_HPP_

#include "../internal/has_default_val_v.hpp"
#include "../to_view.hpp"
#include "FieldStorage.hpp"

namespace rfl::parsing {

template <class T, class P, class NT = internal::processed_t<T, P>>
struct RecordSlots;

template <class T, class P, class... F>
struct RecordSlots<T, P, NamedTuple<F...>> {
  static constexpr size_t n = sizeof...(F);
  static constexpr bool defaults =
      internal::has_default_val_v<T> && !internal::is_named_tuple_v<T>;
  static constexpr bool global =
      internal::default_if_missing_v<P> && !internal::is_named_tuple_v<T>;
  static constexpr bool external =
      (false || ... || wire::skip_input<T, F::name_>);
  static constexpr bool positional = internal::no_field_names_v<P>;
  using Values = Tuple<std::optional<typename F::Type>...>;
  static constexpr bool supported = P::preserves_bindings && requires {
    T{std::declval<typename F::Type>()...};
  };
  static_assert(!(positional &&
                  (... || internal::is_extra_fields_v<typename F::Type>)),
                "Positional records cannot expand extra fields.");

  template <class R, class W, class Field>
  static consteval auto describe() {
    using Slot = FieldStorage<R, W, P, typename Field::Type, Storage::slot>;
    constexpr bool skip = wire::skip_input<T, Field::name_>;
    constexpr bool all = internal::no_optionals_v<P>;
    constexpr bool seed = defaults || global || skip;
    return Slot::template describe<all, false, seed, skip>(Field::name());
  }

  template <class R, class W, size_t... I>
  static Result<T> read(const R& reader, const typename R::InputVarType& input,
                        std::index_sequence<I...>) {
    using Executor = RecordReader<R, P>;
    static constexpr std::array<typename Executor::Field, n> fields{
        describe<R, W, F>()...};
    Values slots;
    std::array<typename Executor::State, n> state{
        typename Executor::State{&rfl::get<I>(slots)}...};
    // DefaultVal promises a valid initial record even on complete input.
    // Retain eager validation for assignable DefaultIfMissing models.
    // A nonassignable aggregate only needs a seed if a slot is missing.
    std::optional<T> initial;
    if constexpr (defaults || (global && std::is_move_assignable_v<T>))
      initial.emplace();
    if (auto err = read_record<positional, R, P>(reader, input, fields, state))
      return error(std::move(*err));
    if constexpr (defaults || global || external) {
      if ((false || ... || !rfl::get<I>(slots))) {
        if (!initial) initial.emplace();
        auto view = P::template process<T>(to_view(*initial));
        auto fill = []<class U>(std::optional<U>& slot, auto* member) {
          if (!slot) slot.emplace(std::move(*member));
        };
        (fill(rfl::get<I>(slots), rfl::get<I>(view)), ...);
      }
    }
    return T{std::move(*rfl::get<I>(slots))...};
  }
};
}  // namespace rfl::parsing
#endif

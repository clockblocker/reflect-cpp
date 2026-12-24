#ifndef RFL_PARSING_VIEWREADER_HPP_
#define RFL_PARSING_VIEWREADER_HPP_

#include "FieldStorage.hpp"

namespace rfl::parsing {

// Bind existing flattened views, C arrays and backends with processor-specific
// projections to the same selection, duplicate and finalization operations.
template <class R, class W, class P, bool All, bool IgnoreEmpty,
          bool Positional, Storage Mode, class Owner = void, class View,
          size_t... I>
auto read_view_fields(const R& reader, const typename R::InputVarType& input,
                      View& view, std::index_sequence<I...>) {
  using Executor = RecordReader<R, P>;
  static constexpr size_t n = sizeof...(I);
  // Processors can insert a live value (e.g. AddStructName) among
  // pointers to destination members. Never placement-construct over it.
  constexpr auto describe = []<class F>() {
    using M = typename F::Type;
    using Binding = FieldStorage<R, W, P, std::remove_pointer_t<M>,
                                 std::is_pointer_v<M> ? Mode : Storage::live>;
    constexpr bool skip = wire::skip_input<Owner, F::name_>;
    return Binding::template describe<All, IgnoreEmpty, false, skip>(F::name());
  };
  static constexpr std::array<typename Executor::Field, n> fields{
      describe
          .template operator()<tuple_element_t<I, typename View::Fields>>()...};
  const auto bind = []<class M>(M& member) -> void* {
    if constexpr (std::is_pointer_v<M>)
      return const_cast<void*>(static_cast<const void*>(member));
    else
      return std::addressof(member);
  };
  std::array<typename Executor::State, n> state{
      typename Executor::State{bind(rfl::get<I>(view))}...};
  auto err = read_record<Positional, R, P>(reader, input, fields, state);
  if constexpr (Mode == Storage::live)
    return err;
  else
    return std::make_pair(std::array<bool, n>{state[I].written...},
                          std::move(err));
}
}  // namespace rfl::parsing
#endif

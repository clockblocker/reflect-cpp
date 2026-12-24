#ifndef RFL_PARSING_VIEWREADER_HPP_
#define RFL_PARSING_VIEWREADER_HPP_

#include "FieldStorage.hpp"

namespace rfl::parsing {

// Bind existing flattened views, C arrays and backends with processor-specific
// projections to the same selection, duplicate and finalization operations.
template <class R, class W, class P, bool All, bool IgnoreEmpty,
          bool Positional, Storage Mode, class View, size_t... I>
auto read_view_fields(const R& reader, const typename R::InputVarType& input,
                      View& view, std::index_sequence<I...>) {
  using Executor = RecordReader<R, P>;
  static constexpr size_t n = sizeof...(I);
  static constexpr std::array<typename Executor::Field, n> fields{
      FieldStorage<R, W, P,
                   std::remove_pointer_t<typename tuple_element_t<
                       I, typename View::Fields>::Type>,
                   Mode>::template describe<All,
                                            IgnoreEmpty>(
          tuple_element_t<I, typename View::Fields>::name())...};
  std::array<typename Executor::State, n> state{typename Executor::State{
      const_cast<void*>(static_cast<const void*>(rfl::get<I>(view)))}...};
  auto err = read_record<Positional, R, P>(reader, input, fields, state);
  if constexpr (Mode == Storage::live)
    return err;
  else
    return std::make_pair(std::array<bool, n>{state[I].written...},
                          std::move(err));
}
}  // namespace rfl::parsing
#endif

#ifndef RFL_PARSING_VIEWREADER_HPP_
#define RFL_PARSING_VIEWREADER_HPP_

#include <array>
#include <cstdint>
#include <utility>
#include <variant>

#include "../internal/default_tag.hpp"
#include "FieldStorage.hpp"
#include "call_destructors_where_necessary.hpp"

namespace rfl::parsing {

// Bind existing flattened views, C arrays and backends with processor-specific
// projections to the same selection, duplicate and finalization operations.
template <class R, class W, class P, bool All, bool IgnoreEmpty,
          bool Positional, Storage Mode, class Owner = void,
          bool FromRecord = false, class View, size_t... I>
auto read_view_fields(const R& reader, const typename R::InputVarType& input,
                      View& view, std::index_sequence<I...>) {
  using Executor = RecordReader<R, P>;
  static constexpr size_t n = sizeof...(I);
  using IndexTraits = wire::detail::NamedTupleIndexTraits<View>;
  static constexpr bool has_extra = (IndexTraits::kExtraIndex < n);
  // Processors can insert a live value (e.g. AddStructName) among
  // pointers to destination members. Never placement-construct over it.
  constexpr auto describe = []<std::size_t Idx>() {
    using F = tuple_element_t<Idx, typename View::Fields>;
    using M = typename F::Type;
    using Binding = FieldStorage<R, W, P, std::remove_pointer_t<M>,
                                 std::is_pointer_v<M> ? Mode : Storage::live>;
    constexpr bool skip = wire::skip_input_at<Owner, View, Idx, P>() ||
                          wire::meta_skip_read_at<Owner, View, Idx, P>();
    constexpr bool meta_def =
        wire::meta_default_at<Owner, View, Idx, P>();
    constexpr bool has_def_tag =
        internal::is_defaulted_tag_field_v<P, Owner, F::name_>;
    constexpr auto def_tag_val =
        internal::defaulted_tag_value_v<P, Owner, F::name_>;
    return Binding::template describe<All, IgnoreEmpty, FromRecord, skip,
                                      meta_def, has_def_tag, def_tag_val>(
        F::name());
  };
  static constexpr std::array<typename Executor::Field, n> fields{
      describe.template operator()<I>()...};
  static constexpr auto masks = make_record_masks(fields);
  static constexpr bool has_active_extra =
      has_extra && fields[IndexTraits::kExtraIndex].extra;
  static_assert(!(Positional && has_active_extra),
                "Positional records cannot capture extra fields.");
  const internal::StaticIndexView* index_view =
      record_index_view<Positional, IndexTraits::kExtraIndex, fields>();

  const auto bind = []<class M>(M& member) -> void* {
    if constexpr (std::is_pointer_v<M>)
      return const_cast<void*>(static_cast<const void*>(member));
    else
      return std::addressof(member);
  };
  std::array<void*, n> targets{bind(rfl::get<I>(view))...};
  std::array<std::uint64_t, kRecordMaskWords<n>> seen{};
  std::array<std::uint64_t, kRecordMaskWords<n>> written{};
  // Guard partial raw-storage constructions if read_record throws before
  // returning `set` to the caller.
  bool handed_off = false;
  struct RawUnwindGuard {
    bool& handed_off;
    const std::array<std::uint64_t, kRecordMaskWords<n>>& written;
    View& view;
    ~RawUnwindGuard() {
      if constexpr (Mode == Storage::raw) {
        if (!handed_off) {
          std::array<bool, n> set{
              ((written[I >> 6] & (std::uint64_t{1} << (I & 63U))) != 0U)...};
          call_destructors_where_necessary(set, &view);
        }
      }
    }
  } unwind_guard{handed_off, written, view};

  std::conditional_t<has_active_extra, ExtraKeyTracker, std::monostate>
      extras_storage{};
  void* extras_ptr = nullptr;
  bool (*remember_extra)(void*, std::string_view) = nullptr;
  if constexpr (has_active_extra) {
    extras_ptr = &extras_storage;
    remember_extra = &ExtraKeyTracker::remember;
  }

  // For Storage::live with active ExtraFields, stash any default-initialized
  // presets before read_record so incoming keys insert in O(1) without
  // rescanning, then merge presets back via the shared O(P + M) helper.
  if constexpr (Mode == Storage::live && has_active_extra) {
    auto& live_extra =
        internal::unwrap_field_value(rfl::get<IndexTraits::kExtraIndex>(view));
    auto preset_extra = std::move(live_extra);
    live_extra.clear();
    auto err = read_record<Positional, R, P>(
        reader, input, fields, masks, targets, seen, written, index_view,
        IndexTraits::kExtraIndex, extras_ptr, remember_extra);
    if (!err) {
      merge_extra_fields_presets(preset_extra, live_extra);
    }
    return err;
  } else {
    auto err = read_record<Positional, R, P>(
        reader, input, fields, masks, targets, seen, written, index_view,
        IndexTraits::kExtraIndex, extras_ptr, remember_extra);
    if constexpr (Mode == Storage::live) {
      return err;
    } else {
      std::array<bool, n> set{
          ((written[I >> 6] & (std::uint64_t{1} << (I & 63U))) != 0U)...};
      handed_off = true;
      return std::make_pair(set, std::move(err));
    }
  }
}
}  // namespace rfl::parsing
#endif

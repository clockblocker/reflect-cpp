#ifndef RFL_INTERNAL_PROCESSORS_HPP_
#define RFL_INTERNAL_PROCESSORS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "internal/always_inline.hpp"
#include "internal/is_rename.hpp"
#include "internal/metadata_fwd.hpp"
#include "StringLiteral.hpp"

namespace rfl {

template <StringLiteral _name, class T>
struct Field;

template <StringLiteral _name, class T>
struct Rename;

template <class... Ps>
struct Processors;

namespace internal {

template <class P>
inline constexpr bool is_marker_processor_v = requires {
  requires P::is_marker_processor;
};

template <class P>
inline constexpr std::size_t processor_added_prefix_v =
    []() consteval -> std::size_t {
  if constexpr (requires { P::added_prefix_fields; }) {
    return P::added_prefix_fields;
  } else {
    return 0U;
  }
}();

template <class P>
inline constexpr bool preserves_bindings_processor_v =
    is_marker_processor_v<P> || requires { requires P::preserves_bindings; };

template <class P>
struct IsMarkerOrMarkerPack : std::bool_constant<is_marker_processor_v<P>> {};

template <class... Ps>
struct IsMarkerOrMarkerPack<Processors<Ps...>>
    : std::bool_constant<(IsMarkerOrMarkerPack<Ps>::value && ...)> {};

template <class... Ps>
inline constexpr bool all_marker_processors_v =
    (IsMarkerOrMarkerPack<Ps>::value && ...);

template <class T, class P>
struct ProcessorStep {};

template <class Value>
struct ProcessorPipe {
  Value value_;

  constexpr Value&& take() && noexcept {
    return std::forward<Value>(value_);
  }

  template <class T, class P>
  friend auto operator|(ProcessorPipe&& _pipe, ProcessorStep<T, P>) {
    using Next = decltype(P::template process<T>(
        std::forward<Value>(_pipe.value_)));
    return ProcessorPipe<Next>{
        P::template process<T>(std::forward<Value>(_pipe.value_))};
  }
};

template <class... Active>
struct ActiveProcessors {
  template <class T, class NamedTupleType>
  RFL_ALWAYS_INLINE static auto process(NamedTupleType&& _named_tuple) {
    if constexpr (sizeof...(Active) == 0) {
      return std::forward<NamedTupleType>(_named_tuple);
    } else {
      return (ProcessorPipe<NamedTupleType&&>{
                  std::forward<NamedTupleType>(_named_tuple)} |
              ... | ProcessorStep<T, Active>{})
          .take();
    }
  }
};

template <class P1>
struct ActiveProcessors<P1> {
  template <class T, class NamedTupleType>
  RFL_ALWAYS_INLINE static auto process(NamedTupleType&& _named_tuple) {
    return P1::template process<T>(std::forward<NamedTupleType>(_named_tuple));
  }
};

template <class P1, class P2>
struct ActiveProcessors<P1, P2> {
  template <class T, class NamedTupleType>
  RFL_ALWAYS_INLINE static auto process(NamedTupleType&& _named_tuple) {
    return P2::template process<T>(
        P1::template process<T>(std::forward<NamedTupleType>(_named_tuple)));
  }
};

template <class P1, class P2, class P3>
struct ActiveProcessors<P1, P2, P3> {
  template <class T, class NamedTupleType>
  RFL_ALWAYS_INLINE static auto process(NamedTupleType&& _named_tuple) {
    return P3::template process<T>(P2::template process<T>(
        P1::template process<T>(std::forward<NamedTupleType>(_named_tuple))));
  }
};

template <class P1, class P2, class P3, class P4>
struct ActiveProcessors<P1, P2, P3, P4> {
  template <class T, class NamedTupleType>
  RFL_ALWAYS_INLINE static auto process(NamedTupleType&& _named_tuple) {
    return P4::template process<T>(
        P3::template process<T>(P2::template process<T>(
            P1::template process<T>(
                std::forward<NamedTupleType>(_named_tuple)))));
  }
};

template <class... P1s, class... P2s>
ActiveProcessors<P1s..., P2s...> operator+(ActiveProcessors<P1s...>,
                                           ActiveProcessors<P2s...>) noexcept;

template <class P>
struct ActiveProcessorList {
  using type = std::conditional_t<IsMarkerOrMarkerPack<P>::value,
                                  ActiveProcessors<>, ActiveProcessors<P>>;
};

template <class... SubPs>
struct ActiveProcessorList<Processors<SubPs...>> {
  using type = decltype((ActiveProcessors<>{} + ... +
                         typename ActiveProcessorList<SubPs>::type{}));
};

template <class P>
using active_processor_list_t = typename ActiveProcessorList<P>::type;

template <std::size_t _len>
constexpr StringLiteral<_len + 1> make_metadata_string_literal(
    const std::string_view _sv) noexcept {
  std::array<char, _len + 1> buf{};
  for (std::size_t i = 0; i < _len; ++i) {
    buf[i] = _sv[i];
  }
  return StringLiteral<_len + 1>(buf);
}

template <StringLiteral _new_name, class FieldT>
struct rebind_metadata_field_name;

template <StringLiteral _new_name, StringLiteral _old_name, class T>
struct rebind_metadata_field_name<_new_name, Field<_old_name, T>> {
  using type = Field<_new_name, T>;
};

template <class RawNT>
struct extract_raw_nt_names;

template <template <class...> class NTTmpl, class... RFs>
struct extract_raw_nt_names<NTTmpl<RFs...>> {
  static constexpr std::size_t kSize = sizeof...(RFs);
  static constexpr std::array<std::string_view, kSize> kNames = {
      RFs::name()...};
};

inline constexpr std::size_t kNoMetadataOrigin = static_cast<std::size_t>(-1);

template <std::size_t _idx>
struct MetaRenameSlotTag {};

template <class T>
struct ExtractMetaRenameSlot {
  static constexpr bool valid = false;
  static constexpr std::size_t index = 0U;
};

template <std::size_t _idx>
struct ExtractMetaRenameSlot<MetaRenameSlotTag<_idx>> {
  static constexpr bool valid = true;
  static constexpr std::size_t index = _idx;
};

template <std::size_t _idx>
struct ExtractMetaRenameSlot<MetaRenameSlotTag<_idx>*> {
  static constexpr bool valid = true;
  static constexpr std::size_t index = _idx;
};

template <std::size_t _idx>
struct ExtractMetaRenameSlot<const MetaRenameSlotTag<_idx>*> {
  static constexpr bool valid = true;
  static constexpr std::size_t index = _idx;
};

template <StringLiteral _name, class T>
struct ExtractMetaRenameSlot<Rename<_name, T>>
    : ExtractMetaRenameSlot<std::remove_cvref_t<T>> {};

template <StringLiteral _name, class T>
struct ExtractMetaRenameSlot<Rename<_name, T>*>
    : ExtractMetaRenameSlot<std::remove_cvref_t<T>> {};

template <StringLiteral _name, class T>
struct ExtractMetaRenameSlot<const Rename<_name, T>*>
    : ExtractMetaRenameSlot<std::remove_cvref_t<T>> {};

template <class F, std::size_t _idx, bool _is_rename>
struct MetaTaggedVal {
  using type = const MetaRenameSlotTag<_idx>*;
};

template <class F, std::size_t _idx>
struct MetaTaggedVal<F, _idx, true> {
  using type = const Rename<F::name_, MetaRenameSlotTag<_idx>>*;
};

template <class NT, class Seq>
struct MakeMetaTaggedNT;

template <template <class...> class NTTmpl, class... Fs, std::size_t... Is>
struct MakeMetaTaggedNT<NTTmpl<Fs...>, std::index_sequence<Is...>> {
  template <class F, std::size_t I>
  using TaggedVal = typename MetaTaggedVal<
      F, I,
      is_rename_v<std::remove_cv_t<std::remove_pointer_t<
          std::remove_cvref_t<typename F::Type>>>>>::type;
  using type = NTTmpl<Field<Fs::name_, TaggedVal<Fs, Is>>...>;
};

template <std::size_t _n>
constexpr bool same_metadata_name_arrays(
    const std::array<std::string_view, _n>& _a,
    const std::array<std::string_view, _n>& _b) noexcept {
  for (std::size_t i = 0U; i < _n; ++i) {
    if (_a[i] != _b[i]) return false;
  }
  return true;
}

template <class TF, std::size_t _cur_n>
consteval std::size_t extract_tracked_origin_slot() noexcept {
  using Extracted =
      ExtractMetaRenameSlot<std::remove_cvref_t<typename TF::Type>>;
  if constexpr (Extracted::valid && Extracted::index < _cur_n) {
    return Extracted::index;
  } else {
    return kNoMetadataOrigin;
  }
}

template <template <class...> class NTTmpl, class... TFs, std::size_t _cur_n>
consteval std::array<std::size_t, sizeof...(TFs)> extract_tracked_origins_nt(
    std::type_identity<NTTmpl<TFs...>>,
    const std::array<std::size_t, _cur_n>& _cur_origins) noexcept {
  if constexpr (sizeof...(TFs) == 0U) {
    return {};
  } else {
    constexpr std::array<std::size_t, sizeof...(TFs)> origin_slots = {
        extract_tracked_origin_slot<TFs, _cur_n>()...};
    std::array<std::size_t, sizeof...(TFs)> out{};
    for (std::size_t j = 0U; j < sizeof...(TFs); ++j) {
      out[j] = (origin_slots[j] < _cur_n) ? _cur_origins[origin_slots[j]]
                                          : kNoMetadataOrigin;
    }
    return out;
  }
}

template <std::size_t _raw_n, std::size_t _offset>
struct InitialMetadataOrigins {
  static constexpr std::array<std::size_t, _raw_n> kOrigins = []() consteval {
    std::array<std::size_t, _raw_n> init{};
    for (std::size_t r = 0U; r < _raw_n; ++r) {
      init[r] = (r >= _offset) ? r : kNoMetadataOrigin;
    }
    return init;
  }();
};

template <class T, class CurNT, class CurOriginsHolder, class ActiveList>
struct TrackActiveOrigins;

template <class T, class CurNT, class CurOriginsHolder>
struct TrackActiveOrigins<T, CurNT, CurOriginsHolder, ActiveProcessors<>> {
  static constexpr auto kOrigins = CurOriginsHolder::kOrigins;
};

template <class T, class CurNT, class CurOriginsHolder, class P, class... Rest>
struct TrackActiveOrigins<T, CurNT, CurOriginsHolder,
                          ActiveProcessors<P, Rest...>> {
  using CleanCurNT = std::remove_cvref_t<CurNT>;
  using NextNT = std::remove_cvref_t<decltype(P::template process<T>(
      std::declval<CurNT>()))>;

  struct NextOriginsHolder {
    static constexpr std::size_t kCurN =
        extract_raw_nt_names<CleanCurNT>::kSize;
    static constexpr std::size_t kNextN = extract_raw_nt_names<NextNT>::kSize;
    static constexpr std::array<std::size_t, kNextN> kOrigins = []() consteval {
      std::array<std::size_t, kNextN> out{};
      for (std::size_t j = 0U; j < kNextN; ++j) {
        out[j] = kNoMetadataOrigin;
      }
      if constexpr (kCurN == 0U || kNextN == 0U) {
        return out;
      } else if constexpr (preserves_bindings_processor_v<P> &&
                           kNextN == kCurN + processor_added_prefix_v<P>) {
        constexpr std::size_t kPref = processor_added_prefix_v<P>;
        for (std::size_t r = 0U; r < kCurN; ++r) {
          out[kPref + r] = CurOriginsHolder::kOrigins[r];
        }
        return out;
      } else {
        constexpr auto kCurNames = extract_raw_nt_names<CleanCurNT>::kNames;
        constexpr auto kNextNames = extract_raw_nt_names<NextNT>::kNames;
        using TaggedCurNT = typename MakeMetaTaggedNT<
            CleanCurNT, std::make_index_sequence<kCurN>>::type;
        if constexpr (requires {
                        P::template process<T>(std::declval<TaggedCurNT>());
                      }) {
          using TrackedNT =
              std::remove_cvref_t<decltype(P::template process<T>(
                  std::declval<TaggedCurNT>()))>;
          if constexpr (extract_raw_nt_names<TrackedNT>::kSize == kNextN) {
            if constexpr (same_metadata_name_arrays(
                              extract_raw_nt_names<TrackedNT>::kNames,
                              kNextNames)) {
              return extract_tracked_origins_nt(
                  std::type_identity<TrackedNT>{},
                  CurOriginsHolder::kOrigins);
            }
          }
        }
        std::array<std::size_t, kNextN> by_name{};
        for (std::size_t j = 0U; j < kNextN; ++j) {
          by_name[j] = kNoMetadataOrigin;
          for (std::size_t r = 0U; r < kCurN; ++r) {
            if (kNextNames[j] == kCurNames[r]) {
              by_name[j] = CurOriginsHolder::kOrigins[r];
              break;
            }
          }
        }
        return by_name;
      }
    }();
  };

  static constexpr auto kOrigins =
      TrackActiveOrigins<T, NextNT, NextOriginsHolder,
                         ActiveProcessors<Rest...>>::kOrigins;
};

template <class T, class RawNT, class ProcessorsType>
consteval auto resolve_processor_raw_origins() noexcept {
  using CleanRaw = std::remove_cvref_t<RawNT>;
  constexpr std::size_t kRawN = extract_raw_nt_names<CleanRaw>::kSize;
  constexpr std::size_t kOffset = metadata_field_offset_v<T>;
  using Active = active_processor_list_t<ProcessorsType>;
  return TrackActiveOrigins<T, RawNT, InitialMetadataOrigins<kRawN, kOffset>,
                            Active>::kOrigins;
}

template <class T, class InitNT, class RawNT, class ActiveList,
          bool PreservesBindings, std::size_t AddedPrefix,
          template <class...> class NTTmpl, class... PFs>
RFL_ALWAYS_INLINE auto apply_metadata_renames_nt(NTTmpl<PFs...>&& _processed) {
  using MetaTarget = effective_meta_target_t<T>;
  constexpr std::size_t kOffset = metadata_field_offset_v<T>;
  constexpr std::size_t kRawN = extract_raw_nt_names<RawNT>::kSize;
  constexpr std::size_t kProcN = sizeof...(PFs);
  constexpr auto kRawNames = extract_raw_nt_names<RawNT>::kNames;
  constexpr std::array<std::size_t, kProcN> kOrigins = []() consteval {
    if constexpr (PreservesBindings && (kProcN == kRawN + AddedPrefix)) {
      std::array<std::size_t, kProcN> out{};
      for (std::size_t i = 0U; i < kProcN; ++i) {
        if (i >= AddedPrefix + kOffset && (i - AddedPrefix) < kRawN) {
          out[i] = i - AddedPrefix;
        } else {
          out[i] = kNoMetadataOrigin;
        }
      }
      return out;
    } else {
      return TrackActiveOrigins<T, InitNT,
                                InitialMetadataOrigins<kRawN, kOffset>,
                                ActiveList>::kOrigins;
    }
  }();
  constexpr bool kUniqueWireNames = [&]() consteval {
    std::array<std::string_view, kProcN> names =
        extract_raw_nt_names<NTTmpl<PFs...>>::kNames;
    for (std::size_t i = 0U; i < kProcN; ++i) {
      const std::size_t raw_idx = kOrigins[i];
      if (raw_idx < kRawN) {
        const auto meta =
            metadata_find_wire_entry<MetaTarget>(kRawNames[raw_idx]);
        if (meta.found && !meta.rename.empty()) {
          names[i] = meta.rename;
        }
      }
    }
    for (std::size_t i = 0U; i < kProcN; ++i) {
      for (std::size_t j = i + 1U; j < kProcN; ++j) {
        if (names[i] == names[j]) {
          return false;
        }
      }
    }
    return true;
  }();
  static_assert(
      kUniqueWireNames,
      "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields rename "
      "produces duplicate wire field names.");
  return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
    auto map_one = [&]<std::size_t _i, class PF>() {
      constexpr std::size_t kRawIdx = kOrigins[_i];
      if constexpr (kRawIdx < kRawN) {
        constexpr std::string_view kRawName = kRawNames[kRawIdx];
        constexpr auto kMeta =
            metadata_find_wire_entry<MetaTarget>(kRawName);
        if constexpr (kMeta.found && !kMeta.rename.empty()) {
          constexpr auto kNewLit =
              make_metadata_string_literal<kMeta.rename.size()>(
                  kMeta.rename);
          using NewField =
              typename rebind_metadata_field_name<kNewLit, PF>::type;
          return NewField(std::move(_processed.template get<
                                    static_cast<int>(_i)>()));
        } else {
          return PF(std::move(_processed.template get<
                              static_cast<int>(_i)>()));
        }
      } else {
        return PF(std::move(_processed.template get<
                            static_cast<int>(_i)>()));
      }
    };
    return NTTmpl<decltype(map_one.template operator()<_is, PFs>())...>(
        map_one.template operator()<_is, PFs>()...);
  }(std::make_index_sequence<kProcN>{});
}

template <class T, class InitNT, class RawNT, class ActiveList,
          bool PreservesBindings, std::size_t AddedPrefix, class ProcessedNT>
RFL_ALWAYS_INLINE auto apply_metadata_renames(ProcessedNT&& _processed) {
  using MetaTarget = effective_meta_target_t<T>;
  if constexpr (!metadata_needs_wire_processing_v<MetaTarget>) {
    return std::forward<ProcessedNT>(_processed);
  } else {
    using CleanRaw = std::remove_cvref_t<RawNT>;
    using CleanProc = std::remove_cvref_t<ProcessedNT>;
    constexpr std::size_t kOffset = metadata_field_offset_v<T>;
    constexpr std::size_t kRawN = extract_raw_nt_names<CleanRaw>::kSize;
    constexpr std::size_t kProcN = extract_raw_nt_names<CleanProc>::kSize;
    static_assert(
        !is_metadata_named_tuple_or_readonly_v<metadata_target_t<T>> ||
            !metadata_has_field_renames_v<MetaTarget>,
        "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields cannot use "
        "`rename` on rfl::NamedTuple or rfl::Readonly / structural-view types "
        "(their rfl::Field<\"name\", ...> types already define wire names; "
        "attach `rename` to the source aggregate struct before projecting).");
    if constexpr (kOffset <= kRawN) {
      constexpr auto kRawNames = extract_raw_nt_names<CleanRaw>::kNames;
      static_assert(
          metadata_validate_wire_trait_names<MetaTarget>(kRawNames, kOffset),
          "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields specifies a "
          "wire trait (rename/default_if_missing/skip_read/skip_write) for an "
          "unknown field name.");
    }
    if constexpr (!metadata_has_field_renames_v<MetaTarget> || kProcN == 0U) {
      return std::forward<ProcessedNT>(_processed);
    } else {
      auto owned = std::forward<ProcessedNT>(_processed);
      return apply_metadata_renames_nt<T, InitNT, CleanRaw, ActiveList,
                                       PreservesBindings, AddedPrefix>(
          std::move(owned));
    }
  }
}

}  // namespace internal

/// Represents a collection of processors that transform named tuples sequentially.
/// Processors are applied from left to right, each transforming the output of the previous one.
template <class... Ps>
struct Processors {
  // True when every processor preserves the 1-to-1 positional order of struct
  // members (markers, renaming-only processors, prefix-adding AddStructName,
  // and in-place WireMetadata/Metadata renames).
  static constexpr bool preserves_bindings =
      (internal::preserves_bindings_processor_v<Ps> && ...);

  static constexpr std::size_t added_prefix_fields =
      (std::size_t{0} + ... + internal::processor_added_prefix_v<Ps>);

  /// Processes a named tuple by applying all non-marker processors in order.
  /// @tparam T The type of the struct being processed
  /// @tparam NamedTupleType The type of the named tuple
  /// @param _named_tuple The named tuple to process
  /// @return The transformed named tuple after all processors have been applied
  template <class T, class NamedTupleType>
  RFL_ALWAYS_INLINE static auto process(NamedTupleType&& _named_tuple) {
    using RawNT = std::remove_cvref_t<NamedTupleType>;
    if constexpr (internal::all_marker_processors_v<Ps...>) {
      return internal::apply_metadata_renames<
          T, NamedTupleType, RawNT, internal::ActiveProcessors<>,
          preserves_bindings, added_prefix_fields>(
          std::forward<NamedTupleType>(_named_tuple));
    } else {
      using Active = decltype((internal::ActiveProcessors<>{} + ... +
                               internal::active_processor_list_t<Ps>{}));
      return internal::apply_metadata_renames<
          T, NamedTupleType, RawNT, Active, preserves_bindings,
          added_prefix_fields>(Active::template process<T>(
          std::forward<NamedTupleType>(_named_tuple)));
    }
  }
};

}  // namespace rfl

#endif

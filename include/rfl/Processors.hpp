#ifndef RFL_INTERNAL_PROCESSORS_HPP_
#define RFL_INTERNAL_PROCESSORS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Metadata.hpp"
#include "StringLiteral.hpp"

namespace rfl {

template <StringLiteral _name, class T>
struct Field;

namespace internal {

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

template <class T, class RawNT, template <class...> class NTTmpl, class... PFs>
auto apply_metadata_renames_nt(NTTmpl<PFs...>&& _processed) {
  using MetaTarget = metadata_target_t<T>;
  constexpr std::size_t kOffset = metadata_field_offset_v<T>;
  constexpr std::size_t kRawN = extract_raw_nt_names<RawNT>::kSize;
  constexpr std::size_t kProcN = sizeof...(PFs);
  constexpr std::size_t kPrefix = kProcN >= kRawN ? (kProcN - kRawN) : 0U;
  constexpr auto kRawNames = extract_raw_nt_names<RawNT>::kNames;
  if constexpr (kOffset <= kRawN) {
    static_assert(
        metadata_validate_wire_trait_names<MetaTarget>(kRawNames, kOffset),
        "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields specifies a "
        "wire trait (rename/default_if_missing/skip_read/skip_write) for an "
        "unknown field name.");
  }
  if constexpr (!metadata_has_field_renames_v<MetaTarget>) {
    return std::move(_processed);
  } else {
    return [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      auto map_one = [&]<std::size_t _i, class PF>() {
        if constexpr (_i >= kPrefix + kOffset && (_i - kPrefix) < kRawN) {
          constexpr std::string_view kRawName = kRawNames[_i - kPrefix];
          constexpr auto kMeta =
              metadata_find_constexpr_field<MetaTarget>(kRawName);
          if constexpr (kMeta.has_value() && !kMeta->rename.empty()) {
            constexpr auto kNewLit =
                make_metadata_string_literal<kMeta->rename.size()>(
                    kMeta->rename);
            using NewField = typename rebind_metadata_field_name<kNewLit,
                                                                 PF>::type;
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
}

template <class T, class RawNT, class ProcessedNT>
auto apply_metadata_renames(ProcessedNT&& _processed) {
  using MetaTarget = metadata_target_t<T>;
  if constexpr (!metadata_needs_wire_processing_v<MetaTarget>) {
    return std::forward<ProcessedNT>(_processed);
  } else {
    auto owned = std::forward<ProcessedNT>(_processed);
    return apply_metadata_renames_nt<T, std::remove_cvref_t<RawNT>>(
        std::move(owned));
  }
}

template <class P>
inline constexpr bool is_marker_processor_v = requires {
  requires P::is_marker_processor;
};

template <class... Active>
struct ActiveProcessors {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    return std::forward<NamedTupleType>(_named_tuple);
  }
};

template <class Head, class... Tail>
struct ActiveProcessors<Head, Tail...> {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    if constexpr (sizeof...(Tail) == 0) {
      return Head::template process<T>(
          std::forward<NamedTupleType>(_named_tuple));
    } else {
      return ActiveProcessors<Tail...>::template process<T>(
          Head::template process<T>(
              std::forward<NamedTupleType>(_named_tuple)));
    }
  }
};

template <class ActiveList, class... Remaining>
struct FilterActiveProcessors {
  using type = ActiveList;
};

template <class... Active, class Head, class... Tail>
struct FilterActiveProcessors<ActiveProcessors<Active...>, Head, Tail...>
    : FilterActiveProcessors<
          std::conditional_t<is_marker_processor_v<Head>,
                             ActiveProcessors<Active...>,
                             ActiveProcessors<Active..., Head>>,
          Tail...> {};

}  // namespace internal

/// Represents a collection of processors that transform named tuples sequentially.
/// Processors are applied from left to right, each transforming the output of the previous one.
template <class... Ps>
struct Processors {
  /// Processes a named tuple by applying all non-marker processors in order.
  /// @tparam T The type of the struct being processed
  /// @tparam NamedTupleType The type of the named tuple
  /// @param _named_tuple The named tuple to process
  /// @return The transformed named tuple after all processors have been applied
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    using RawNT = std::remove_cvref_t<NamedTupleType>;
    if constexpr ((internal::is_marker_processor_v<Ps> && ...)) {
      return internal::apply_metadata_renames<T, RawNT>(
          std::forward<NamedTupleType>(_named_tuple));
    } else {
      using Active = typename internal::FilterActiveProcessors<
          internal::ActiveProcessors<>, Ps...>::type;
      return internal::apply_metadata_renames<T, RawNT>(
          Active::template process<T>(
              std::forward<NamedTupleType>(_named_tuple)));
    }
  }
};

}  // namespace rfl

#endif

#ifndef RFL_INTERNAL_ENUMS_ENUMINDEX_HPP_
#define RFL_INTERNAL_ENUMS_ENUMINDEX_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>

#include "../NameIndex.hpp"
#include "is_flag_enum.hpp"

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
#include "cpp20/enchantum_traits.hpp"
#else
#include <meta>
#endif

namespace rfl::internal::enums {

/// Default small-cardinality threshold for enum `StaticIndexPlan` hashing.
/// Below this threshold, C++20 dispatches directly to `enchantum::cast<E>`
/// without building or materializing any index table.
inline constexpr std::size_t kDefaultEnumHashThreshold = 16U;

template <class EnumType>
struct EnumEntries {
  using E = std::remove_cvref_t<EnumType>;
  static constexpr bool kIsFlag = is_flag_enum<E>;

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static constexpr std::size_t kEntryCount = enchantum::entries<E>.size();

  static constexpr std::string_view name_at(const std::size_t i) noexcept {
    return enchantum::entries<E>[i].second;
  }

  static constexpr E value_at(const std::size_t i) noexcept {
    return enchantum::entries<E>[i].first;
  }
#else
  static constexpr std::size_t kEntryCount = []() consteval {
    return std::meta::enumerators_of(^^E).size();
  }();

  static constexpr std::array<std::string_view, kEntryCount> kNames =
      []() consteval {
        const auto enumerators = std::meta::enumerators_of(^^E);
        std::array<std::string_view, kEntryCount> out{};
        for (std::size_t i = 0; i < kEntryCount; ++i) {
          out[i] = std::meta::identifier_of(enumerators[i]);
        }
        return out;
      }();

  static constexpr std::array<E, kEntryCount> kValues = []() consteval {
    const auto enumerators = std::meta::enumerators_of(^^E);
    std::array<E, kEntryCount> out{};
    for (std::size_t i = 0; i < kEntryCount; ++i) {
      out[i] = std::meta::extract<E>(enumerators[i]);
    }
    return out;
  }();

  static constexpr std::string_view name_at(const std::size_t i) noexcept {
    return kNames[i];
  }

  static constexpr E value_at(const std::size_t i) noexcept {
    return kValues[i];
  }
#endif

  static constexpr std::array<std::string_view, kEntryCount> make_names() noexcept {
    std::array<std::string_view, kEntryCount> out{};
    for (std::size_t i = 0; i < kEntryCount; ++i) out[i] = name_at(i);
    return out;
  }

  static constexpr std::array<E, kEntryCount> make_values() noexcept {
    std::array<E, kEntryCount> out{};
    for (std::size_t i = 0; i < kEntryCount; ++i) out[i] = value_at(i);
    return out;
  }
};

/// Pure-`.rodata` enum index indexing `EnumEntries<E>` directly without
/// duplicating `enchantum::entries<E>` into secondary `NameEntry` arrays.
template <class EnumType,
          std::size_t LinearThreshold = kDefaultEnumHashThreshold>
struct EnumNameIndex {
  using E = std::remove_cvref_t<EnumType>;
  using Entries = EnumEntries<E>;
  static constexpr std::size_t kN = Entries::kEntryCount;
  static constexpr std::uint32_t kNotFound = StaticIndexView::kNotFound;

 private:
  using PlanT = StaticIndexPlan<kN, LinearThreshold>;
  static constexpr PlanT kPlan = []() constexpr {
    const auto names = Entries::make_names();
    const auto unique = name_index_detail::deduplicate_keys<kN>(names);
    return PlanT::build(names, unique.indices, unique.count, &unique.raw_fnv);
  }();

  static constexpr auto kStorage =
      materialize_static_index<kN, kPlan.active, PlanT::kTableCap,
                               kPlan.strategy>(kPlan);

 public:
  static constexpr NameIndexStrategy kStrategy = kPlan.strategy;
  static constexpr std::size_t kKeyCount = kPlan.active;
  static constexpr std::size_t kHashTableCap = PlanT::kTableCap;
  static constexpr std::size_t kBuildProbes = kPlan.build_probes;
  static constexpr std::size_t kMaxCluster = kPlan.max_cluster;
  static constexpr StaticIndexView kView = kStorage.view();

  static std::uint32_t find(const std::string_view key) noexcept {
    return lookup_static_index<false>(
        kView, key,
        [](const std::uint32_t i) noexcept -> std::string_view {
          return Entries::name_at(i);
        });
  }
};

template <class EnumType,
          std::size_t LinearThreshold = kDefaultEnumHashThreshold>
inline std::optional<std::remove_cvref_t<EnumType>> lookup_enum_by_name(
    const std::string_view str) noexcept {
  using E = std::remove_cvref_t<EnumType>;
  using Entries = EnumEntries<E>;
  if constexpr (Entries::kEntryCount == 0U) {
    return std::nullopt;
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  } else if constexpr (Entries::kEntryCount < LinearThreshold) {
    return enchantum::cast<E>(str);
#endif
  } else {
    using Index = EnumNameIndex<E, LinearThreshold>;
    const std::uint32_t idx = Index::find(str);
    if (idx == Index::kNotFound) return std::nullopt;
    return Entries::value_at(static_cast<std::size_t>(idx));
  }
}

}  // namespace rfl::internal::enums

namespace rfl::wire {

/// Codec-free enum metadata and shared static name lookup.
template <class EnumType>
struct Enum {
  using E = std::remove_cvref_t<EnumType>;
  using Entries = internal::enums::EnumEntries<E>;
  static constexpr std::size_t size = Entries::kEntryCount;
  static constexpr bool is_flag = Entries::kIsFlag;
  static constexpr auto names = Entries::make_names();
  static constexpr auto values = Entries::make_values();

  template <std::size_t LinearThreshold =
                internal::enums::kDefaultEnumHashThreshold>
  using NameLookup = internal::enums::EnumNameIndex<E, LinearThreshold>;

  static std::optional<E> find(const std::string_view key) noexcept {
    return internal::enums::lookup_enum_by_name<E>(key);
  }
};

}  // namespace rfl::wire

#endif  // RFL_INTERNAL_ENUMS_ENUMINDEX_HPP_

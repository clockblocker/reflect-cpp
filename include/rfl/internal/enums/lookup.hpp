#ifndef RFL_INTERNAL_ENUMS_LOOKUP_HPP_
#define RFL_INTERNAL_ENUMS_LOOKUP_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace rfl::internal::enums {

inline constexpr std::size_t kLinearSearchThreshold = 8;

template <class Underlying>
using UnsignedUnderlying = std::make_unsigned_t<
    std::conditional_t<std::is_same_v<Underlying, bool>, unsigned char,
                       Underlying>>;

template <class Underlying>
struct NameEntry {
  std::string_view name;
  Underlying value;
};

template <class Underlying>
struct ValueEntry {
  Underlying value;
  std::string_view name;
};

template <class Underlying>
constexpr Underlying entry_value(const ValueEntry<Underlying>& _e) noexcept {
  return _e.value;
}

template <class Underlying>
constexpr std::string_view entry_name(
    const ValueEntry<Underlying>& _e) noexcept {
  return _e.name;
}

template <class EnumType, class StringViewLike>
constexpr std::underlying_type_t<EnumType> entry_value(
    const std::pair<EnumType, StringViewLike>& _e) noexcept {
  return static_cast<std::underlying_type_t<EnumType>>(_e.first);
}

template <class EnumType, class StringViewLike>
constexpr std::string_view entry_name(
    const std::pair<EnumType, StringViewLike>& _e) noexcept {
  return std::string_view(_e.second.data(), _e.second.size());
}

/// Length-first three-way comparison on string_view: compares sizes before
/// touching character data, and compares short equal-length strings inline to
/// avoid memcmp call overhead inside binary search loops.
constexpr int name_compare(const std::string_view _a,
                           const std::string_view _b) noexcept {
  const std::size_t n = _a.size();
  if (n != _b.size()) {
    return n < _b.size() ? -1 : 1;
  }
  if (n <= 8) {
    for (std::size_t i = 0; i < n; ++i) {
      const auto ca = static_cast<unsigned char>(_a[i]);
      const auto cb = static_cast<unsigned char>(_b[i]);
      if (ca != cb) {
        return ca < cb ? -1 : 1;
      }
    }
    return 0;
  }
  return _a.compare(_b);
}

constexpr bool name_less(const std::string_view _a,
                         const std::string_view _b) noexcept {
  return name_compare(_a, _b) < 0;
}

/// O(N log N) constexpr heapsort (avoids relying on C++20 constexpr std::sort
/// support in older libc++ releases).
template <class T, std::size_t _n, class Compare>
constexpr void heapsort(std::array<T, _n>& _arr, Compare _less) noexcept {
  auto sift_down = [&](std::size_t _root, const std::size_t _end) {
    while (true) {
      std::size_t child = _root * 2 + 1;
      if (child >= _end) {
        break;
      }
      if (child + 1 < _end && _less(_arr[child], _arr[child + 1])) {
        ++child;
      }
      if (_less(_arr[_root], _arr[child])) {
        const auto tmp = _arr[_root];
        _arr[_root] = _arr[child];
        _arr[child] = tmp;
        _root = child;
      } else {
        break;
      }
    }
  };

  for (std::size_t start = _n / 2; start > 0; --start) {
    sift_down(start - 1, _n);
  }
  for (std::size_t end = _n; end > 1; --end) {
    const auto tmp = _arr[0];
    _arr[0] = _arr[end - 1];
    _arr[end - 1] = tmp;
    sift_down(0, end - 1);
  }
}

template <class Underlying, class Entry, std::size_t _n>
constexpr bool is_contiguous_ascending(
    const std::array<Entry, _n>& _entries) noexcept {
  if constexpr (_n == 0) {
    return false;
  } else if constexpr (_n == 1) {
    return true;
  } else {
    using Unsigned = UnsignedUnderlying<Underlying>;
    for (std::size_t i = 0; i + 1 < _n; ++i) {
      const Underlying curr = entry_value(_entries[i]);
      const Underlying next = entry_value(_entries[i + 1]);
      if (!(curr < next)) {
        return false;
      }
      const auto diff = static_cast<Unsigned>(static_cast<Unsigned>(next) -
                                              static_cast<Unsigned>(curr));
      if (diff != static_cast<Unsigned>(1)) {
        return false;
      }
    }
    return true;
  }
}

template <class Underlying, class Entry, std::size_t _n>
constexpr bool is_contiguous_bitflag_ascending(
    const std::array<Entry, _n>& _entries) noexcept {
  if constexpr (std::is_same_v<Underlying, bool> || _n < 2) {
    return false;
  } else {
    using Unsigned = UnsignedUnderlying<Underlying>;
    constexpr std::size_t kBits =
        static_cast<std::size_t>(std::numeric_limits<Unsigned>::digits);
    const std::size_t start =
        (entry_value(_entries[0]) == static_cast<Underlying>(0)) ? 1 : 0;
    const std::size_t bit_count = _n - start;
    if (bit_count == 0 || bit_count > kBits) {
      return false;
    }
    for (std::size_t b = 0; b < bit_count; ++b) {
      const auto expected =
          static_cast<Unsigned>(static_cast<Unsigned>(1) << b);
      if (static_cast<Unsigned>(entry_value(_entries[start + b])) != expected) {
        return false;
      }
    }
    return true;
  }
}

template <class Underlying, class Entry, std::size_t _n>
constexpr bool is_sorted_by_value(
    const std::array<Entry, _n>& _entries) noexcept {
  if constexpr (_n <= 1) {
    return true;
  } else {
    for (std::size_t i = 0; i + 1 < _n; ++i) {
      if (entry_value(_entries[i + 1]) < entry_value(_entries[i])) {
        return false;
      }
    }
    return true;
  }
}

template <class Entry, std::size_t _n>
constexpr bool is_sorted_by_name(
    const std::array<Entry, _n>& _entries) noexcept {
  if constexpr (_n <= 1) {
    return true;
  } else {
    for (std::size_t i = 0; i + 1 < _n; ++i) {
      if (name_less(entry_name(_entries[i + 1]), entry_name(_entries[i]))) {
        return false;
      }
    }
    return true;
  }
}

template <class Underlying, class Entry, std::size_t _n>
constexpr std::array<NameEntry<Underlying>, _n> make_name_sorted_table(
    const std::array<Entry, _n>& _entries) noexcept {
  struct IndexedNameEntry {
    std::string_view name;
    Underlying value;
    std::size_t index;
  };
  std::array<IndexedNameEntry, _n> indexed{};
  for (std::size_t i = 0; i < _n; ++i) {
    indexed[i] = IndexedNameEntry{entry_name(_entries[i]),
                                  entry_value(_entries[i]), i};
  }
  heapsort(indexed, [](const IndexedNameEntry& _a,
                       const IndexedNameEntry& _b) noexcept {
    const int cmp = name_compare(_a.name, _b.name);
    if (cmp != 0) {
      return cmp < 0;
    }
    return _a.index < _b.index;
  });
  std::array<NameEntry<Underlying>, _n> sorted{};
  for (std::size_t i = 0; i < _n; ++i) {
    sorted[i] = NameEntry<Underlying>{indexed[i].name, indexed[i].value};
  }
  return sorted;
}

template <class Underlying, class Entry, std::size_t _n>
constexpr std::array<ValueEntry<Underlying>, _n> make_value_sorted_table(
    const std::array<Entry, _n>& _entries) noexcept {
  struct IndexedValueEntry {
    Underlying value;
    std::string_view name;
    std::size_t index;
  };
  std::array<IndexedValueEntry, _n> indexed{};
  for (std::size_t i = 0; i < _n; ++i) {
    indexed[i] = IndexedValueEntry{entry_value(_entries[i]),
                                   entry_name(_entries[i]), i};
  }
  heapsort(indexed, [](const IndexedValueEntry& _a,
                       const IndexedValueEntry& _b) noexcept {
    if (_a.value != _b.value) {
      return _a.value < _b.value;
    }
    return _a.index < _b.index;
  });
  std::array<ValueEntry<Underlying>, _n> sorted{};
  for (std::size_t i = 0; i < _n; ++i) {
    sorted[i] = ValueEntry<Underlying>{indexed[i].value, indexed[i].name};
  }
  return sorted;
}

template <class Underlying>
constexpr std::optional<Underlying> find_value_by_name_sorted(
    const std::span<const NameEntry<Underlying>> _table,
    const std::string_view _str) noexcept {
  if (_table.empty()) {
    return std::nullopt;
  }
  std::size_t base = 0;
  std::size_t len = _table.size();
  while (len > 1) {
    const std::size_t half = len >> 1;
    if (name_compare(_table[base + half - 1].name, _str) < 0) {
      base += half;
    }
    len -= half;
  }
  if (name_compare(_table[base].name, _str) == 0) {
    return _table[base].value;
  }
  return std::nullopt;
}

template <class Underlying>
constexpr std::string_view find_name_by_value_sorted(
    const std::span<const ValueEntry<Underlying>> _table,
    const Underlying _val) noexcept {
  if (_table.empty()) {
    return {};
  }
  std::size_t base = 0;
  std::size_t len = _table.size();
  while (len > 1) {
    const std::size_t half = len >> 1;
    base += (_table[base + half - 1].value < _val) ? half : 0;
    len -= half;
  }
  if (_table[base].value == _val) {
    return _table[base].name;
  }
  return {};
}

template <class Underlying, class Entry, std::size_t _n>
constexpr std::string_view find_name_by_value_contiguous(
    const std::array<Entry, _n>& _entries, const Underlying _val) noexcept {
  static_assert(_n > 0);
  using Unsigned = UnsignedUnderlying<Underlying>;
  using DiffType =
      std::conditional_t<(sizeof(Unsigned) > sizeof(std::size_t)), Unsigned,
                         std::size_t>;
  const auto min_val = entry_value(_entries[0]);
  const auto offset = static_cast<DiffType>(static_cast<Unsigned>(
      static_cast<Unsigned>(_val) - static_cast<Unsigned>(min_val)));
  if (offset < static_cast<DiffType>(_n)) {
    return entry_name(_entries[static_cast<std::size_t>(offset)]);
  }
  return {};
}

template <class Underlying, bool _has_zero, class Entry, std::size_t _n>
constexpr std::string_view find_name_by_value_bitflag(
    const std::array<Entry, _n>& _entries, const Underlying _val) noexcept {
  using Unsigned = UnsignedUnderlying<Underlying>;
  constexpr std::size_t start = _has_zero ? 1 : 0;
  constexpr std::size_t bit_count = _n - start;

  const auto uval = static_cast<Unsigned>(_val);
  if (uval == 0) {
    if constexpr (_has_zero) {
      return entry_name(_entries[0]);
    } else {
      return {};
    }
  }
  if (std::has_single_bit(uval)) {
    const auto bit = static_cast<std::size_t>(std::countr_zero(uval));
    if (bit < bit_count) {
      return entry_name(_entries[start + bit]);
    }
  }
  return {};
}

template <class Underlying, class EntriesProvider>
struct NameSortedTable {
  static constexpr auto table =
      make_name_sorted_table<Underlying>(EntriesProvider::get());
};

template <class Underlying, class EntriesProvider>
struct ValueSortedTable {
  static constexpr auto table =
      make_value_sorted_table<Underlying>(EntriesProvider::get());
};

template <class EnumType, class EntriesProvider>
constexpr std::optional<std::remove_cv_t<EnumType>> lookup_from_string(
    const std::string_view _str) noexcept {
  using E = std::remove_cv_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  constexpr std::size_t n =
      std::tuple_size_v<std::remove_cvref_t<decltype(EntriesProvider::get())>>;

  if constexpr (n == 0) {
    return std::nullopt;
  } else if constexpr (n <= kLinearSearchThreshold) {
    const auto& entries = EntriesProvider::get();
    for (std::size_t i = 0; i < n; ++i) {
      if (entry_name(entries[i]) == _str) {
        return static_cast<E>(entry_value(entries[i]));
      }
    }
    return std::nullopt;
  } else if constexpr (is_sorted_by_name(EntriesProvider::get())) {
    const auto& entries = EntriesProvider::get();
    std::size_t base = 0;
    std::size_t len = n;
    while (len > 1) {
      const std::size_t half = len >> 1;
      if (name_compare(entry_name(entries[base + half - 1]), _str) < 0) {
        base += half;
      }
      len -= half;
    }
    if (name_compare(entry_name(entries[base]), _str) == 0) {
      return static_cast<E>(entry_value(entries[base]));
    }
    return std::nullopt;
  } else {
    const auto found = find_value_by_name_sorted<Underlying>(
        std::span<const NameEntry<Underlying>>(
            NameSortedTable<Underlying, EntriesProvider>::table),
        _str);
    if (found) {
      return static_cast<E>(*found);
    }
    return std::nullopt;
  }
}

template <class EnumType, class EntriesProvider>
constexpr std::string_view lookup_name(const EnumType _val) noexcept {
  using E = std::remove_cv_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  constexpr std::size_t n =
      std::tuple_size_v<std::remove_cvref_t<decltype(EntriesProvider::get())>>;

  if constexpr (n == 0) {
    return {};
  } else {
    const auto raw = static_cast<Underlying>(_val);
    if constexpr (is_contiguous_ascending<Underlying>(EntriesProvider::get())) {
      return find_name_by_value_contiguous<Underlying>(EntriesProvider::get(),
                                                       raw);
    } else if constexpr (is_contiguous_bitflag_ascending<Underlying>(
                             EntriesProvider::get())) {
      constexpr bool has_zero =
          (entry_value(EntriesProvider::get()[0]) == static_cast<Underlying>(0));
      return find_name_by_value_bitflag<Underlying, has_zero>(
          EntriesProvider::get(), raw);
    } else if constexpr (n <= kLinearSearchThreshold) {
      const auto& entries = EntriesProvider::get();
      for (std::size_t i = 0; i < n; ++i) {
        if (entry_value(entries[i]) == raw) {
          return entry_name(entries[i]);
        }
      }
      return {};
    } else if constexpr (is_sorted_by_value<Underlying>(
                             EntriesProvider::get())) {
      const auto& entries = EntriesProvider::get();
      std::size_t base = 0;
      std::size_t len = n;
      while (len > 1) {
        const std::size_t half = len >> 1;
        base += (entry_value(entries[base + half - 1]) < raw) ? half : 0;
        len -= half;
      }
      if (entry_value(entries[base]) == raw) {
        return entry_name(entries[base]);
      }
      return {};
    } else {
      using SortedTable = ValueSortedTable<Underlying, EntriesProvider>;
      if constexpr (is_contiguous_ascending<Underlying>(SortedTable::table)) {
        return find_name_by_value_contiguous<Underlying>(SortedTable::table,
                                                         raw);
      } else {
        return find_name_by_value_sorted<Underlying>(
            std::span<const ValueEntry<Underlying>>(SortedTable::table), raw);
      }
    }
  }
}

template <class EnumType, class EntriesProvider>
std::string lookup_to_string(const EnumType _val) {
  const auto name = lookup_name<EnumType, EntriesProvider>(_val);
  return name.empty()
             ? std::to_string(
                   static_cast<std::underlying_type_t<EnumType>>(_val))
             : std::string(name);
}

}  // namespace rfl::internal::enums

#endif

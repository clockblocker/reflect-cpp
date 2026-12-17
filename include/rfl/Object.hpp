#ifndef RFL_OBJECT_HPP_
#define RFL_OBJECT_HPP_

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/exceptions.hpp"

namespace rfl {

/// Used to embed additional fields for which the names cannot be known in
/// advance and can therefore not be encoded in the struct.
/// This is an ordered associative container that preserves insertion order,
/// unlike std::map. Useful for JSON objects with unknown or dynamic keys.
///
/// For objects with >= 9 entries, a lazy thread-safe open-addressing hash
/// index is built on first lookup (zero allocation / zero overhead during
/// pure deserialization/serialization).
/// @tparam T The value type stored in the object
template <class T>
class Object {
 public:
  using DataType = std::vector<std::pair<std::string, T>>;
  using Type = T;

  /// We want this to behave as similarly to C++ standard containers as
  /// possible.
  using key_type = std::string;
  using mapped_type = T;
  using value_type = std::pair<std::string, T>;
  using size_type = typename DataType::size_type;
  using difference_type = typename DataType::difference_type;
  using reference = value_type&;
  using const_reference = const value_type&;
  using pointer = typename DataType::pointer;
  using const_pointer = typename DataType::const_pointer;
  using iterator = typename DataType::iterator;
  using const_iterator = typename DataType::const_iterator;
  using reverse_iterator = typename DataType::reverse_iterator;
  using const_reverse_iterator = typename DataType::const_reverse_iterator;

  /// Default constructor - creates an empty object.
  Object() noexcept : data_(), index_(nullptr) {}

  /// Copy constructor (does not eagerly copy the lazy lookup index).
  /// @param _f The object to copy from
  Object(const Object<T>& _f) : data_(_f.data_), index_(nullptr) {}

  /// Move constructor.
  /// @param _f The object to move from
  Object(Object<T>&& _f) noexcept
      : data_(std::move(_f.data_)), index_(steal_index(_f)) {}

  /// Destructor.
  ~Object() {
    if (HashIndex* idx = index_.load(std::memory_order_relaxed);
        is_live_index(idx)) [[unlikely]] {
      free_index(idx);
    }
  }

  /// Iterator to the beginning.
  /// @return Iterator to the first element
  auto begin() {
    disable_index();
    return data_.begin();
  }

  /// Iterator to the beginning (const version).
  /// @return Const iterator to the first element
  auto begin() const { return data_.begin(); }

  /// Const iterator to the beginning.
  /// @return Const iterator to the first element
  auto cbegin() const { return data_.cbegin(); }

  /// Iterator to the end.
  /// @return Iterator past the last element
  auto end() {
    disable_index();
    return data_.end();
  }

  /// Iterator to the end (const version).
  /// @return Const iterator past the last element
  auto end() const { return data_.end(); }

  /// Const iterator to the end.
  /// @return Const iterator past the last element
  auto cend() const { return data_.cend(); }

  /// Reverse iterator to the beginning (points to last element).
  /// @return Reverse iterator to the last element
  auto rbegin() {
    disable_index();
    return data_.rbegin();
  }

  /// Reverse iterator to the beginning (const version).
  /// @return Const reverse iterator to the last element
  auto rbegin() const { return data_.rbegin(); }

  /// Const reverse iterator to the beginning.
  /// @return Const reverse iterator to the last element
  auto crbegin() const { return data_.crbegin(); }

  /// Reverse iterator to the end (points before first element).
  /// @return Reverse iterator before the first element
  auto rend() {
    disable_index();
    return data_.rend();
  }

  /// Reverse iterator to the end (const version).
  /// @return Const reverse iterator before the first element
  auto rend() const { return data_.rend(); }

  /// Const reverse iterator to the end.
  /// @return Const reverse iterator before the first element
  auto crend() const { return data_.crend(); }

  /// Copy assignment operator.
  /// @param _f The object to copy from
  /// @return Reference to this object
  Object<T>& operator=(const Object<T>& _f) {
    if (this != &_f) {
      data_ = _f.data_;
      invalidate_index();
    }
    return *this;
  }

  /// Move assignment operator.
  /// @param _f The object to move from
  /// @return Reference to this object
  Object<T>& operator=(Object<T>&& _f) noexcept {
    if (this != &_f) {
      invalidate_index();
      data_ = std::move(_f.data_);
      index_.store(steal_index(_f), std::memory_order_relaxed);
    }
    return *this;
  }

  /// Whether the object is empty.
  /// @return true if the object contains no elements
  auto empty() const { return data_.size() == 0; }

  /// The number of elements currently inside the object.
  /// @return The number of key-value pairs
  auto size() const { return data_.size(); }

  /// Counts occurrences of a key (0 or 1 since keys should be unique).
  /// @param key The key to count
  /// @return The number of elements with the specified key (typically 0 or 1)
  std::size_t count(const key_type& key) const {
    return count_sv(std::string_view(key));
  }

  /// Counts occurrences of a key without allocating a std::string.
  template <class K>
    requires(!std::same_as<std::remove_cvref_t<K>, key_type> &&
             std::convertible_to<const K&, std::string_view>)
  std::size_t count(const K& key) const {
    return count_sv(std::string_view(key));
  }

  /// The maximum possible size of the object.
  /// @return The maximum number of elements that can be stored
  auto max_size() const { return data_.max_size(); }

  /// Reserves storage for at least the specified number of elements.
  /// @param _n The minimum number of elements to allocate storage for
  void reserve(const std::size_t _n) { data_.reserve(_n); }

  /// Inserts new elements at the end (variadic copy version).
  /// @tparam Args Types of the values to insert
  /// @param _values The key-value pairs to insert
  template <class... Args>
  void insert(const Args&... _values) {
    const std::size_t old_size = data_.size();
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      (data_.push_back(_values), ...);
#if RFL_HAS_EXCEPTIONS
    } catch (...) {
      drop_live_index();
      throw;
    }
#endif
    on_appended(old_size);
  }

  /// Inserts new elements at the end (variadic move version).
  /// @tparam Args Types of the values to insert
  /// @param _values The key-value pairs to insert (will be moved)
  template <class... Args>
  void insert(Args&&... _values) {
    const std::size_t old_size = data_.size();
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      (data_.emplace_back(std::move(_values)), ...);
#if RFL_HAS_EXCEPTIONS
    } catch (...) {
      drop_live_index();
      throw;
    }
#endif
    on_appended(old_size);
  }

  /// Replaces all entries by moving from `[first, last)` in one exact reserve
  /// without per-element index maintenance.
  template <class RandomAccessIt>
  void assign_moved(RandomAccessIt _first, RandomAccessIt _last) {
    invalidate_index();
    data_.clear();
    const auto n = static_cast<std::size_t>(_last - _first);
    if (n > 0) {
      data_.reserve(n);
      for (auto it = _first; it != _last; ++it) {
        data_.emplace_back(std::move(*it));
      }
    }
  }

  /// Inserts a new key-value pair at the end (copy version).
  /// @param _k The key
  /// @param _v The value to associate with the key
  void insert(const std::string& _k, const T& _v) {
    const std::size_t old_size = data_.size();
    data_.emplace_back(_k, _v);
    on_appended(old_size);
  }

  /// Inserts a new key-value pair at the end (value move version).
  /// @param _k The key
  /// @param _v The value to associate with the key (will be moved)
  void insert(const std::string& _k, T&& _v) {
    const std::size_t old_size = data_.size();
    data_.emplace_back(_k, std::move(_v));
    on_appended(old_size);
  }

  /// Inserts a new key-value pair at the end (both move version).
  /// @param _k The key (will be moved)
  /// @param _v The value to associate with the key (will be moved)
  void insert(std::string&& _k, T&& _v) {
    const std::size_t old_size = data_.size();
    data_.emplace_back(std::move(_k), std::move(_v));
    on_appended(old_size);
  }

  /// Inserts a new key-value pair at the end (string_view key, copy value).
  /// @param _k The key as a string_view
  /// @param _v The value to associate with the key
  void insert(const std::string_view& _k, const T& _v) {
    const std::size_t old_size = data_.size();
    data_.emplace_back(_k, _v);
    on_appended(old_size);
  }

  /// Inserts a new key-value pair at the end (string_view key, move value).
  /// @param _k The key as a string_view
  /// @param _v The value to associate with the key (will be moved)
  void insert(const std::string_view& _k, T&& _v) {
    const std::size_t old_size = data_.size();
    data_.emplace_back(_k, std::move(_v));
    on_appended(old_size);
  }

  /// Alias for insert that primarily exists for compatibility with standard
  /// containers. Emplaces elements in-place at the end (move version).
  /// @tparam Args Types of the arguments to forward
  /// @param _args The arguments to forward to insert
  template <class... Args>
  void emplace(Args&&... _args) {
    insert(std::forward<Args>(_args)...);
  }

  /// Alias for insert that primarily exists for compatibility with standard
  /// containers. Emplaces elements in-place at the end (copy version).
  /// @tparam Args Types of the arguments to forward
  /// @param _args The arguments to forward to insert
  template <class... Args>
  void emplace(const Args&... _args) {
    insert(_args...);
  }

  /// Inserts several new elements at the end from an iterator range.
  /// @tparam InputIt Iterator type
  /// @param _first Iterator to the first element to insert
  /// @param _last Iterator past the last element to insert
  template <class InputIt>
  void insert_range(InputIt _first, InputIt _last) {
    for (auto it = _first; it != _last; ++it) {
      insert(*it);
    }
  }

  /// Inserts several new elements at the end from a range.
  /// @tparam RangeType Type of the range
  /// @param _range The range of elements to insert
  template <class RangeType>
  void insert_range(RangeType _range) {
    for (const auto& val : _range) {
      insert(val);
    }
  }

  /// Returns the element signified by the key or creates a new one.
  /// If the key doesn't exist, inserts a default-constructed value.
  /// @param _key The key to look up or create
  /// @return Reference to the value associated with the key
  T& operator[](const std::string& _key) {
    return subscript_sv(std::string_view(_key));
  }

  /// Returns the element signified by the key or creates a new one (move
  /// version). If the key doesn't exist, inserts a default-constructed value.
  /// @param _key The key to look up or create (will be moved)
  /// @return Reference to the value associated with the key
  T& operator[](std::string&& _key) {
    const auto i = find(std::string_view(_key));
    if (i != size()) {
      return data_[i].second;
    }
    const std::size_t old_size = data_.size();
    data_.emplace_back(std::move(_key), T());
    on_appended(old_size);
    return data_.back().second;
  }

  /// Returns the element signified by the key or creates a new one.
  /// Avoids allocating a std::string when the key already exists.
  /// @param _key The key to look up or create
  /// @return Reference to the value associated with the key
  template <class K>
    requires(!std::same_as<std::remove_cvref_t<K>, std::string> &&
             std::convertible_to<const K&, std::string_view>)
  T& operator[](const K& _key) {
    return subscript_sv(std::string_view(_key));
  }

  /// Deletes all elements from the object.
  void clear() {
    data_.clear();
    invalidate_index();
  }

  /// Returns the element signified by the key or throws an exception.
  /// @param _key The key to look up
  /// @return Reference to the value associated with the key
  /// @throws std::runtime_error if the key is not found
  T& at(const std::string& _key) { return at_sv(std::string_view(_key)); }

  /// Returns the element signified by the key or throws an exception.
  template <class K>
    requires(!std::same_as<std::remove_cvref_t<K>, std::string> &&
             std::convertible_to<const K&, std::string_view>)
  T& at(const K& _key) {
    return at_sv(std::string_view(_key));
  }

  /// Returns the element signified by the key or throws an exception (const
  /// version).
  /// @param _key The key to look up
  /// @return Const reference to the value associated with the key
  /// @throws std::runtime_error if the key is not found
  const T& at(const std::string& _key) const {
    return at_sv(std::string_view(_key));
  }

  /// Returns the element signified by the key or throws an exception (const
  /// version).
  template <class K>
    requires(!std::same_as<std::remove_cvref_t<K>, std::string> &&
             std::convertible_to<const K&, std::string_view>)
  const T& at(const K& _key) const {
    return at_sv(std::string_view(_key));
  }

  /// Returns a non-owning pointer to the value associated with `_key`, or
  /// `nullptr` if not found (zero-copy lookup helper).
  const T* find_ptr(const std::string_view _key) const noexcept {
    const auto i = find(_key);
    return i != data_.size() ? &data_[i].second : nullptr;
  }

  /// Returns a reference to the value of the most recently appended entry
  /// without exposing its key (preserving the lazy lookup index).
  T& back_value() noexcept { return data_.back().second; }
  const T& back_value() const noexcept { return data_.back().second; }

  /// Returns a result wrapping the element signified by the key.
  /// This is a non-throwing alternative to at().
  /// @param _key The key to look up
  /// @return Result containing the value if found, or an error if not found
  Result<T> get(const std::string& _key) const noexcept {
    return get_sv(std::string_view(_key));
  }

  /// Returns a result wrapping the element signified by the key.
  template <class K>
    requires(!std::same_as<std::remove_cvref_t<K>, std::string> &&
             std::convertible_to<const K&, std::string_view>)
  Result<T> get(const K& _key) const noexcept {
    return get_sv(std::string_view(_key));
  }

  /// Equality comparison. Two objects are equal if they contain the same
  /// key-value pairs in the same order. Note that the comparison is positional
  /// rather than set-based, because rfl::Object preserves insertion order and
  /// may contain duplicate keys.
  /// @param _lhs The left-hand side object
  /// @param _rhs The right-hand side object
  /// @return true if both objects contain the same key-value pairs in the same
  /// order
  friend bool operator==(const Object<T>& _lhs, const Object<T>& _rhs) {
    return _lhs.data_ == _rhs.data_;
  }

 private:
  struct Bucket {
    std::uint32_t idx;
    std::uint32_t hash;
  };

  /// Single-allocation flat hash index: header immediately followed by `cap`
  /// open-addressing `Bucket` entries (1 heap alloc, 1 pointer chase).
  struct alignas(8) HashIndex {
    static constexpr std::uint32_t kEmpty = ~std::uint32_t{0};
    std::uint32_t mask;
    std::uint32_t cap;
    bool has_duplicates;
    Bucket* buckets() noexcept { return reinterpret_cast<Bucket*>(this + 1); }
    const Bucket* buckets() const noexcept {
      return reinterpret_cast<const Bucket*>(this + 1);
    }
  };

  static constexpr std::size_t kIndexThreshold = 9;

  static HashIndex* alloc_index(const std::size_t _cap) {
    const std::size_t bytes = sizeof(HashIndex) + _cap * sizeof(Bucket);
    auto* mem = static_cast<HashIndex*>(::operator new(bytes));
    mem->mask = static_cast<std::uint32_t>(_cap - 1);
    mem->cap = static_cast<std::uint32_t>(_cap);
    mem->has_duplicates = false;
    std::memset(mem->buckets(), 0xFF, _cap * sizeof(Bucket));
    return mem;
  }

  static void free_index(HashIndex* _idx) noexcept { ::operator delete(_idx); }

  static std::uint64_t hash_sv(const std::string_view _sv) noexcept {
    const char* p = _sv.data();
    std::size_t n = _sv.size();
    constexpr std::uint64_t kP1 = 0x9E3779B97F4A7C15ULL;
    constexpr std::uint64_t kP2 = 0xBF58476D1CE4E5B9ULL;
    constexpr std::uint64_t kP3 = 0x94D049BB133111EBULL;
    std::uint64_t h1 = kP1 ^ (static_cast<std::uint64_t>(n) * kP2);
    if (n >= 16) {
      std::uint64_t h2 = kP3 ^ static_cast<std::uint64_t>(n);
      while (n >= 16) {
        std::uint64_t w0, w1;
        std::memcpy(&w0, p, 8);
        std::memcpy(&w1, p + 8, 8);
        h1 = (h1 ^ w0) * kP2;
        h2 = (h2 ^ w1) * kP3;
        p += 16;
        n -= 16;
      }
      h1 ^= (h2 ^ (h2 >> 31));
    }
    if (n >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8);
      h1 = (h1 ^ w) * kP3;
      p += 8;
      n -= 8;
    }
    if (n >= 4) {
      std::uint32_t w4;
      std::memcpy(&w4, p, 4);
      h1 = (h1 ^ w4) * kP3;
      p += 4;
      n -= 4;
    }
    if (n > 0) {
      std::uint64_t tail = 0;
      if (n >= 2) {
        std::uint16_t w2;
        std::memcpy(&w2, p, 2);
        tail = w2;
        p += 2;
        n -= 2;
      }
      if (n == 1) {
        tail = (tail << 8) | static_cast<unsigned char>(*p);
      }
      h1 = (h1 ^ tail) * kP3;
    }
    h1 ^= h1 >> 30;
    h1 *= kP2;
    h1 ^= h1 >> 27;
    return h1;
  }

  static HashIndex* index_disabled_sentinel() noexcept {
    return reinterpret_cast<HashIndex*>(static_cast<std::uintptr_t>(1));
  }

  static bool is_live_index(const HashIndex* _idx) noexcept {
    return _idx != nullptr && _idx != index_disabled_sentinel();
  }

  static HashIndex* steal_index(Object<T>& _other) noexcept {
    HashIndex* idx = _other.index_.load(std::memory_order_relaxed);
    if (idx) [[unlikely]] {
      _other.index_.store(nullptr, std::memory_order_relaxed);
    }
    return idx;
  }

  void disable_index() noexcept {
    HashIndex* idx = index_.load(std::memory_order_relaxed);
    if (idx != index_disabled_sentinel()) {
      index_.store(index_disabled_sentinel(), std::memory_order_relaxed);
      if (idx) {
        free_index(idx);
      }
    }
  }

  void drop_live_index() noexcept {
    HashIndex* idx = index_.load(std::memory_order_relaxed);
    if (is_live_index(idx)) [[unlikely]] {
      index_.store(nullptr, std::memory_order_relaxed);
      free_index(idx);
    }
  }

  void invalidate_index() noexcept {
    HashIndex* idx = index_.load(std::memory_order_relaxed);
    if (idx) [[unlikely]] {
      index_.store(nullptr, std::memory_order_relaxed);
      if (idx != index_disabled_sentinel()) {
        free_index(idx);
      }
    }
  }

  void insert_index_entry(HashIndex& _idx,
                          const std::size_t _pos) const noexcept {
    const std::size_t mask = _idx.mask;
    Bucket* const buckets = _idx.buckets();
    const std::uint64_t h = hash_sv(data_[_pos].first);
    const std::uint32_t h32 = static_cast<std::uint32_t>(h >> 32);
    std::size_t slot = static_cast<std::size_t>(h) & mask;
    while (true) {
      Bucket& b = buckets[slot];
      if (b.idx == HashIndex::kEmpty) {
        b.idx = static_cast<std::uint32_t>(_pos);
        b.hash = h32;
        return;
      }
      if (b.hash == h32 && data_[b.idx].first == data_[_pos].first) {
        // Keep the first occurrence for duplicate keys.
        _idx.has_duplicates = true;
        return;
      }
      slot = (slot + 1) & mask;
    }
  }

  HashIndex* build_fresh_index(const std::size_t _min_entries) const noexcept {
    if (_min_entries >= HashIndex::kEmpty) [[unlikely]] {
      return nullptr;
    }
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      std::size_t cap = 16;
      while (cap < _min_entries * 2) {
        cap <<= 1U;
      }
      HashIndex* fresh = alloc_index(cap);
      for (std::size_t i = 0; i < data_.size(); ++i) {
        insert_index_entry(*fresh, i);
      }
      return fresh;
#if RFL_HAS_EXCEPTIONS
    } catch (...) {
      return nullptr;
    }
#endif
  }

  /// Maintains an already-built lazy index on append. When no lookup has ever
  /// occurred (`index_ == nullptr`), this is a single relaxed pointer load and
  /// zero-cost fast return.
  void on_appended(const std::size_t _old_size) noexcept {
    HashIndex* idx = index_.load(std::memory_order_relaxed);
    if (!is_live_index(idx)) [[likely]] {
      return;
    }
    if (data_.size() * 2 >= idx->cap || data_.size() >= HashIndex::kEmpty) {
      HashIndex* fresh = build_fresh_index(data_.size());
      index_.store(fresh, std::memory_order_relaxed);
      free_index(idx);
      return;
    }
    for (std::size_t i = _old_size; i < data_.size(); ++i) {
      insert_index_entry(*idx, i);
    }
  }

  HashIndex* get_or_build_index(const std::size_t _n) const noexcept {
    HashIndex* idx = index_.load(std::memory_order_acquire);
    if (idx) [[likely]] {
      return idx == index_disabled_sentinel() ? nullptr : idx;
    }
    HashIndex* fresh = build_fresh_index(_n);
    if (!fresh) {
      return nullptr;
    }
    HashIndex* expected = nullptr;
    if (index_.compare_exchange_strong(expected, fresh,
                                       std::memory_order_release,
                                       std::memory_order_acquire)) {
      return fresh;
    }
    free_index(fresh);
    return expected == index_disabled_sentinel() ? nullptr : expected;
  }

  std::size_t find_in_index(const HashIndex* _idx, const std::string_view _key,
                            const std::size_t _n) const noexcept {
    const std::size_t mask = _idx->mask;
    const Bucket* const buckets = _idx->buckets();
    const std::uint64_t h = hash_sv(_key);
    const std::uint32_t h32 = static_cast<std::uint32_t>(h >> 32);
    std::size_t slot = static_cast<std::size_t>(h) & mask;
    while (true) {
      const Bucket b = buckets[slot];
      if (b.idx == HashIndex::kEmpty) {
        return _n;
      }
      if (b.hash == h32 && data_[b.idx].first == _key) [[likely]] {
        return b.idx;
      }
      slot = (slot + 1) & mask;
    }
  }

  std::size_t count_sv(const std::string_view _key) const noexcept {
    const std::size_t sz = data_.size();
    if (sz >= kIndexThreshold) {
      if (const HashIndex* idx = get_or_build_index(sz)) [[likely]] {
        const std::size_t pos = find_in_index(idx, _key, sz);
        if (pos == sz) {
          return 0U;
        }
        if (!idx->has_duplicates) [[likely]] {
          return 1U;
        }
      }
    }
    std::size_t n = 0;
    for (const auto& p : data_) {
      if (p.first == _key) {
        ++n;
      }
    }
    return n;
  }

  T& subscript_sv(const std::string_view _key) {
    const auto i = find(_key);
    if (i != size()) {
      return data_[i].second;
    }
    const std::size_t old_size = data_.size();
    data_.emplace_back(std::string(_key), T());
    on_appended(old_size);
    return data_.back().second;
  }

  T& at_sv(const std::string_view _key) {
    const auto i = find(_key);
    if (i == size()) {
      RFL_THROW_OR_ABORT(std::runtime_error("Key named '" + std::string(_key) +
                                            "' not found."));
    }
    return data_[i].second;
  }

  const T& at_sv(const std::string_view _key) const {
    const auto i = find(_key);
    if (i == size()) {
      RFL_THROW_OR_ABORT(std::runtime_error("Key named '" + std::string(_key) +
                                            "' not found."));
    }
    return data_[i].second;
  }

  Result<T> get_sv(const std::string_view _key) const noexcept {
    const auto i = find(_key);
    if (i == size()) {
      return Unexpected<Error>(Error::make_lazy_key_not_found(_key));
    }
    return data_[i].second;
  }

  /// Finds the index of a key in the data vector.
  /// Thread-safe for concurrent const reads: uses linear scan for small objects
  /// (< kIndexThreshold) and lazily builds a lock-free published
  /// open-addressing hash index on first lookup for objects with >=
  /// kIndexThreshold keys.
  /// @param _key The key to find
  /// @return The index of the key, or size() if not found
  std::size_t find(const std::string_view _key) const noexcept {
    const std::size_t n = data_.size();
    if (n < kIndexThreshold) {
      for (std::size_t i = 0; i < n; ++i) {
        if (data_[i].first == _key) {
          return i;
        }
      }
      return n;
    }
    if (const HashIndex* idx = get_or_build_index(n)) [[likely]] {
      return find_in_index(idx, _key, n);
    }
    for (std::size_t i = 0; i < n; ++i) {
      if (data_[i].first == _key) {
        return i;
      }
    }
    return n;
  }

 private:
  /// The underlying data storage - vector of key-value pairs
  DataType data_;

  /// Lazily built, lock-free published open-addressing hash index for N >= 9.
  mutable std::atomic<HashIndex*> index_;
};

}  // namespace rfl

#endif

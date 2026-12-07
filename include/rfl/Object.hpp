#ifndef RFL_OBJECT_HPP_
#define RFL_OBJECT_HPP_

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"

namespace rfl {

/// Used to embed additional fields for which the names cannot be known in
/// advance and can therefore not be encoded in the struct.
/// This is an ordered associative container that preserves insertion order,
/// unlike std::map. Useful for JSON objects with unknown or dynamic keys.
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
  Object() : data_(), index_() {}

  /// Copy constructor.
  /// @param _f The object to copy from
  Object(const Object<T>& _f)
      : data_(_f.data_),
        index_(_f.index_ ? std::make_unique<HashIndex>(*_f.index_) : nullptr) {}

  /// Move constructor.
  /// @param _f The object to move from
  Object(Object<T>&& _f) noexcept = default;

  /// Destructor.
  ~Object() = default;

  /// Iterator to the beginning.
  /// @return Iterator to the first element
  auto begin() { return data_.begin(); }

  /// Iterator to the beginning (const version).
  /// @return Const iterator to the first element
  auto begin() const { return data_.begin(); }

  /// Const iterator to the beginning.
  /// @return Const iterator to the first element
  auto cbegin() const { return data_.cbegin(); }

  /// Iterator to the end.
  /// @return Iterator past the last element
  auto end() { return data_.end(); }

  /// Iterator to the end (const version).
  /// @return Const iterator past the last element
  auto end() const { return data_.end(); }

  /// Const iterator to the end.
  /// @return Const iterator past the last element
  auto cend() const { return data_.cend(); }

  /// Reverse iterator to the beginning (points to last element).
  /// @return Reverse iterator to the last element
  auto rbegin() { return data_.rbegin(); }

  /// Reverse iterator to the beginning (const version).
  /// @return Const reverse iterator to the last element
  auto rbegin() const { return data_.rbegin(); }

  /// Const reverse iterator to the beginning.
  /// @return Const reverse iterator to the last element
  auto crbegin() const { return data_.crbegin(); }

  /// Reverse iterator to the end (points before first element).
  /// @return Reverse iterator before the first element
  auto rend() { return data_.rend(); }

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
      index_ = _f.index_ ? std::make_unique<HashIndex>(*_f.index_) : nullptr;
    }
    return *this;
  }

  /// Move assignment operator.
  /// @param _f The object to move from
  /// @return Reference to this object
  Object<T>& operator=(Object<T>&& _f) noexcept = default;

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
    (data_.push_back(_values), ...);
    on_appended(old_size);
  }

  /// Inserts new elements at the end (variadic move version).
  /// @tparam Args Types of the values to insert
  /// @param _values The key-value pairs to insert (will be moved)
  template <class... Args>
  void insert(Args&&... _values) {
    const std::size_t old_size = data_.size();
    (data_.emplace_back(std::move(_values)), ...);
    on_appended(old_size);
  }

  /// Inserts a new key-value pair at the end (copy version).
  /// @param _k The key
  /// @param _v The value to associate with the key
  void insert(const std::string& _k, const T& _v) {
    insert(std::make_pair(_k, _v));
  }

  /// Inserts a new key-value pair at the end (value move version).
  /// @param _k The key
  /// @param _v The value to associate with the key (will be moved)
  void insert(const std::string& _k, T&& _v) {
    insert(std::make_pair(_k, std::move(_v)));
  }

  /// Inserts a new key-value pair at the end (both move version).
  /// @param _k The key (will be moved)
  /// @param _v The value to associate with the key (will be moved)
  void insert(std::string&& _k, T&& _v) {
    insert(std::make_pair(std::move(_k), std::move(_v)));
  }

  /// Inserts a new key-value pair at the end (string_view key, copy value).
  /// @param _k The key as a string_view
  /// @param _v The value to associate with the key
  void insert(const std::string_view& _k, const T& _v) {
    insert(std::make_pair(std::string(_k), _v));
  }

  /// Inserts a new key-value pair at the end (string_view key, move value).
  /// @param _k The key as a string_view
  /// @param _v The value to associate with the key (will be moved)
  void insert(const std::string_view& _k, T&& _v) {
    insert(std::make_pair(std::string(_k), std::move(_v)));
  }

  /// Alias for insert that primarily exists for compatibility with standard containers.
  /// Emplaces elements in-place at the end (move version).
  /// @tparam Args Types of the arguments to forward
  /// @param _args The arguments to forward to insert
  template <class... Args>
  void emplace(Args&&... _args) {
    insert(std::forward<Args>(_args)...);
  }

  /// Alias for insert that primarily exists for compatibility with standard containers.
  /// Emplaces elements in-place at the end (copy version).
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

  /// Returns the element signified by the key or creates a new one (move version).
  /// If the key doesn't exist, inserts a default-constructed value.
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
    index_.reset();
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

  /// Returns the element signified by the key or throws an exception (const version).
  /// @param _key The key to look up
  /// @return Const reference to the value associated with the key
  /// @throws std::runtime_error if the key is not found
  const T& at(const std::string& _key) const {
    return at_sv(std::string_view(_key));
  }

  /// Returns the element signified by the key or throws an exception (const version).
  template <class K>
    requires(!std::same_as<std::remove_cvref_t<K>, std::string> &&
             std::convertible_to<const K&, std::string_view>)
  const T& at(const K& _key) const {
    return at_sv(std::string_view(_key));
  }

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
  std::size_t count_sv(const std::string_view _key) const {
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
      throw std::runtime_error("Key named '" + std::string(_key) +
                               "' not found.");
    }
    return data_[i].second;
  }

  const T& at_sv(const std::string_view _key) const {
    const auto i = find(_key);
    if (i == size()) {
      throw std::runtime_error("Key named '" + std::string(_key) +
                               "' not found.");
    }
    return data_[i].second;
  }

  Result<T> get_sv(const std::string_view _key) const noexcept {
    const auto i = find(_key);
    if (i == size()) {
      return error("Key named '" + std::string(_key) + "' not found.");
    }
    return data_[i].second;
  }

  struct HashIndex {
    static constexpr std::size_t kEmpty = ~std::size_t{0};
    std::vector<std::size_t> buckets;
  };

  static constexpr std::size_t kIndexThreshold = 32;

  static std::size_t hash_sv(const std::string_view _sv) noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    for (const char c : _sv) {
      h ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
      h *= 1099511628211ULL;
    }
    return static_cast<std::size_t>(h);
  }

  void insert_index_entry(HashIndex& _idx, const std::size_t _pos) const {
    const std::size_t mask = _idx.buckets.size() - 1;
    std::size_t slot = hash_sv(data_[_pos].first) & mask;
    while (true) {
      const std::size_t existing = _idx.buckets[slot];
      if (existing == HashIndex::kEmpty) {
        _idx.buckets[slot] = _pos;
        return;
      }
      if (data_[existing].first == data_[_pos].first) {
        // Keep the first occurrence for duplicate keys.
        return;
      }
      slot = (slot + 1) & mask;
    }
  }

  void rebuild_index(const std::size_t _min_entries) {
    std::size_t cap = 32;
    while (cap < _min_entries * 2) {
      cap <<= 1U;
    }
    if (!index_) {
      index_ = std::make_unique<HashIndex>();
    }
    index_->buckets.assign(cap, HashIndex::kEmpty);
    for (std::size_t i = 0; i < data_.size(); ++i) {
      insert_index_entry(*index_, i);
    }
  }

  void on_appended(const std::size_t _old_size) {
    if (data_.size() < kIndexThreshold) {
      return;
    }
    if (!index_ || data_.size() * 2 >= index_->buckets.size()) {
      rebuild_index(data_.size());
      return;
    }
    for (std::size_t i = _old_size; i < data_.size(); ++i) {
      insert_index_entry(*index_, i);
    }
  }

  /// Finds the index of a key in the data vector.
  /// Pure read-only const method (thread-safe for concurrent const reads):
  /// uses linear scan for small objects (< kIndexThreshold) and an eagerly
  /// maintained open-addressing hash index for objects with >= 32 keys.
  /// NOTE: Mutating `it->first` directly via `begin()`/`end()` bypasses
  /// mutators and can desynchronize the index (pre-1.0 API discussion item).
  /// @param _key The key to find
  /// @return The index of the key, or size() if not found
  std::size_t find(const std::string_view _key) const {
    const std::size_t n = data_.size();
    if (!index_) {
      for (std::size_t i = 0; i < n; ++i) {
        if (data_[i].first == _key) {
          return i;
        }
      }
      return n;
    }
    const std::size_t mask = index_->buckets.size() - 1;
    std::size_t slot = hash_sv(_key) & mask;
    while (true) {
      const std::size_t existing = index_->buckets[slot];
      if (existing == HashIndex::kEmpty) {
        return n;
      }
      if (data_[existing].first == _key) {
        return existing;
      }
      slot = (slot + 1) & mask;
    }
  }

 private:
  /// The underlying data storage - vector of key-value pairs
  DataType data_;

  /// Eagerly maintained open-addressing hash index built once size() >= 32.
  /// Non-mutable so concurrent const reads are 100% data-race-free.
  /// NOTE: Replaces `mutable std::size_t i_` (changes binary layout/ownership
  /// inside RFL_API Generic, hence staged on the Discussion Queue).
  std::unique_ptr<HashIndex> index_;
};

}  // namespace rfl

#endif

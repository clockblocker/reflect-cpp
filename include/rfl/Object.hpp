#ifndef RFL_OBJECT_HPP_
#define RFL_OBJECT_HPP_

#include <concepts>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"

namespace rfl {

namespace internal {

template <class T>
inline constexpr bool object_key_convertible_to_string_v =
    std::is_convertible_v<T, const std::string&> ||
    std::is_convertible_v<T, std::string&&> ||
    std::is_convertible_v<T, std::string>;

template <class K>
concept TransparentObjectKey =
    std::convertible_to<const K&, std::string_view> &&
    !std::same_as<std::remove_cvref_t<K>, std::string> &&
    (std::same_as<std::remove_cvref_t<K>, std::string_view> ||
     std::same_as<std::decay_t<K>, const char*> ||
     std::same_as<std::decay_t<K>, char*> ||
     (!object_key_convertible_to_string_v<const std::remove_cvref_t<K>&> &&
      !object_key_convertible_to_string_v<std::remove_cvref_t<K>&> &&
      !object_key_convertible_to_string_v<std::remove_cvref_t<K>&&> &&
      !object_key_convertible_to_string_v<const std::remove_cvref_t<K>&&>));

}  // namespace internal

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
  Object() : data_(), i_(0) {}

  /// Copy constructor.
  /// @param _f The object to copy from
  Object(const Object<T>& _f) = default;

  /// Move constructor.
  /// @param _f The object to move from
  Object(Object<T>&& _f) noexcept : data_(std::move(_f.data_)), i_(_f.i_) {
    _f.i_ = 0;
  }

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
  Object<T>& operator=(const Object<T>& _f) = default;

  /// Move assignment operator.
  /// @param _f The object to move from
  /// @return Reference to this object
  Object<T>& operator=(Object<T>&& _f) noexcept {
    if (this != &_f) {
      // Stage into a local first so move-assigning a nested Object owned inside
      // data_ cannot destroy _f before reading/resetting _f.i_.
      Object<T> tmp(std::move(_f));
      data_ = std::move(tmp.data_);
      i_ = tmp.i_;
    }
    return *this;
  }

  /// Whether the object is empty.
  /// @return true if the object contains no elements
  auto empty() const { return data_.size() == 0; }

  /// The number of elements currently inside the object.
  /// @return The number of key-value pairs
  auto size() const { return data_.size(); }

  /// Counts occurrences of a key (may exceed 1 if duplicate keys were inserted).
  /// @param key The key to count
  /// @return The number of elements with the specified key
  std::size_t count(const key_type& key) const {
    return count_sv(std::string_view(key));
  }

  /// Counts occurrences of a key without allocating a std::string.
  template <internal::TransparentObjectKey K>
  std::size_t count(const K& key) const {
    return count_sv(std::string_view(key));
  }

  /// The maximum possible size of the object.
  /// @return The maximum number of elements that can be stored
  auto max_size() const { return data_.max_size(); }

  /// Inserts new elements at the end (variadic copy version).
  /// @tparam Args Types of the values to insert
  /// @param _values The key-value pairs to insert
  template <class... Args>
  void insert(const Args&... _values) {
    (data_.push_back(_values), ...);
    i_ = 0;
  }

  /// Inserts new elements at the end (variadic move version).
  /// @tparam Args Types of the values to insert
  /// @param _values The key-value pairs to insert (will be moved)
  template <class... Args>
  void insert(Args&&... _values) {
    (data_.emplace_back(std::move(_values)), ...);
    i_ = 0;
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
    data_.emplace_back(std::move(_key), T());
    i_ = 0;
    return data_.back().second;
  }

  /// Returns the element signified by the key or creates a new one.
  /// Avoids allocating a std::string when the key already exists.
  /// @param _key The key to look up or create
  /// @return Reference to the value associated with the key
  template <internal::TransparentObjectKey K>
  T& operator[](const K& _key) {
    return subscript_sv(std::string_view(_key));
  }

  /// Deletes all elements from the object.
  void clear() {
    data_.clear();
    i_ = 0;
  }

  /// Returns the element signified by the key or throws an exception.
  /// @param _key The key to look up
  /// @return Reference to the value associated with the key
  /// @throws std::runtime_error if the key is not found
  T& at(const std::string& _key) { return at_sv(std::string_view(_key)); }

  /// Returns the element signified by the key or throws an exception.
  template <internal::TransparentObjectKey K>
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
  template <internal::TransparentObjectKey K>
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
  template <internal::TransparentObjectKey K>
  Result<T> get(const K& _key) const
      noexcept(std::is_nothrow_convertible_v<const K&, std::string_view> &&
               std::is_nothrow_copy_constructible_v<T>) {
    return get_sv(std::string_view(_key));
  }

 private:
  template <class U>
  static constexpr bool is_string_convertible_v =
      std::is_convertible_v<U, const std::string&> ||
      std::is_convertible_v<U, std::string&&> ||
      std::is_convertible_v<U, std::string>;

  template <class K>
  static constexpr bool is_lookup_key_v =
      std::convertible_to<const K&, std::string_view> &&
      !std::same_as<std::remove_cvref_t<K>, std::string> &&
      (std::same_as<std::remove_cvref_t<K>, std::string_view> ||
       std::same_as<std::decay_t<K>, const char*> ||
       std::same_as<std::decay_t<K>, char*> ||
       (!is_string_convertible_v<const std::remove_cvref_t<K>&> &&
        !is_string_convertible_v<std::remove_cvref_t<K>&> &&
        !is_string_convertible_v<std::remove_cvref_t<K>&&> &&
        !is_string_convertible_v<const std::remove_cvref_t<K>&&>));

 public:
  /// Borrow the first matching value in insertion order, or nullptr.
  /// Always selects the first occurrence without advancing the rotating lookup
  /// cursor (note: at()/get()/operator[] use the rotating cursor and may return
  /// a subsequent duplicate on repeated calls). Vector invalidation rules apply.
  T* try_get(const std::string& _key) & noexcept {
    return try_get_sv(std::string_view(_key));
  }

  template <class K>
    requires(is_lookup_key_v<K>)
  T* try_get(const K& _key) & noexcept(
      std::is_nothrow_convertible_v<const K&, std::string_view>) {
    return try_get_sv(std::string_view(_key));
  }

  const T* try_get(const std::string& _key) const& noexcept {
    return try_get_sv(std::string_view(_key));
  }

  template <class K>
    requires(is_lookup_key_v<K>)
  const T* try_get(const K& _key) const& noexcept(
      std::is_nothrow_convertible_v<const K&, std::string_view>) {
    return try_get_sv(std::string_view(_key));
  }

  const T* try_get(const std::string&) const&& = delete;

  template <class K>
    requires(is_lookup_key_v<K>)
  const T* try_get(const K&) const&& = delete;

  /// Whether at least one entry matches the key. Leaves the cursor unchanged.
  bool contains(const std::string& _key) const noexcept {
    return find_first_index(std::string_view(_key)) != data_.size();
  }

  template <class K>
    requires(is_lookup_key_v<K>)
  bool contains(const K& _key) const
      noexcept(std::is_nothrow_convertible_v<const K&, std::string_view>) {
    return find_first_index(std::string_view(_key)) != data_.size();
  }

  /// Remove every matching entry and return the number removed.
  /// Preserves survivor order, resets the lookup cursor on removal, and avoids
  /// heap allocation by moving the first matched key before compaction so _key
  /// may alias storage inside *this. Requires move-assignable T.
  size_type erase(const std::string& _key) {
    return erase_sv(std::string_view(_key));
  }

  template <class K>
    requires(is_lookup_key_v<K>)
  size_type erase(const K& _key) {
    return erase_sv(std::string_view(_key));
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
    data_.emplace_back(std::string(_key), T());
    i_ = 0;
    return data_.back().second;
  }

  std::size_t find_or_throw(const std::string_view _key) const {
    const auto i = find(_key);
    if (i == size()) {
      throw std::runtime_error("Key named '" + std::string(_key) +
                               "' not found.");
    }
    return i;
  }

  T& at_sv(const std::string_view _key) {
    return data_[find_or_throw(_key)].second;
  }

  const T& at_sv(const std::string_view _key) const {
    return data_[find_or_throw(_key)].second;
  }

  Result<T> get_sv(const std::string_view _key) const {
    const auto i = find(_key);
    if (i == size()) {
      return error("Key named '" + std::string(_key) + "' not found.");
    }
    return data_[i].second;
  }

  /// Finds the index of a key in the data vector.
  /// Uses a rotating search pattern starting from i_ for better cache locality.
  /// @param _key The key to find
  /// @return The index of the key, or size() if not found
  std::size_t find(const std::string_view _key) const {
    const std::size_t n = data_.size();
    const std::size_t start = i_ < n ? i_ : 0;
    for (std::size_t i = start; i < n; ++i) {
      if (data_[i].first == _key) {
        i_ = (i + 1 < n) ? (i + 1) : 0;
        return i;
      }
    }
    for (std::size_t i = 0; i < start; ++i) {
      if (data_[i].first == _key) {
        i_ = (i + 1 < n) ? (i + 1) : 0;
        return i;
      }
    }
    return n;
  }

  std::size_t find_first_index(const std::string_view _key) const noexcept {
    for (std::size_t i = 0; i < data_.size(); ++i) {
      if (data_[i].first == _key) {
        return i;
      }
    }
    return data_.size();
  }

  T* try_get_sv(const std::string_view _key) noexcept {
    const auto i = find_first_index(_key);
    return i == data_.size() ? nullptr : std::addressof(data_[i].second);
  }

  const T* try_get_sv(const std::string_view _key) const noexcept {
    const auto i = find_first_index(_key);
    return i == data_.size() ? nullptr : std::addressof(data_[i].second);
  }

  size_type erase_sv(const std::string_view _key) {
    const auto first = find_first_index(_key);
    if (first == data_.size()) {
      return 0;
    }
    // Reset cursor before compaction so a throwing T move cannot leave i_ stale.
    i_ = 0;
    // Move the first matched entry's owned key out before compaction so _key
    // may safely alias any key or value inside data_, with zero allocation.
    const std::string key = std::move(data_[first].first);
    auto write_it = data_.begin() + static_cast<difference_type>(first);
    for (auto read_it = write_it + 1; read_it != data_.end(); ++read_it) {
      if (read_it->first != key) {
        *write_it = std::move(*read_it);
        ++write_it;
      }
    }
    const auto removed = static_cast<size_type>(data_.end() - write_it);
    data_.erase(write_it, data_.end());
    return removed;
  }

 private:
  /// The underlying data storage - vector of key-value pairs
  DataType data_;

  /// Allows faster access by remembering the last accessed position
  mutable std::size_t i_;
};

}  // namespace rfl

#endif

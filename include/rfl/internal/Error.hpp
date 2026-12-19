#ifndef RFL_INTERNAL_ERROR_HPP_
#define RFL_INTERNAL_ERROR_HPP_

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "PackedFieldNames.hpp"
#include "cold.hpp"
#include "exceptions.hpp"
#include "noinline.hpp"

namespace rfl::internal {

/// Describes a single failure contained in an Error: where it occurred and
/// what went wrong.
struct ErrorDetail {
  /// A field name or an array index.
  using PathSegment = std::variant<std::string, size_t>;

  /// The location of the failure, starting from the root of the value being
  /// read. Field names are spelled as they appear in the input, that is, after
  /// processors such as rfl::SnakeCaseToCamelCase have been applied. An empty
  /// path refers to the root value itself.
  std::vector<PathSegment> path;

  /// The message describing the failure, without the "Failed to parse field
  /// '...': " prefixes that Error::what() contains for every level of nesting.
  std::string message;

  bool operator==(const ErrorDetail&) const = default;
};

/// Defines the error class to be returned when something went wrong.
/// This is used throughout reflect-cpp for error handling.
///
/// Common probe-miss errors (missing struct fields, short absent Object keys,
/// and NoExtraFields unexpected keys) are stored in an inline zero-allocation
/// lazy descriptor sharing storage with `what_`, and materialized thread-safely
/// via atomic CAS only if `.what()` or `.details()` is inspected.
class Error {
 public:
  /// Default constructor - creates an empty error.
  Error() noexcept : details_tag_(0) { new (&storage_.what) std::string(); }

  /// Constructs an error with a message (copy).
  /// @param _what The error message describing what went wrong
  Error(const std::string& _what) : details_tag_(0) {
    new (&storage_.what) std::string(_what);
  }

  /// Constructs an error with a message (move).
  /// @param _what The error message describing what went wrong (will be moved)
  Error(std::string&& _what) noexcept : details_tag_(0) {
    new (&storage_.what) std::string(std::move(_what));
  }

  /// Constructs an error with a message and the individual failures it
  /// summarizes.
  /// @param _what The error message describing what went wrong
  /// @param _details The individual failures, see details()
  Error(std::string _what, std::vector<ErrorDetail> _details)
      : details_tag_(_details.empty() ? std::uintptr_t{0}
                                      : reinterpret_cast<std::uintptr_t>(
                                            new std::vector<ErrorDetail>(
                                                std::move(_details)))) {
    new (&storage_.what) std::string(std::move(_what));
  }

  /// Zero-allocation lazy error for missing required struct fields whose
  /// `static constexpr` names live in `_names[0.._count)`.
  static Error make_lazy_missing_fields(const std::string_view* _names,
                                        const std::size_t _count,
                                        const std::uint64_t _mask) noexcept {
    Error e(LazyTag{});
    e.details_tag_ = encode_lazy_tag(LazyKind::MissingFields,
                                     static_cast<std::size_t>(_count));
    new (&e.storage_.lazy) LazyData();
    e.storage_.lazy.payload.missing.names = _names;
    e.storage_.lazy.payload.missing.mask = _mask;
    return e;
  }

  /// Zero-allocation lazy error for missing required struct fields whose
  /// pure-`.rodata` packed names live in `_packed_names`.
  static Error make_lazy_missing_fields_packed(
      const void* _packed_names, const std::size_t _count,
      const std::uint64_t _mask) noexcept {
    Error e(LazyTag{});
    e.details_tag_ = encode_lazy_tag(LazyKind::MissingFieldsPacked,
                                     static_cast<std::size_t>(_count));
    new (&e.storage_.lazy) LazyData();
    e.storage_.lazy.payload.missing_packed.packed_names = _packed_names;
    e.storage_.lazy.payload.missing_packed.mask = _mask;
    return e;
  }

  /// Lazy (zero-alloc for <= 24B keys) or single-alloc error matching
  /// `"Key named '<key>' not found."` for `rfl::Object::get`.
  static Error make_lazy_key_not_found(const std::string_view _key) {
    if (_key.size() <= kInlineKeyCap) {
      Error e(LazyTag{});
      e.details_tag_ = encode_lazy_tag(LazyKind::KeyNotFound, _key.size());
      new (&e.storage_.lazy) LazyData();
      if (!_key.empty()) {
        std::memcpy(e.storage_.lazy.payload.inline_key.buf, _key.data(),
                    _key.size());
      }
      return e;
    }
    return make_long_key_not_found(_key);
  }

  /// Lazy (zero-alloc for <= 24B keys) or single-alloc error matching
  /// `make_unused_field_error` (`"Value named '<key>' not used."`).
  static Error make_lazy_unused_field(const std::string_view _key) {
    if (_key.size() <= kInlineKeyCap) {
      Error e(LazyTag{});
      e.details_tag_ = encode_lazy_tag(LazyKind::UnusedField, _key.size());
      new (&e.storage_.lazy) LazyData();
      if (!_key.empty()) {
        std::memcpy(e.storage_.lazy.payload.inline_key.buf, _key.data(),
                    _key.size());
      }
      return e;
    }
    return make_long_unused_field(_key);
  }

  /// Destructor.
  ~Error() { destroy(); }

  /// Copy constructor.
  /// @param _e The error to copy from
  Error(const Error& _e) { copy_from(_e); }

  /// Move constructor.
  /// @param _e The error to move from
  Error(Error&& _e) noexcept { move_from(std::move(_e)); }

  /// Copy assignment operator.
  /// @param _other The error to copy from
  /// @return Reference to this error
  Error& operator=(const Error& _other) {
    if (this != &_other) {
      Error tmp(_other);
      destroy();
      move_from(std::move(tmp));
    }
    return *this;
  }

  /// Move assignment operator.
  /// @param _other The error to move from
  /// @return Reference to this error
  Error& operator=(Error&& _other) noexcept {
    if (this != &_other) {
      destroy();
      move_from(std::move(_other));
    }
    return *this;
  }

  /// Returns the error message, equivalent to .what() in std::exception.
  const std::string& what() const& {
    if (!is_lazy()) [[likely]] {
      return storage_.what;
    }
    return materialize_lazy().what;
  }

  /// Moves the error message out of Error object and leaves what_ in a moved
  /// from state.
  std::string what() && {
    if (!is_lazy()) [[likely]] {
      return std::move(storage_.what);
    }
    return materialize_lazy().what;
  }

  /// Returns the individual failures summarized by what(), each with the
  /// location at which it occurred. An error that was constructed from a
  /// message only is reported as a single failure at the root.
  std::vector<ErrorDetail> details() const& {
    if (!is_lazy()) [[likely]] {
      const auto* ptr = eager_details_ptr();
      if (!ptr) {
        return {ErrorDetail{.path = {}, .message = storage_.what}};
      }
      return *ptr;
    }
    const auto& m = materialize_lazy();
    if (m.details.empty()) {
      return {ErrorDetail{.path = {}, .message = m.what}};
    }
    return m.details;
  }

  /// Moves the individual failures out of the Error object and leaves it in a
  /// moved from state.
  std::vector<ErrorDetail> details() && {
    if (!is_lazy()) [[likely]] {
      auto* ptr = eager_details_ptr();
      if (!ptr) {
        return {ErrorDetail{.path = {}, .message = std::move(storage_.what)}};
      }
      return std::move(*ptr);
    }
    const auto& m = materialize_lazy();
    if (m.details.empty()) {
      return {ErrorDetail{.path = {}, .message = m.what}};
    }
    return m.details;
  }

 private:
  struct LazyTag {};

  enum class LazyKind : std::uint8_t {
    MissingFields = 1,
    KeyNotFound = 2,
    UnusedField = 3,
    MissingFieldsPacked = 4,
  };

  static constexpr std::size_t kInlineKeyCap = 24;

  struct Materialized {
    std::string what;
    std::vector<ErrorDetail> details;
  };

  struct LazyData {
    mutable std::atomic<Materialized*> mat{nullptr};
    union Payload {
      struct Missing {
        const std::string_view* names;
        std::uint64_t mask;
      } missing;
      struct MissingPacked {
        const void* packed_names;
        std::uint64_t mask;
      } missing_packed;
      struct InlineKey {
        char buf[kInlineKeyCap];
      } inline_key;
    } payload;
  };

  union Storage {
    std::string what;
    LazyData lazy;
    Storage() noexcept {}
    ~Storage() {}
  };

  explicit Error(LazyTag) noexcept : details_tag_(0) {}

  bool is_lazy() const noexcept {
    return (details_tag_ & std::uintptr_t{1}) != 0;
  }

  static constexpr std::uintptr_t encode_lazy_tag(
      const LazyKind _kind, const std::size_t _aux) noexcept {
    return std::uintptr_t{1} | (static_cast<std::uintptr_t>(_kind) << 1U) |
           (static_cast<std::uintptr_t>(_aux) << 8U);
  }

  LazyKind lazy_kind() const noexcept {
    return static_cast<LazyKind>((details_tag_ >> 1U) & std::uintptr_t{0x7FU});
  }

  std::size_t lazy_aux() const noexcept {
    return static_cast<std::size_t>(details_tag_ >> 8U);
  }

  std::vector<ErrorDetail>* eager_details_ptr() const noexcept {
    return reinterpret_cast<std::vector<ErrorDetail>*>(details_tag_);
  }

  RFL_COLD static void delete_details(std::vector<ErrorDetail>* _ptr) noexcept {
    delete _ptr;
  }

  RFL_COLD static std::vector<ErrorDetail>* copy_details(
      const std::vector<ErrorDetail>* _ptr) {
    return new std::vector<ErrorDetail>(*_ptr);
  }

  RFL_COLD static void delete_materialized(Materialized* _ptr) noexcept {
    delete _ptr;
  }

  RFL_COLD static Error make_long_key_not_found(const std::string_view _key) {
    std::string msg;
    msg.reserve(23U + _key.size());
    msg.append("Key named '", 11U);
    msg.append(_key.data(), _key.size());
    msg.append("' not found.", 12U);
    return Error(std::move(msg));
  }

  RFL_COLD static Error make_long_unused_field(const std::string_view _key) {
    std::string msg;
    msg.reserve(24U + _key.size());
    msg.append("Value named '", 13U);
    msg.append(_key.data(), _key.size());
    msg.append("' not used.", 11U);
    std::vector<ErrorDetail> det;
    det.push_back(ErrorDetail{
        .path = {ErrorDetail::PathSegment(std::string(_key))}, .message = msg});
    return Error(std::move(msg), std::move(det));
  }

  RFL_COLD RFL_NOINLINE void destroy() noexcept {
    if (!is_lazy()) [[likely]] {
      storage_.what.~basic_string();
      if (details_tag_ != 0) [[unlikely]] {
        delete_details(eager_details_ptr());
      }
    } else {
      if (Materialized* m = storage_.lazy.mat.load(std::memory_order_relaxed))
          [[unlikely]] {
        delete_materialized(m);
      }
      storage_.lazy.~LazyData();
    }
  }

  RFL_COLD RFL_NOINLINE void copy_from(const Error& _e) {
    if (!_e.is_lazy()) [[likely]] {
      new (&storage_.what) std::string(_e.storage_.what);
      if (_e.details_tag_ != 0) [[unlikely]] {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          details_tag_ = reinterpret_cast<std::uintptr_t>(
              copy_details(_e.eager_details_ptr()));
#if RFL_HAS_EXCEPTIONS
        } catch (...) {
          storage_.what.~basic_string();
          throw;
        }
#endif
      } else {
        details_tag_ = 0;
      }
    } else {
      details_tag_ = _e.details_tag_;
      new (&storage_.lazy) LazyData();
      std::memcpy(&storage_.lazy.payload, &_e.storage_.lazy.payload,
                  sizeof(LazyData::Payload));
    }
  }

  RFL_COLD RFL_NOINLINE void move_from(Error&& _e) noexcept {
    if (!_e.is_lazy()) [[likely]] {
      new (&storage_.what) std::string(std::move(_e.storage_.what));
      details_tag_ = std::exchange(_e.details_tag_, std::uintptr_t{0});
    } else {
      details_tag_ = _e.details_tag_;
      new (&storage_.lazy) LazyData();
      std::memcpy(&storage_.lazy.payload, &_e.storage_.lazy.payload,
                  sizeof(LazyData::Payload));
      Materialized* m = _e.storage_.lazy.mat.load(std::memory_order_relaxed);
      if (m) [[unlikely]] {
        _e.storage_.lazy.mat.store(nullptr, std::memory_order_relaxed);
        storage_.lazy.mat.store(m, std::memory_order_relaxed);
      }
    }
  }

  RFL_COLD static void append_with_indent(std::string& _out,
                                          const std::string_view _msg) {
    for (const char c : _msg) {
      if (c == '\n') {
        _out.append("\n    ", 5U);
      } else {
        _out.push_back(c);
      }
    }
  }

  RFL_COLD RFL_NOINLINE static void format_missing_fields_into(
      const void* const _names_ptr, const bool _is_packed,
      const std::size_t _n, const std::uint64_t _missing_mask,
      std::string& _out, std::vector<ErrorDetail>& _details) {
    auto get_name = [_names_ptr, _is_packed](const std::size_t _i) noexcept {
      if (_is_packed) {
        return packed_field_name(_names_ptr, _i);
      }
      return static_cast<const std::string_view*>(_names_ptr)[_i];
    };
    const std::size_t count =
        static_cast<std::size_t>(std::popcount(_missing_mask));
    if (count == 1U) {
      const std::string_view name =
          get_name(static_cast<std::size_t>(std::countr_zero(_missing_mask)));
      _out.reserve(name.size() + 24U);
      _out.append("Field named '", 13U);
      _out.append(name.data(), name.size());
      _out.append("' not found.", 12U);
      _details.push_back(
          ErrorDetail{.path = {ErrorDetail::PathSegment(std::string(name))},
                      .message = _out});
      return;
    }
    constexpr std::size_t kErrLimit = 10;
    std::size_t total_len = 32U;
    for (std::size_t i = 0; i < _n; ++i) {
      if ((_missing_mask & (std::uint64_t{1} << i)) != 0ULL) {
        total_len += get_name(i).size() + 34U;
      }
    }
    _out.reserve(total_len + (count > kErrLimit ? 96U : 0U));
    _out.append("Found ", 6U);
    _out.append(std::to_string(count));
    _out.append(" errors:", 8U);
    _details.reserve(count);
    std::size_t err_idx = 0;
    for (std::size_t i = 0; i < _n; ++i) {
      if ((_missing_mask & (std::uint64_t{1} << i)) == 0ULL) continue;
      const std::string_view name = get_name(i);
      std::string msg;
      msg.reserve(name.size() + 25U);
      msg.append("Field named '", 13U);
      msg.append(name.data(), name.size());
      msg.append("' not found.", 12U);
      if (err_idx < kErrLimit) {
        _out.push_back('\n');
        _out.append(std::to_string(err_idx + 1U));
        _out.append(") ", 2U);
        if (name.find('\n') == std::string_view::npos) [[likely]] {
          _out.append(msg);
        } else {
          append_with_indent(_out, msg);
        }
      }
      _details.push_back(
          ErrorDetail{.path = {ErrorDetail::PathSegment(std::string(name))},
                      .message = std::move(msg)});
      ++err_idx;
    }
    if (count > kErrLimit) {
      _out.append(
          "\n...\nMore than 10 errors occurred, but I am only showing the "
          "first 10.");
    }
  }

  RFL_COLD const Materialized& materialize_lazy() const {
    if (const Materialized* p =
            storage_.lazy.mat.load(std::memory_order_acquire)) {
      return *p;
    }
    Materialized built;
    const LazyKind kind = lazy_kind();
    const std::size_t aux = lazy_aux();
    if (kind == LazyKind::MissingFields) {
      format_missing_fields_into(storage_.lazy.payload.missing.names, false,
                                 aux, storage_.lazy.payload.missing.mask,
                                 built.what, built.details);
    } else if (kind == LazyKind::MissingFieldsPacked) {
      format_missing_fields_into(
          storage_.lazy.payload.missing_packed.packed_names, true, aux,
          storage_.lazy.payload.missing_packed.mask, built.what, built.details);
    } else if (kind == LazyKind::KeyNotFound) {
      const std::string_view k(storage_.lazy.payload.inline_key.buf, aux);
      built.what.reserve(23U + k.size());
      built.what.append("Key named '", 11U);
      built.what.append(k.data(), k.size());
      built.what.append("' not found.", 12U);
    } else if (kind == LazyKind::UnusedField) {
      const std::string_view k(storage_.lazy.payload.inline_key.buf, aux);
      built.what.reserve(24U + k.size());
      built.what.append("Value named '", 13U);
      built.what.append(k.data(), k.size());
      built.what.append("' not used.", 11U);
      built.details.push_back(
          ErrorDetail{.path = {ErrorDetail::PathSegment(std::string(k))},
                      .message = built.what});
    }
    Materialized* const fresh = new Materialized(std::move(built));
    Materialized* expected = nullptr;
    if (storage_.lazy.mat.compare_exchange_strong(expected, fresh,
                                                  std::memory_order_acq_rel,
                                                  std::memory_order_acquire)) {
      return *fresh;
    }
    delete fresh;
    return *expected;
  }

 private:
  Storage storage_;
  std::uintptr_t details_tag_;
};

}  // namespace rfl::internal

#endif

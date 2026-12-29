#ifndef RFL_PARSING_READOWNERSHIP_HPP_
#define RFL_PARSING_READOWNERSHIP_HPP_

#include <memory>
#include <vector>

#include "../internal/allow_raw_ptrs_v.hpp"
#include "Parser_base.hpp"

namespace rfl::parsing {

// AllowRawPtrs transfers ownership only when the root succeeds. On failure
// the caller receives no DTO through which to release these allocations.
class ReadOwnership {
  struct Entry {
    void* ptr;
    void (*release)(void*);
  };
  std::vector<Entry> pending_;

 public:
  ~ReadOwnership() { rollback(0); }
  size_t mark() const { return pending_.size(); }
  void commit() { pending_.clear(); }
  void rollback(size_t mark) {
    while (pending_.size() > mark) {
      auto entry = pending_.back();
      pending_.pop_back();
      entry.release(entry.ptr);
    }
  }
  template <class T>
  void remember(T* ptr, void (*release)(void*)) {
    pending_.push_back({ptr, release});
  }
};

template <class T, class R>
auto provisional(const R& reader, std::unique_ptr<T> value) {
  if constexpr (requires { reader.ownership; }) {
    if (reader.ownership) {
      reader.ownership->remember(value.get(), [](void* p) {
        std::default_delete<T>{}(static_cast<std::remove_extent_t<T>*>(p));
      });
    }
  }
  return value.release();
}

template <class Parser, class P, class R>
auto read_root(R reader, const typename R::InputVarType& input) {
  if constexpr (internal::allow_raw_ptrs_v<P>) {
    if (!guard_observable_effect(reader)) [[unlikely]] {
      return decltype(Parser::read(reader, input))(
          error("Could not parse document."));
    }
    ReadOwnership owner;
    reader.ownership = &owner;
    auto result = guarded_parser_read<Parser>(reader, input);
    if (result) owner.commit();
    return result;
  } else
    return guarded_parser_read<Parser>(reader, input);
}

// A failed alternative or a discarded element cannot publish allocations
// through the returned object. Declare the scope before the value so the
// value's destructor runs before its borrowed storage is released.
template <class P>
class ReadScope {
  ReadOwnership* owner_ = nullptr;
  size_t mark_ = 0;

 public:
  template <class R>
  explicit ReadScope(const R& reader) {
    if constexpr (internal::allow_raw_ptrs_v<P> &&
                  requires { reader.ownership; }) {
      owner_ = reader.ownership;
      if (owner_) mark_ = owner_->mark();
    }
  }
  ReadScope(const ReadScope&) = delete;
  ~ReadScope() {
    if (owner_) owner_->rollback(mark_);
  }
  bool acquired() const { return owner_ && owner_->mark() != mark_; }
  void retain() { owner_ = nullptr; }
};

template <class Parser, class P, class R>
auto read_alternative(const R& reader, const typename R::InputVarType& input) {
  ReadScope<P> scope(reader);
  auto result = guarded_parser_read<Parser>(reader, input);
  if (result) scope.retain();
  return result;
}

// An arbitrary conversion can adopt, release or lose the representation.
// Its signature gives us no way to distinguish those outcomes.
template <class Parser, class P, class R, class Convert>
auto read_representation(const R& reader, const typename R::InputVarType& input,
                         Convert convert) {
  ReadScope<P> scope(reader);
  auto value = guarded_parser_read<Parser>(reader, input);
  using Output = decltype(std::move(value).and_then(convert));
  if (value && scope.acquired())
    return Output(
        error("AllowRawPtrs cannot transfer allocations through a "
              "conversion. Use an owning representation."));
  return std::move(value).and_then(convert);
}
}  // namespace rfl::parsing
#endif

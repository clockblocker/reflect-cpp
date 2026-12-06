#ifndef RFL_CAPNPROTO_SCHEMA_HPP_
#define RFL_CAPNPROTO_SCHEMA_HPP_

#include <capnp/schema-parser.h>

#include <memory>
#include <type_traits>
#include <utility>

#include "../Ref.hpp"
#include "SchemaImpl.hpp"

namespace rfl::internal::capnproto {

struct CompiledPlan;

template <class T, class... Ps>
inline constexpr char auto_schema_tag_v = 0;

struct DirectPlanAccess;

}  // namespace rfl::internal::capnproto

namespace rfl::capnproto {

template <class T, class... Ps>
struct SchemaHolder;

template <class T>
class Schema {
 public:
  using Type = std::remove_cvref_t<T>;

  Schema(const std::string& _str) : impl_(Ref<SchemaImpl>::make(_str)) {}

  static Result<Schema<T>> from_string(const std::string& _str) noexcept {
    try {
      return Schema<T>(_str);
    } catch (std::exception& e) {
      return error(e.what());
    }
  }

  /// The string used to create this schema.
  const std::string& str() const { return impl_->str(); }

  /// The struct schema used to generate new values.
  const capnp::ParsedSchema& value() const { return impl_->value(); };

 private:
  template <class, class...>
  friend struct SchemaHolder;
  friend struct internal::capnproto::DirectPlanAccess;

  /// We are using the "pimpl"-pattern
  Ref<SchemaImpl> impl_;

  /// Non-null only for schemas produced by rfl::capnproto::to_schema<T, Ps...>().
  const void* auto_tag_ = nullptr;

  /// Compiled direct-wire layout extracted once from libcapnpc StructSchema.
  std::shared_ptr<const internal::capnproto::CompiledPlan> direct_plan_;
};

}  // namespace rfl::capnproto

namespace rfl::internal::capnproto {

struct DirectPlanAccess {
  template <class T, class... Ps>
  static void attach(rfl::capnproto::Schema<T>& _schema,
                     std::shared_ptr<const CompiledPlan> _plan) noexcept {
    _schema.auto_tag_ = &auto_schema_tag_v<std::remove_cvref_t<T>, Ps...>;
    _schema.direct_plan_ = std::move(_plan);
  }

  template <class T, class... Ps, class U>
  static const CompiledPlan* get(
      const rfl::capnproto::Schema<U>& _schema) noexcept {
    if (_schema.auto_tag_ !=
        &auto_schema_tag_v<std::remove_cvref_t<T>, Ps...>) {
      return nullptr;
    }
    return _schema.direct_plan_.get();
  }
};

}  // namespace rfl::internal::capnproto

#endif

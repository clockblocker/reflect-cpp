#ifndef RFL_CAPNPROTO_SCHEMA_HPP_
#define RFL_CAPNPROTO_SCHEMA_HPP_

#include <capnp/schema-parser.h>
#include <capnp/schema.h>
#include <kj/exception.h>

#include <exception>
#include <optional>
#include <string>
#include <type_traits>

#include "../Ref.hpp"
#include "../Result.hpp"
#include "SchemaImpl.hpp"

namespace rfl::capnproto {

template <class T>
class Schema {
 public:
  using Type = std::remove_cvref_t<T>;

  Schema(const std::string& _str) : impl_(Ref<SchemaImpl>::make(_str)) {}

  static Result<Schema<T>> from_string(const std::string& _str) noexcept {
    try {
      return Schema<T>(_str);
    } catch (const kj::Exception& e) {
      return error(e.getDescription().cStr());
    } catch (const std::exception& e) {
      return error(e.what());
    }
  }

  /// Creates a Schema and caches the resolved root StructSchema for `_root_name`
  /// so read/write avoid repeated `getNested()` scans.
  static Result<Schema<T>> from_string_with_root(
      const std::string& _str, const std::string& _root_name) noexcept {
    try {
      Schema<T> schema(_str);
      KJ_IF_MAYBE(nested, schema.impl_->value().findNested(_root_name.c_str())) {
        if (nested->getProto().isStruct()) {
          schema.cached_root_name_ = _root_name;
          schema.cached_root_struct_ = nested->asStruct();
        }
      }
      return schema;
    } catch (const kj::Exception& e) {
      return error(e.getDescription().cStr());
    } catch (const std::exception& e) {
      return error(e.what());
    }
  }

  /// The string used to create this schema.
  const std::string& str() const { return impl_->str(); }

  /// The struct schema used to generate new values.
  const capnp::ParsedSchema& value() const { return impl_->value(); }

  /// Resolves the root StructSchema for `_root_name`, returning the cached
  /// handle in O(1) when `_root_name` matches.
  capnp::StructSchema resolve_root_struct(
      const std::string& _root_name) const {
    if (cached_root_struct_.has_value() && cached_root_name_ == _root_name) {
      return *cached_root_struct_;
    }
    return impl_->value().getNested(_root_name.c_str()).asStruct();
  }

 private:
  /// We are using the "pimpl"-pattern
  Ref<SchemaImpl> impl_;

  /// Owned root-name string + cached root StructSchema handle.
  std::string cached_root_name_{};
  std::optional<capnp::StructSchema> cached_root_struct_{};
};

}  // namespace rfl::capnproto

#endif

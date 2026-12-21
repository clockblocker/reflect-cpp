#include "rfl/capnproto/Reader.hpp"

#include <kj/exception.h>
#include <kj/string.h>

#include "rfl/parsing/schemaful/IsSchemafulReader.hpp"

namespace rfl::capnproto {

static_assert(parsing::schemaful::IsSchemafulReader<Reader>,
              "This must be a schemaful reader.");

Error Reader::current_exception_to_error() noexcept {
  try {
    try {
      throw;
    } catch (const kj::Exception& e) {
      const auto desc = e.getDescription();
      if (desc.size() > 0) {
        return Error(std::string(desc.cStr(), desc.size()));
      }
      const auto full = kj::str(e);
      return Error(std::string(full.cStr(), full.size()));
    } catch (const std::exception& e) {
      return Error(e.what());
    } catch (...) {
      return Error("Unknown Cap'n Proto error.");
    }
  } catch (...) {
    return Error();
  }
}

std::optional<std::pair<capnp::StructSchema::Field, size_t>>
Reader::identify_discriminant(const InputUnionType& _union) const {
  size_t ix = 0;
  for (auto field : _union.val_.getSchema().getFields()) {
    if (_union.val_.has(field)) {
      return std::make_pair(field, ix);
    }
    ++ix;
  }
  return std::optional<std::pair<capnp::StructSchema::Field, size_t>>();
}

}  // namespace rfl::capnproto

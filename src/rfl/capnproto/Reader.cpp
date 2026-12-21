#include "rfl/capnproto/Reader.hpp"

#include "rfl/parsing/schemaful/IsSchemafulReader.hpp"

namespace rfl::capnproto {

static_assert(parsing::schemaful::IsSchemafulReader<Reader>,
              "This must be a schemaful reader.");

std::optional<std::pair<capnp::StructSchema::Field, size_t>>
Reader::identify_discriminant(const InputUnionType& _union) const noexcept {
  KJ_IF_MAYBE(field, _union.val_.which()) {
    return std::make_pair(*field, static_cast<size_t>(field->getIndex()));
  }
  return std::nullopt;
}

}  // namespace rfl::capnproto

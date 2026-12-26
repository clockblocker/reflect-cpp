#include "rfl/parsing/schemaful/tuple_to_object.hpp"

#include <stdexcept>
#include <utility>

#include "rfl/internal/exceptions.hpp"
#include "rfl/parsing/schemaful/tuple_to_named_tuple.hpp"

namespace rfl::parsing::schemaful {

std::string to_field_name(const size_t _i) {
  return std::string({'f', static_cast<char>('0' + ((_i / 100) % 10)),
                      static_cast<char>('0' + ((_i / 10) % 10)),
                      static_cast<char>('0' + (_i % 10))});
}

schema::Type::Object tuple_to_object(const schema::Type::Tuple& _tup) {
  if (_tup.types_.size() > kMaxTupleSize) {
    RFL_THROW_OR_ABORT(std::runtime_error(
        "The tuple cannot contain more than 1000 elements."));
  }
  auto obj = schema::Type::Object{};
  obj.types_.reserve(_tup.types_.size());
  for (size_t i = 0; i < _tup.types_.size(); ++i) {
    obj.types_.insert(
        std::pair<std::string, schema::Type>(to_field_name(i), _tup.types_[i]));
  }
  return obj;
}
}  // namespace rfl::parsing::schemaful

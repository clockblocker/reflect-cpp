#include "rfl/parsing/schemaful/tuple_to_object.hpp"

namespace rfl::parsing::schemaful {

std::string to_field_name(const size_t _i) {
  return std::string({'f', static_cast<char>('0' + ((_i / 100) % 10)),
                      static_cast<char>('0' + ((_i / 10) % 10)),
                      static_cast<char>('0' + (_i % 10))});
}

schema::Type::Object tuple_to_object(const schema::Type::Tuple& _tup) {
  auto obj = schema::Type::Object{};
  obj.types_.reserve(_tup.types_.size());
  for (size_t i = 0; i < _tup.types_.size(); ++i) {
    if (i < 1000) {
      obj.types_.insert(std::make_pair(to_field_name(i), _tup.types_[i]));
    } else {
      // to_field_name wraps modulo 1000; preserve replacement past that bound.
      obj.types_[to_field_name(i)] = _tup.types_[i];
    }
  }
  return obj;
}
}  // namespace rfl::parsing::schemaful

#ifndef RFL_PARSING_COLD_ERRORS_HPP_
#define RFL_PARSING_COLD_ERRORS_HPP_

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "../Result.hpp"
#include "../common.hpp"
#include "../internal/cold.hpp"

namespace rfl::parsing {

RFL_COLD RFL_API Error make_field_not_found_error(std::string_view _name);

RFL_COLD RFL_API Error make_field_default_ctor_error(std::string_view _name,
                                                     const char* _what);

enum class DefaultConstructReason : unsigned char {
  default_val = 0,
  default_if_missing = 1,
  skip_input = 2,
};

RFL_COLD RFL_API Error make_default_construction_error(
    std::string_view _type_name, DefaultConstructReason _reason,
    const char* _what);

RFL_COLD RFL_API Error make_unused_index_error(int _index);

RFL_COLD RFL_API Error make_unused_field_error(std::string_view _name);

RFL_COLD RFL_API Error
make_unused_field_with_default_error(std::string_view _name);

RFL_COLD RFL_API Error make_tuple_element_parse_error(std::size_t _index,
                                                      Error&& _err);

RFL_COLD RFL_API Error make_tuple_too_many_fields_error(std::size_t _size);

RFL_COLD RFL_API Error make_tuple_missing_required_error(std::size_t _index);

RFL_COLD RFL_API Error make_tuple_default_ctor_error(std::size_t _index,
                                                     const char* _what);

RFL_COLD RFL_API Error
make_stripped_view_too_many_fields_error(std::size_t _size);

RFL_COLD RFL_API Error make_tagged_union_unknown_tag_error(
    std::string_view _discriminator_name, std::string_view _disc_value,
    bool _no_field_names, const std::vector<std::string>& _allowed_tags);

RFL_COLD RFL_API Error make_tagged_union_missing_discriminator_error(
    std::string_view _discriminator_name, bool _no_field_names);

RFL_COLD RFL_API Error make_tagged_union_alternative_error(
    std::string_view _discriminator_name, std::string_view _disc_value,
    Error _e);

RFL_COLD RFL_API Error
make_field_variant_unknown_field_error(std::string_view _disc_value);

RFL_COLD RFL_API Error
make_field_variant_field_error(std::string_view _disc_value, Error _e);

RFL_COLD RFL_API void push_variant_error(std::vector<Error>& _errors,
                                         std::size_t _cap, Error&& _err);

RFL_COLD RFL_API Error finish_variant_errors(std::vector<Error> _errors);

namespace schemaful {

RFL_COLD RFL_API Error make_union_index_out_of_bounds_error();

}  // namespace schemaful

}  // namespace rfl::parsing

#endif

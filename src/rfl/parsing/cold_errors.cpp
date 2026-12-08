/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/parsing/cold_errors.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/internal/strings/strings.hpp"
#include "rfl/parsing/to_single_error_message.hpp"
#include "rfl/parsing/wrap_error.hpp"

namespace rfl::parsing {

Error wrap_error(const std::string_view _prefix,
                 const ErrorDetail::PathSegment& _segment, Error&& _err) {
  const auto& existing = _err.what();
  std::string what;
  what.reserve(_prefix.size() + existing.size());
  what.append(_prefix);
  what.append(existing);
  auto details = std::move(_err).details();
  for (auto& detail : details) {
    detail.path.insert(detail.path.begin(), _segment);
  }
  return Error(std::move(what), std::move(details));
}

Error wrap_field_error(const std::string_view _name, Error&& _err) {
  auto name = std::string(_name);
  return wrap_error("Failed to parse field '" + name + "': ", name,
                    std::move(_err));
}

Error wrap_error(const std::string_view _prefix, Error&& _err) {
  const auto& existing = _err.what();
  std::string what;
  what.reserve(_prefix.size() + existing.size());
  what.append(_prefix);
  what.append(existing);
  auto details = std::move(_err).details();
  for (auto& detail : details) {
    if (detail.path.empty()) {
      std::string msg;
      msg.reserve(_prefix.size() + detail.message.size());
      msg.append(_prefix);
      msg.append(detail.message);
      detail.message = std::move(msg);
    }
  }
  return Error(std::move(what), std::move(details));
}

Error make_nested_error(const ErrorDetail::PathSegment& _segment,
                        std::string _msg) {
  auto details = std::vector<ErrorDetail>(
      {ErrorDetail{.path = {_segment}, .message = _msg}});
  return Error(std::move(_msg), std::move(details));
}

std::string to_single_error_message(std::vector<std::string> _errors,
                                    std::optional<std::string> _msg_prefix,
                                    const std::size_t _err_limit) {
  if (_errors.size() == 1) {
    return _errors[0];
  }
  std::string out = _msg_prefix
                        ? *_msg_prefix
                        : "Found " + std::to_string(_errors.size()) + " errors:";
  for (std::size_t i = 0; i < _errors.size() && i < _err_limit; ++i) {
    out += "\n";
    out += std::to_string(i + 1);
    out += ") ";
    out += internal::strings::replace_all(_errors.at(i), "\n", "\n    ");
  }
  if (_errors.size() > _err_limit) {
    out += "\n...\nMore than ";
    out += std::to_string(_err_limit);
    out += " errors occurred, but I am only showing the first ";
    out += std::to_string(_err_limit);
    out += ".";
  }
  return out;
}

Error to_single_error(std::vector<Error> _errors) {
  if (_errors.size() == 1) {
    return std::move(_errors[0]);
  }
  std::vector<std::string> messages;
  messages.reserve(_errors.size());
  std::vector<ErrorDetail> details;
  details.reserve(_errors.size());
  for (auto& err : _errors) {
    messages.emplace_back(err.what());
    for (auto& detail : std::move(err).details()) {
      details.emplace_back(std::move(detail));
    }
  }
  return Error(to_single_error_message(std::move(messages)),
               std::move(details));
}

Error make_field_not_found_error(const std::string_view _name) {
  auto name = std::string(_name);
  auto msg = "Field named '" + name + "' not found.";
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_field_default_ctor_error(const std::string_view _name,
                                    const char* _what) {
  auto name = std::string(_name);
  auto msg = "Field named '" + name +
             "' not found, and its default value could not be constructed: " +
             (_what ? _what : "");
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_unused_index_error(const int _index) {
  return make_nested_error(static_cast<std::size_t>(_index),
                           "Value named '" + std::to_string(_index) +
                               "' not used.");
}

Error make_unused_field_error(const std::string_view _name) {
  auto name = std::string(_name);
  auto msg = "Value named '" + name + "' not used.";
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_unused_field_with_default_error(const std::string_view _name) {
  auto name = std::string(_name);
  auto msg =
      "Value named '" + name +
      "' not used. Remove the rfl::NoExtraFields processor or add "
      "rfl::ExtraFields to avoid this error message.";
  return make_nested_error(std::move(name), std::move(msg));
}

void record_variant_alternative_error(Error _err,
                                      std::vector<std::string>* _errors,
                                      const std::size_t _num_alternatives) {
  _errors->reserve(_num_alternatives);
  _errors->emplace_back(std::move(_err).what());
}

Error make_tuple_element_parse_error(const std::size_t _index, Error&& _err) {
  return wrap_error("Failed to parse field " + std::to_string(_index) + ": ",
                    _index, std::move(_err));
}

Error make_tuple_too_many_fields_error(const std::size_t _size) {
  return Error("Expected " + std::to_string(_size) +
               " fields, but got at least one more.");
}

Error make_tuple_missing_required_error(const std::size_t _index) {
  return make_nested_error(
      _index,
      "Field " + std::to_string(_index) + " was required, but missing.");
}

Error make_tuple_default_ctor_error(const std::size_t _index,
                                    const char* _what) {
  return make_nested_error(
      _index,
      "Field " + std::to_string(_index) +
          " was missing, and its default value could not be constructed: " +
          (_what ? _what : ""));
}

Error make_stripped_view_too_many_fields_error(const std::size_t _size) {
  return Error("Expected a maximum of " + std::to_string(_size) +
               " fields, but got at least one more.");
}

Error make_default_stripped_view_too_many_fields_error(
    const std::size_t _size) {
  return Error("Expected a maximum of " + std::to_string(_size) +
               " fields, but got at least one more.");
}

Error make_tagged_union_unknown_tag_error(
    const std::string_view _discriminator_name,
    const std::string_view _disc_value, const bool _no_field_names,
    const std::string_view* _allowed_tags, const std::size_t _num_allowed) {
  std::string msg;
  msg.append("Could not parse tagged union, could not match ");
  msg.append(_discriminator_name);
  msg.append(" '");
  msg.append(_disc_value);
  msg.append("'. The following tags are allowed: ");
  for (std::size_t i = 0; i < _num_allowed; ++i) {
    if (i > 0) {
      msg.append(", ");
    }
    msg.append(_allowed_tags[i]);
  }
  const ErrorDetail::PathSegment seg =
      _no_field_names
          ? ErrorDetail::PathSegment(std::size_t{0})
          : ErrorDetail::PathSegment(std::string(_discriminator_name));
  return make_nested_error(seg, std::move(msg));
}

Error make_tagged_union_missing_discriminator_error(
    const std::string_view _discriminator_name, const bool _no_field_names) {
  std::string msg;
  msg.reserve(96 + _discriminator_name.size());
  msg.append("Could not parse tagged union: Could not find field '");
  msg.append(_discriminator_name);
  msg.append("' or type of field was not a string.");
  const ErrorDetail::PathSegment seg =
      _no_field_names
          ? ErrorDetail::PathSegment(std::size_t{0})
          : ErrorDetail::PathSegment(std::string(_discriminator_name));
  return make_nested_error(seg, std::move(msg));
}

Error make_tagged_union_alternative_error(
    const std::string_view _discriminator_name,
    const std::string_view _disc_value, Error _e) {
  std::string prefix;
  prefix.reserve(56 + _discriminator_name.size() + _disc_value.size());
  prefix.append("Could not parse tagged union with discriminator ");
  prefix.append(_discriminator_name);
  prefix.append(" '");
  prefix.append(_disc_value);
  prefix.append("': ");
  return wrap_error(prefix, std::move(_e));
}

Error make_field_variant_unknown_field_error(
    const std::string_view _disc_value) {
  std::string msg;
  msg.reserve(64 + _disc_value.size());
  msg.append("Could not parse rfl::Variant, could not match field named '");
  msg.append(_disc_value);
  msg.append("'.");
  return Error(std::move(msg));
}

Error make_field_variant_field_error(const std::string_view _disc_value,
                                     Error _e) {
  std::string prefix;
  prefix.reserve(46 + _disc_value.size());
  prefix.append("Could not parse rfl::Variant with field '");
  prefix.append(_disc_value);
  prefix.append("': ");
  return wrap_error(prefix, std::string(_disc_value), std::move(_e));
}

namespace schemaful {

Error make_union_index_out_of_bounds_error() {
  return Error("Could not parse union: Index out of bounds.");
}

}  // namespace schemaful

}  // namespace rfl::parsing

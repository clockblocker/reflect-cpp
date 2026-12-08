#ifndef RFL_PARSING_WRAPERROR_HPP_
#define RFL_PARSING_WRAPERROR_HPP_

#include <string>
#include <string_view>

#include "../Result.hpp"
#include "../common.hpp"
#include "../internal/cold.hpp"

namespace rfl::parsing {

/**
 * @brief Adds context to an error that occurred while reading a nested value.
 *
 * @param _prefix The prefix to prepend to Error::what().
 * @param _segment The path segment to prepend to each detail's path.
 * @param _err The error that occurred while reading the nested value.
 * @return The error as seen from the parent.
 */
RFL_COLD RFL_API Error wrap_error(const std::string_view _prefix,
                                  const ErrorDetail::PathSegment& _segment,
                                  Error&& _err);

/**
 * @brief Wraps an error that occurred while reading a field.
 *
 * @param _name The name of the field.
 * @param _err The error that occurred while reading the field.
 * @return The error as seen from the object containing the field.
 */
RFL_COLD RFL_API Error wrap_field_error(const std::string_view _name,
                                        Error&& _err);

/**
 * @brief Adds context to an error without changing the location at which it
 * occurred.
 *
 * @param _prefix The prefix to prepend to Error::what() and to the message of
 * any root-level detail.
 * @param _err The error to add context to.
 * @return The error with the added context.
 */
RFL_COLD RFL_API Error wrap_error(const std::string_view _prefix, Error&& _err);

/**
 * @brief Creates an error for a nested value that could not be read at all,
 * such as a missing required field or an unexpected extra field.
 *
 * @param _segment The path segment of the nested value.
 * @param _msg The error message.
 * @return The error as seen from the parent.
 */
RFL_COLD RFL_API Error make_nested_error(
    const ErrorDetail::PathSegment& _segment, std::string _msg);

}  // namespace rfl::parsing

#endif

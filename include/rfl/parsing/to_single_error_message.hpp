#ifndef RFL_PARSING_TOSINGLEERRORMESSAGE_HPP_
#define RFL_PARSING_TOSINGLEERRORMESSAGE_HPP_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "../Result.hpp"
#include "../common.hpp"
#include "../internal/cold.hpp"

namespace rfl::parsing {

inline constexpr std::size_t kDefaultMultiErrorLimit = 10U;

/**
 * @brief Combines a set of error messages to a single error message.
 *
 * @param _errors The error messages to combine.
 * @param _msg_prefix Optional prefix for the combined error message.
 * @param _err_limit The maximum number of errors to show.
 * @return The combined error message.
 */
RFL_API std::string to_single_error_message(
    std::vector<std::string> _errors,
    std::optional<std::string> _msg_prefix = std::nullopt,
    std::size_t _err_limit = kDefaultMultiErrorLimit);

/**
 * @brief Combines a set of errors to a single error.
 *
 * @param _errors The errors to combine.
 * @return An error whose message is the combined error message, as produced by
 * to_single_error_message, and whose details are the details of all errors.
 */
RFL_COLD RFL_API Error to_single_error(std::vector<Error> _errors);

}  // namespace rfl::parsing

#endif

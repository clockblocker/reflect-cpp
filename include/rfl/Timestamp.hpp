#ifndef RFL_TIMESTAMP_HPP_
#define RFL_TIMESTAMP_HPP_

#include <cstddef>
#include <cstring>
#include <ctime>
#if defined(_MSC_VER) || defined(__MINGW32__)
#include <iomanip>
#include <sstream>
#endif
#include <stdexcept>
#include <string>
#include <string_view>

#include "Literal.hpp"
#include "Result.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/exceptions.hpp"

namespace rfl {

/// For serializing and deserializing timestamps with a specific format.
/// This class wraps a std::tm structure and provides parsing/formatting
/// using a compile-time format string (strptime/strftime format).
/// Useful for handling dates and times in various formats (ISO8601, RFC3339, custom formats).
/// @tparam _format The compile-time format string (e.g., "%Y-%m-%d %H:%M:%S")
template <internal::StringLiteral _format>
class Timestamp {
  constexpr static const internal::StringLiteral format_ = _format;

 public:
  using Format = rfl::Literal<_format>;

  using ReflectionType = std::string;

  /// Default constructor - initializes with zero time.
  Timestamp() : tm_(std::tm{}) {}

  /// Constructs a timestamp from a C-string matching the format.
  /// @param _str The string to parse
  /// @throws std::runtime_error if the string doesn't match the format
  Timestamp(const char* _str) : tm_(std::tm{}) {
    if (!parse_tm(_str, tm_)) {
      RFL_THROW_OR_ABORT(std::runtime_error(make_parse_error_message(_str)));
    }
  }

  /// Constructs a timestamp from a std::string matching the format.
  /// @param _str The string to parse
  /// @throws std::runtime_error if the string doesn't match the format
  Timestamp(const std::string& _str) : tm_(std::tm{}) {
    if (!parse_tm(_str.c_str(), _str.size(), tm_)) {
      RFL_THROW_OR_ABORT(std::runtime_error(make_parse_error_message(_str)));
    }
  }

  /// Constructs a timestamp from a std::tm structure.
  /// @param _tm The time structure to wrap
  Timestamp(const std::tm& _tm) : tm_(_tm) {}

  /// Constructs a timestamp from a time_t value.
  /// @param _t The time_t value representing seconds since epoch
  Timestamp(const time_t _t) : tm_(std::tm{}) {
    auto t = _t;
#if defined(_MSC_VER) || defined(__MINGW32__)
    gmtime_s(&tm_, &t);
#else
    gmtime_r(&t, &tm_);
#endif
  }

  /// Destructor.
  ~Timestamp() = default;

  /// Returns a result containing the timestamp when successful or an Error otherwise.
  /// This is an alternative to the throwing constructor for error handling without exceptions.
  /// @param _str The string to parse in the format specified by the template parameter
  /// @return Result containing the Timestamp if parsing succeeded, or an error otherwise
  static Result<Timestamp> from_string(const char* _str) {
    std::tm tm{};
    if (parse_tm(_str, tm)) [[likely]] {
      return Timestamp(tm);
    }
    return error(make_parse_error_message(_str));
  }

  /// Returns a result containing the timestamp when successful or an Error otherwise.
  /// This is an alternative to the throwing constructor for error handling without exceptions.
  /// @param _str The string to parse in the format specified by the template parameter
  /// @return Result containing the Timestamp if parsing succeeded, or an error otherwise
  static Result<Timestamp> from_string(const std::string& _str) {
    std::tm tm{};
    if (parse_tm(_str.c_str(), _str.size(), tm)) [[likely]] {
      return Timestamp(tm);
    }
    return error(make_parse_error_message(_str));
  }

  /// Non-throwing reflection hook used during deserialization so malformed
  /// timestamps return `rfl::Error` directly without throwing/catching
  /// `std::runtime_error`.
  static Result<Timestamp> from_reflection(const std::string& _str) {
    return from_string(_str);
  }

  /// Generic factory method for creating a Timestamp from a string.
  /// Returns a result containing the timestamp when successful or an Error otherwise.
  /// @param _str The string to parse (can be const char* or std::string)
  /// @return Result containing the Timestamp if parsing succeeded, or an error otherwise
  static Result<Timestamp> make(const auto& _str) {
    return from_string(_str);
  }

  /// Returns the underlying object.
  const std::tm& get() const noexcept { return tm_; }

  /// Returns the underlying object.
  std::tm& get() noexcept { return tm_; }

  /// Returns the underlying object.
  std::tm& operator*() noexcept { return tm_; }

  /// Returns the underlying object.
  const std::tm& operator*() const noexcept { return tm_; }

  /// Returns the underlying object.
  std::tm& operator()() noexcept { return tm_; }

  /// Returns the underlying object.
  const std::tm& operator()() const noexcept { return tm_; }

  /// Pointer to the underlying object.
  /// @return Pointer to the stored std::tm
  std::tm* operator->() noexcept { return &tm_; }

  /// Pointer to the underlying object (const).
  /// @return Const pointer to the stored std::tm
  const std::tm* operator->() const noexcept { return &tm_; }

  /// Returns the underlying object.
  std::tm& value() noexcept { return tm_; }

  /// Returns the underlying object.
  const std::tm& value() const noexcept { return tm_; }

  /// Returns the underlying std::tm structure for reflection/serialization.
  /// Formats the timestamp according to the format string and returns it as a string.
  /// This method is called by the serialization framework.
  /// @return The formatted timestamp string
  ReflectionType reflection() const {
    char outstr[200];
    const std::size_t len =
        std::strftime(outstr, sizeof(outstr), format_.arr_.data(), &tm_);
    return std::string(outstr, len);
  }

  /// Expresses the underlying timestamp as a formatted string.
  /// Uses the format specified in the template parameter.
  /// @return The formatted timestamp string
  std::string str() const { return reflection(); }

  /// Accessor to the underlying std::tm structure.
  /// @return Reference to the internal std::tm
  std::tm& tm() { return tm_; }

  /// Accessor to the underlying std::tm structure (const).
  /// @return Const reference to the internal std::tm
  const std::tm& tm() const { return tm_; }

  /// Converts the timestamp to a time_t value (seconds since Unix epoch in UTC).
  /// @return The time_t representation of this timestamp
  time_t to_time_t() const {
    auto tm = tm_;
#if defined(_MSC_VER) || defined(__MINGW32__)
    return _mkgmtime(&tm);
#else
    return static_cast<time_t>(timegm(&tm) - tm_.tm_gmtoff);
#endif
  }

 private:
  static bool parse_tm(const char* _str, std::tm& _tm) noexcept {
    if (_str == nullptr) [[unlikely]] {
      return false;
    }
    const char* const r = strptime(_str, format_.arr_.data(), &_tm);
    return r != nullptr && *r == '\0';
  }

  static bool parse_tm(const char* _str, const std::size_t _len,
                       std::tm& _tm) noexcept {
    if (_str == nullptr) [[unlikely]] {
      return false;
    }
    const char* const r = strptime(_str, format_.arr_.data(), &_tm);
    return r != nullptr && *r == '\0' &&
           static_cast<std::size_t>(r - _str) == _len;
  }

  static std::string make_parse_error_message(const char* _str) {
    return make_parse_error_message(_str != nullptr ? std::string_view(_str)
                                                    : std::string_view{});
  }

  static std::string make_parse_error_message(const std::string_view _str) {
    std::string msg;
    msg.reserve(_str.size() + format_.length + 34U);
    msg += "String '";
    msg.append(_str.data(), _str.size());
    msg += "' did not match format '";
    msg.append(format_.arr_.data(), format_.length);
    msg += "'.";
    return msg;
  }

#if defined(_MSC_VER) || defined(__MINGW32__)
  // This workaround is necessary, because strptime is not available on Windows.
  static char* strptime(const char* _s, const char* _f,
                        std::tm* _tm) noexcept {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      std::istringstream input(_s);
      input.imbue(std::locale(setlocale(LC_ALL, nullptr)));
      input >> std::get_time(_tm, _f);
      if (input.fail()) {
        return nullptr;
      }
      const auto pos = input.tellg();
      if (pos == std::streampos(-1)) {
        // The stream reached EOF, so all of the input was consumed.
        return const_cast<char*>(_s + std::strlen(_s));
      }
      return const_cast<char*>(_s + static_cast<std::ptrdiff_t>(pos));
#if RFL_HAS_EXCEPTIONS
    } catch (...) {
      return nullptr;
    }
#endif
  }
#endif

 private:
  /// The underlying time stamp.
  std::tm tm_;
};

}  // namespace rfl

#endif

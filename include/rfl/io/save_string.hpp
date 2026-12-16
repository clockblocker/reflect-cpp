#ifndef RFL_IO_SAVE_STRING_HPP_
#define RFL_IO_SAVE_STRING_HPP_

#include <fstream>
#include <string>

#include "../Result.hpp"
#include "../internal/exceptions.hpp"

namespace rfl {
namespace io {

template <class T, class WriteFunction>
Result<Nothing> save_string(const std::string& _fname, const T& _obj,
                            const WriteFunction& _write) {
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    std::ofstream outfile;
    outfile.open(_fname);
    if (!outfile.is_open()) {
      return error("Unable to open file '" + _fname + "' for writing.");
    }
    _write(_obj, outfile);
    outfile.close();
    if (!outfile) {
      return error("Unable to write or close file '" + _fname + "'.");
    }
#if RFL_HAS_EXCEPTIONS
  } catch (const std::exception& e) {
    return error(e.what());
  }
#endif
  return Nothing{};
}

}  // namespace io
}  // namespace rfl

#endif

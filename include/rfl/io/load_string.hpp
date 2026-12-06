#ifndef RFL_IO_LOAD_STRING_HPP_
#define RFL_IO_LOAD_STRING_HPP_

#include <string>

#include "../Result.hpp"
#include "../common.hpp"

namespace rfl {
namespace io {

RFL_API Result<std::string> load_string(const std::string& _fname);

}  // namespace io
}  // namespace rfl

#endif

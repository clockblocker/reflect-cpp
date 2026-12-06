#ifndef RFL_IO_LOAD_BYTES_HPP_
#define RFL_IO_LOAD_BYTES_HPP_

#include <string>
#include <vector>

#include "../Result.hpp"
#include "../common.hpp"

namespace rfl {
namespace io {

RFL_API Result<std::vector<char>> load_bytes(const std::string& _fname);

}  // namespace io
}  // namespace rfl

#endif

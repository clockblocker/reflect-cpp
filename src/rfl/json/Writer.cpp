#include "rfl/json/Writer.hpp"

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "rfl/thirdparty/yyjson.h"
#endif
#include "rfl/json/internal/DirectJsonUtf8.hpp"

namespace rfl::json {

Writer::Writer(unsigned flags) {
  if (flags & ~(YYJSON_WRITE_PRETTY | YYJSON_WRITE_PRETTY_TWO_SPACES))
    throw std::invalid_argument("Unsupported direct JSON write flags.");
  if (flags & YYJSON_WRITE_PRETTY_TWO_SPACES)
    spaces_ = 2;
  else if (flags & YYJSON_WRITE_PRETTY)
    spaces_ = 4;
}

void Writer::open(char c) const {
  out_ += c;
  ++depth_;
}
void Writer::close(char c, bool empty) const {
  --depth_;
  if (!empty) indent();
  out_ += c;
}
void Writer::indent() const {
  if (spaces_) {
    out_ += '\n';
    out_.append(depth_ * spaces_, ' ');
  }
}
void Writer::separate(bool& empty) const {
  if (!std::exchange(empty, false)) out_ += ',';
  indent();
}
void Writer::key(std::string_view name, OutputObjectType* p) const {
  separate(p->empty);
  quote(name);
  out_ += spaces_ ? ": " : ":";
}
void Writer::quote(std::string_view value) const {
  out_ += '"';
  while (!value.empty()) {
    char buf[512];
    const auto copy = internal::utf8_simd::copy_json_str_utf8_escaped(
        buf, sizeof(buf), value.data(), value.size());
    if (!copy.valid || !copy.src_consumed)
      throw std::runtime_error("Invalid UTF-8 in JSON string.");
    out_.append(buf, copy.dst_written);
    value.remove_prefix(copy.src_consumed);
  }
  out_ += '"';
}
void Writer::number(double value) const {
  // Retain the queue's shortest round-trip spelling without a document.
  yyjson_val scalar{};
  yyjson_set_real(&scalar, value);
  char buf[64];
  const auto end = yyjson_write_number(&scalar, buf);
  if (!end) throw std::runtime_error("Cannot encode a nonfinite JSON number.");
  out_.append(buf, end);
}
}  // namespace rfl::json

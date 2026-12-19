// Standalone C++ contract compatibility checker CLI using `<rfl/rpc/compat.hpp>`.
//
// Includes ONLY `<rfl/rpc/compat.hpp>` (no Router, no JSON Schema generator, no
// external scripting runtime). Exit codes:
//   0 — candidate manifest is backwards-compatible with baseline
//   1 — one or more breaking or review compatibility issues detected
//   2 — usage, file I/O, or malformed manifest error

#include <cstdio>
#include <fstream>
#include <rfl/rpc/compat.hpp>
#include <sstream>
#include <string>

namespace {

bool read_file_text(const char* _path, std::string& _out) {
  std::ifstream in(_path, std::ios::binary);
  if (!in) {
    return false;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  _out = ss.str();
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr,
                 "Usage: %s <baseline-manifest.json> <candidate-manifest.json>\n",
                 argv[0]);
    return 2;
  }

  std::string before_json;
  std::string after_json;
  if (!read_file_text(argv[1], before_json)) {
    std::fprintf(stderr, "Failed to read baseline manifest: %s\n", argv[1]);
    return 2;
  }
  if (!read_file_text(argv[2], after_json)) {
    std::fprintf(stderr, "Failed to read candidate manifest: %s\n", argv[2]);
    return 2;
  }

  const auto report =
      rfl::rpc::check_manifest_compatibility(before_json, after_json);
  if (!report) {
    std::fprintf(stderr, "Manifest error: %s\n", report.error().what().c_str());
    return 2;
  }

  if (!report->ok()) {
    const std::string formatted = report->format();
    std::fwrite(formatted.data(), 1, formatted.size(), stderr);
    std::fputc('\n', stderr);
    return 1;
  }

  return 0;
}

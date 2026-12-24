#include <cstddef>
#include <iostream>
#include <optional>
#include <rfl/Bytestring.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/effect_typescript.hpp>
#include <string>
#include <string_view>

#ifdef REFLECTCPP_NATIVE_MSGPACK
#include <rfl/rpc/effect_msgpack.hpp>
#include <rfl/rpc/msgpack.hpp>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#endif

struct ReadRequest {
  int frame_id;
  rfl::Bytestring mask;
};
struct Frame {
  rfl::Bytestring terrain;
  std::optional<std::string> label;
};
struct MissingFrame {
  int frame_id;
};

using ReadFrame = rfl::rpc::Procedure<"ReadFrame", ReadRequest, Frame,
                                      MissingFrame, rfl::rpc::InvalidParams>;
using GetStatus = rfl::rpc::Procedure<"GetStatus", rfl::Nothing, bool>;
using Watch = rfl::rpc::StreamProcedure<"Watch", rfl::Nothing, Frame>;
using API = rfl::rpc::Group<ReadFrame, GetStatus, Watch>;

int main(int argc, char** argv) {
  if (argc == 2) {
    auto result =
        rfl::rpc::effect::generate_typescript<API, rfl::SnakeCaseToCamelCase>(
            argv[1], {.msgpack = true});
    if (!result) std::cerr << result.error().what() << '\n';
    return result ? 0 : 1;
  }
#ifdef REFLECTCPP_NATIVE_MSGPACK
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  rfl::rpc::MsgPackRouter<rfl::SnakeCaseToCamelCase> router;
#else
  rfl::rpc::Router<rfl::SnakeCaseToCamelCase> router;
#endif
  router
      .add<ReadFrame>([](const ReadRequest& req) -> ReadFrame::OutcomeType {
        if (req.frame_id < 0) return MissingFrame{req.frame_id};
        return Frame{req.mask, std::nullopt};
      })
      .add<GetStatus>([] { return true; })
      .add_stream<Watch>(
          [](auto& sink) { sink.emit(Frame{{std::byte{0xff}}, "last"}); });

#ifdef REFLECTCPP_NATIVE_MSGPACK
  rfl::rpc::effect::msgpack::StreamDecoder decoder;
  // Exercise arbitrary frame boundaries, even within a binary field.
  char c;
  while (std::cin.get(c)) {
    const auto result = decoder.feed_and_dispatch(
        std::string_view(&c, 1), router, [](const rfl::Bytestring& bytes) {
          std::cout
              .write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()))
              .flush();
        });
    if (!result) {
      std::cerr << result.error().what() << '\n';
      return 1;
    }
  }
  return std::cin.bad() || decoder.buffered_size() != 0;
#else
  std::string line;
  while (std::getline(std::cin, line)) {
    rfl::rpc::effect::json::handle_frame(line, router, [](const auto& reply) {
      std::cout << reply << '\n' << std::flush;
    });
  }
  return std::cin.bad();
#endif
}

#pragma once
#include <rfl/json.hpp>
#include <array>
#include <fstream>
#include <optional>
#include <string>
#include <vector>
namespace sample {
using Pair=std::array<double,2>;
using Data=std::vector<Pair>;
struct Note { int n; };
struct Mixed { Data samples; std::optional<Note> note; };
struct Plain { Data samples; };
struct Seed { int n=hit(); static int hit(); };
inline int initializers=0, notes=0;
inline int Seed::hit(){++initializers;return 3;}
inline std::string input(std::string file) {
  std::ifstream in(file,std::ios::binary);
  if (!in) throw std::runtime_error(file);
  return {std::istreambuf_iterator<char>(in),{}};
}
}
namespace rfl::parsing {
template<class R,class W,class P>
struct Parser<R,W,sample::Note,P> {
  static Result<sample::Note> read(const R& reader,const typename R::InputVarType& token) {
#ifdef PROBE
    ++sample::notes;
#endif
    auto n=reader.template to_basic_type<int>(token);
    if(!n) return error(n.error());
    if(*n==-999) return error("note rejected");
    if(*n==-998) throw std::runtime_error("throwing note");
    return sample::Note{*n};
  }
};
}

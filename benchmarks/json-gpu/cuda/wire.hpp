#pragma once
// No CUDA headers or C++ library needed by the device compiler.
// Positions are local to a row. Its final byte is ',' or the outer ']'.
struct Micro {
  unsigned x, y;
};
struct Masks {
  unsigned punctuation, quotes, slashes;
};
static_assert(sizeof(Micro) == 8 && sizeof(Masks) == 12);
constexpr unsigned stride = 24;
#ifdef __CUDA_ARCH__
#define WIRE __attribute__((device)) inline
#else
#define WIRE inline
#endif
WIRE constexpr char pattern(unsigned i) {
  return "[-ddd.dddddd,dd.dddddd],"[i];
}
WIRE bool decode(const char *p, bool last, Micro &out) {
  unsigned x = 0, y = 0;
  bool ok = p[2] != '0' && p[13] != '0';
#pragma unroll
  for (unsigned j = 0; j < stride; ++j) {
    if (pattern(j) == 'd') {
      unsigned d = unsigned(p[j] - '0');
      ok &= d < 10;
      if (j < 12)
        x = 10 * x + d;
      else
        y = 10 * y + d;
    } else
      ok &= p[j] == (last && j == 23 ? ']' : pattern(j));
  }
  out = {x, y};
  return ok;
}
#undef WIRE

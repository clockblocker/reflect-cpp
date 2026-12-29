#include "wire.hpp"
#define KERNEL extern "C" __attribute__((global))
#define DEVICE __attribute__((device)) inline
DEVICE unsigned tid() {
  unsigned t, b;
  asm("mov.u32 %0, %%tid.x;" : "=r"(t));
  asm("mov.u32 %0, %%ctaid.x;" : "=r"(b));
  return b * 256 + t;
}
DEVICE unsigned ballot(int condition) {
  unsigned bits;
  asm volatile("{ .reg .pred p; setp.ne.s32 p,%1,0; vote.sync.ballot.b32 "
               "%0,p,0xffffffff; }"
               : "=r"(bits)
               : "r"(condition));
  return bits;
}
// One ballot per predicate per warp. The CPU resolves quote state between
// words from quotes and escapes, including across warp and CTA boundaries.
KERNEL void index_json(const char *text, unsigned bytes, Masks *out) {
  unsigned i = tid();
  char c = i < bytes ? text[i] : 0;
  Masks m{ballot(c == '[' || c == ']' || c == '{' || c == '}' || c == ',' ||
                 c == ':'),
          ballot(c == '"'), ballot(c == '\\')};
  if (!(i & 31) && i < bytes)
    out[i / 32] = m;
}
// No data-dependent scatter. A single status word trails the column.
KERNEL void extract(const char *text, unsigned n, Micro *out) {
  unsigned i = tid();
  if (i >= n)
    return;
  Micro value;
  bool ok = decode(text + 1 + i * stride, i == n - 1, value);
  if (!ok) {
    unsigned *failure = reinterpret_cast<unsigned *>(out + n);
    asm volatile("red.global.or.b32 [%0], 1;" ::"l"(failure) : "memory");
  }
  out[i] = value;
}

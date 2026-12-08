#ifndef RFL_INTERNAL_NOINLINE_HPP_
#define RFL_INTERNAL_NOINLINE_HPP_

#if defined(_MSC_VER)
#define RFL_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define RFL_NOINLINE __attribute__((noinline))
#else
#define RFL_NOINLINE
#endif

#endif

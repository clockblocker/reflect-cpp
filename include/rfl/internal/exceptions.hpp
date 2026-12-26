#ifndef RFL_INTERNAL_EXCEPTIONS_HPP_
#define RFL_INTERNAL_EXCEPTIONS_HPP_

#include <cstdlib>

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
#define RFL_HAS_EXCEPTIONS 1
#else
#define RFL_HAS_EXCEPTIONS 0
#endif

#if RFL_HAS_EXCEPTIONS
#define RFL_THROW_OR_ABORT(ex) throw(ex)
#else
#define RFL_THROW_OR_ABORT(ex) std::abort()
#endif

#endif

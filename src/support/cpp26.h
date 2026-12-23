#ifndef DOBBY_SUPPORT_CPP26_H
#define DOBBY_SUPPORT_CPP26_H

// C++26 is adopted opportunistically, never required. Every feature is
// detected here and keeps a C++23 fallback, so the library still compiles with
// the documented NDK minimum. Nothing in this header may be used from
// include/dobby.h: the public API stays plain C.
//
// Rules (see docs/modern-cpp.md):
// - detect with a feature-test macro or __has_cpp_attribute, never with a
//   compiler version;
// - keep the fallback semantics identical; only the optimization hint may
//   differ;
// - remove the branch once the minimum toolchain provides the feature.

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(assume) >= 202207L
#define DOBBY_HAS_ASSUME 1
#endif
#endif

// [[assume(expr)]] tells the optimizer that expr is always true. A false
// promise is undefined behavior, so only use it for invariants that are
// already preconditions of the surrounding code (checked sizes, guaranteed
// alignment). expr must be free of side effects.
#ifdef DOBBY_HAS_ASSUME
#define DOBBY_ASSUME(expr) [[assume(expr)]]
#elif defined(__clang__)
#define DOBBY_ASSUME(expr) __builtin_assume(expr)
#else
#define DOBBY_ASSUME(expr) ((void)(expr))
#endif

#endif
// MIT License
// Copyright (c) 2026 qmcpackc developers
#pragma once

// Check macros for the C++ unit tests. Header-only; each test is one
// translation unit and returns finish() from main.

#include <cmath>
#include <cstdio>
#include <exception>
#include <string>

namespace testing {

inline int g_failures = 0;

inline int finish(const char *name) {
  if (g_failures != 0) {
    std::fprintf(stderr, "%s: %d check(s) failed\n", name, g_failures);
    return 1;
  }
  std::printf("%s: ok\n", name);
  return 0;
}

inline bool withinAbs(double a, double b, double tol) {
  return std::fabs(a - b) <= tol;
}

inline bool withinRel(double a, double b, double rel) {
  return std::fabs(a - b) <= rel * std::fabs(b);
}

/// True when @p body throws an E whose what() holds @p needle.
template <typename E, typename F>
bool throwsWith(F &&body, const std::string &needle, std::string &seen) {
  try {
    body();
  } catch (const E &e) {
    seen = e.what();
    return seen.find(needle) != std::string::npos;
  } catch (const std::exception &e) {
    seen = std::string("another exception type: ") + e.what();
    return false;
  }
  seen = "nothing was thrown";
  return false;
}

} // namespace testing

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++testing::g_failures;                                                   \
    }                                                                          \
  } while (0)

#define CHECK_ABS(a, b, tol)                                                   \
  do {                                                                         \
    const double check_a_ = (a), check_b_ = (b);                               \
    if (!testing::withinAbs(check_a_, check_b_, (tol))) {                      \
      std::fprintf(stderr, "%s:%d: CHECK_ABS failed: %s = %.17g, %s = %.17g\n", \
                   __FILE__, __LINE__, #a, check_a_, #b, check_b_);            \
      ++testing::g_failures;                                                   \
    }                                                                          \
  } while (0)

#define CHECK_REL(a, b, rel)                                                   \
  do {                                                                         \
    const double check_a_ = (a), check_b_ = (b);                               \
    if (!testing::withinRel(check_a_, check_b_, (rel))) {                      \
      std::fprintf(stderr, "%s:%d: CHECK_REL failed: %s = %.17g, %s = %.17g\n", \
                   __FILE__, __LINE__, #a, check_a_, #b, check_b_);            \
      ++testing::g_failures;                                                   \
    }                                                                          \
  } while (0)

#define CHECK_THROWS(type, expr, needle)                                       \
  do {                                                                         \
    std::string check_seen_;                                                   \
    if (!testing::throwsWith<type>([&]() { (void)(expr); }, (needle),          \
                                   check_seen_)) {                             \
      std::fprintf(stderr,                                                     \
                   "%s:%d: CHECK_THROWS failed: %s\n  wanted '%s', saw: %s\n", \
                   __FILE__, __LINE__, #expr, std::string(needle).c_str(),     \
                   check_seen_.c_str());                                       \
      ++testing::g_failures;                                                   \
    }                                                                          \
  } while (0)

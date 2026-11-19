#pragma once

#include <cstdio>
#include <cstdlib>

// Unlike assert(0), stays active in release builds: reaching it means an
// unsupported or malformed input, and continuing would be undefined behavior.
[[noreturn]] inline void
dxmt_unreachable(const char *msg, const char *file, int line) {
  std::fprintf(stderr, "DXMT: unreachable reached: %s (%s:%d)\n", msg, file, line);
  std::abort();
}

#define DXMT_UNREACHABLE(msg) ::dxmt_unreachable(msg, __FILE__, __LINE__)

#pragma once

#include "dxmt_statistics.hpp"
#include <atomic>
#include <cstdint>

namespace dxmt {

/* Shader and pipeline compile activity from any thread; PresentBoundary moves it into the
   presented frame's statistics. Waits are time a draw/dispatch blocked on an unfinished PSO. */
struct CompileCounters {
  std::atomic<uint64_t> pso_waits{0}, pso_wait_ns{0}, pso_compiled{0}, pso_compile_ns{0};
  std::atomic<uint64_t> shader_compiled{0}, shader_cache_hits{0}, shader_compile_ns{0};
};
extern CompileCounters g_compile_counters;

inline uint64_t
compile_ns_since(clock::time_point t0) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - t0).count();
}

} // namespace dxmt

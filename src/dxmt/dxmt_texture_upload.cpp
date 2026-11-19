#include "dxmt_texture_upload.hpp"
#include "dxmt_format.hpp"
#include "log/log.hpp"
#include "util_env.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <limits>
#include <mutex>
#include <memory>

namespace dxmt::texture_upload {
namespace {
constexpr unsigned kShards = 16, kFormats = 256;
constexpr unsigned kSelections = unsigned(Selection::Count), kMetrics = unsigned(Metric::Count);
struct Counter {
  std::atomic<uint64_t> count{0}, total{0}, maximum{0};
};
struct alignas(128) Shard {
  Counter metrics[kMetrics];
  Counter selections[kFormats][kSelections];
};
struct State {
  bool shared = false, timing = false, uncompressed_private = false;
  std::atomic<unsigned> next_shard{0};
  std::atomic<uint64_t> next_report{0};
  std::mutex report_mutex;
  std::unique_ptr<Shard[]> shards;
  uint64_t last_count[kFormats][kSelections]{};
  State() {
    auto mode = env::getEnvVar("DXMT_TEXTURE_UPLOAD");
    timing = env::getEnvVar("DXMT_TEXTURE_UPLOAD_STATS") == "1";
    uncompressed_private = env::getEnvVar("DXMT_UNCOMPRESSED_TO_PRIVATE") != "0";
#if defined(__APPLE__) && defined(__aarch64__)
    shared = mode.empty() || mode == "shared";
#endif
    // Counters and the periodic snapshot exist only with DXMT_TEXTURE_UPLOAD_STATS=1.
    if (timing) shards = std::make_unique<Shard[]>(kShards);
    if (!mode.empty() && mode != "private" && mode != "shared")
      WARN("Texture upload: unknown mode '", mode, "'; using staged-private");
    WARN("Texture upload mode=", shared ? "direct-shared" : "staged-private",
         " uncompressed=", uncompressed_private ? "private" : "same", " stats=", timing);
  }
};
State &state() {
  // Device teardown can report after other function-local statics have gone away.
  static State *s = new State;
  return *s;
}
Shard &shard() {
  static thread_local unsigned index = state().next_shard.fetch_add(1, std::memory_order_relaxed) % kShards;
  return state().shards[index];
}
uint64_t now() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}
void add(Counter &c, uint64_t value) {
  c.count.fetch_add(1, std::memory_order_relaxed);
  c.total.fetch_add(value, std::memory_order_relaxed);
  auto maximum = c.maximum.load(std::memory_order_relaxed);
  while (maximum < value && !c.maximum.compare_exchange_weak(maximum, value, std::memory_order_relaxed)) {}
}
constexpr const char *selection_names[] = {
  "eligible-private", "direct-shared", "platform", "dimension", "usage", "cpu-access", "binding", "misc",
  "format", "initial-data", "pitch", "allocation", "views", "uncompressed"
};
constexpr const char *metric_names[] = {
  "allocate-private", "allocate-shared", "allocate-managed", "allocation-failure",
  "direct-chain", "replace-region", "staging-allocate", "staging-copy", "initializer-lock-wait", "initializer-lock-hold",
  "flush-lock-wait", "flush-lock-hold", "throttle-submit", "throttle-event-wait", "lazy-view", "render-dependency"
};
static_assert(std::size(selection_names) == kSelections && std::size(metric_names) == kMetrics);
}

bool directShared() { return state().shared; }
bool uncompressedPrivate() { return state().uncompressed_private; }
bool diagnostics() { return state().timing; }
uint64_t timestamp() { return diagnostics() ? now() : 0; }
void elapsed(Metric metric, uint64_t start) {
  if (start) add(shard().metrics[unsigned(metric)], now() - start);
}
void count(Metric metric) {
  if (diagnostics()) add(shard().metrics[unsigned(metric)], 0);
}
void select(Selection selection, uint32_t format, uint64_t bytes) {
  if (diagnostics())
    add(shard().selections[std::min(format, kFormats - 1)][unsigned(selection)], bytes);
}
uint64_t logicalBytes(const WMTTextureInfo &info) {
  const bool bc = IsBlockCompressionFormat(info.pixel_format);
  const uint64_t texel = MTLGetTexelSize(info.pixel_format);
  uint64_t total = 0;
  for (unsigned level = 0; level < info.mipmap_level_count; ++level) {
    uint64_t w = std::max(1u, info.width >> level), h = std::max(1u, info.height >> level);
    const uint64_t d = std::max(1u, info.depth >> level);
    if (bc) { w = (w + 3) / 4; h = (h + 3) / 4; }
    uint64_t bytes = texel;
    for (uint64_t factor : {w, h, d, uint64_t(info.array_length), uint64_t(info.sample_count),
                           uint64_t(info.type == WMTTextureTypeCube || info.type == WMTTextureTypeCubeArray ? 6 : 1)}) {
      if (factor && bytes > std::numeric_limits<uint64_t>::max() / factor) return 0;
      bytes *= factor;
    }
    if (total > std::numeric_limits<uint64_t>::max() - bytes) return 0;
    total += bytes;
  }
  return total;
}
bool report(uint64_t frame, bool final) {
  auto &s = state();
  if (!s.timing) return false;
  auto t = now(), next = s.next_report.load(std::memory_order_relaxed);
  if (!final && (t < next || !s.next_report.compare_exchange_strong(next, t + 5000000000ull))) return false;
  std::lock_guard lock(s.report_mutex);
  WARN("Texture upload snapshot frame=", frame, " monotonic_ns=", t, " final=", final);
  for (unsigned f = 0; f < kFormats; ++f) for (unsigned r = 0; r < kSelections; ++r) {
    uint64_t n = 0, bytes = 0;
    for (unsigned i = 0; i < kShards; ++i) {
      auto &sh = s.shards[i];
      n += sh.selections[f][r].count.load(std::memory_order_relaxed);
      bytes += sh.selections[f][r].total.load(std::memory_order_relaxed);
    }
    if (n && (final || n != s.last_count[f][r]))
      WARN("Texture upload selection format=", f, " reason=", selection_names[r], " count=", n, " logical_bytes=", bytes);
    s.last_count[f][r] = n;
  }
  if (s.timing) for (unsigned m = 0; m < kMetrics; ++m) {
    uint64_t n = 0, total = 0, maximum = 0;
    for (unsigned i = 0; i < kShards; ++i) {
      auto &sh = s.shards[i];
      auto &c = sh.metrics[m];
      n += c.count.load(std::memory_order_relaxed);
      total += c.total.load(std::memory_order_relaxed);
      maximum = std::max(maximum, c.maximum.load(std::memory_order_relaxed));
    }
    if (n) WARN("Texture upload metric=", metric_names[m], " count=", n, " total_ns=", total, " max_ns=", maximum);
  }
  return true;
}
} // namespace dxmt::texture_upload

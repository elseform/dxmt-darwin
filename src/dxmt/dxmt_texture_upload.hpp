#pragma once

#include "Metal.hpp"
#include <cstdint>

namespace dxmt::texture_upload {

enum class Selection {
  Private, Shared, Platform, Dimension, Usage, CpuAccess, Binding, Misc,
  Format, InitialData, Pitch, Allocation, Views, Uncompressed, Count
};

enum class Metric {
  AllocatePrivate, AllocateShared, AllocateManaged, AllocationFailure,
  DirectChain, ReplaceRegion, StagingAllocate, StagingCopy, LockWait, LockHold,
  FlushWaitLock, FlushHold, ThrottleSubmit, ThrottleWait, View,
  RenderDependency, Count
};

bool directShared();
// DXMT_UNCOMPRESSED_TO_PRIVATE=1: only BC textures take the direct-shared path.
bool uncompressedPrivate();
bool diagnostics();
uint64_t timestamp(); // zero when timing is disabled
void elapsed(Metric metric, uint64_t start);
void count(Metric metric);
void select(Selection selection, uint32_t format, uint64_t bytes);
uint64_t logicalBytes(const WMTTextureInfo &info);
bool report(uint64_t frame, bool final = false);

class Timer {
public:
  explicit Timer(Metric metric) : metric_(metric), start_(timestamp()) {}
  ~Timer() { elapsed(metric_, start_); }
private:
  Metric metric_;
  uint64_t start_;
};

} // namespace dxmt::texture_upload

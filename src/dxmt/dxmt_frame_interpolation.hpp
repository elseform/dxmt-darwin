#pragma once

#ifdef __APPLE__
#include "Metal.hpp"
#include "frame_interpolation.h"
#include "rc/util_rc_ptr.hpp"
#include <array>
#include <atomic>
#include <memory>
#include <mutex>

namespace dxmt {

enum class FrameInterpolationPhase : uint32_t { Idle, Queued, Warming, Completed, Failed, Canceled };

struct FrameInterpolationStatus {
  uint64_t generation = 0, queued_frame = 0;
  uint64_t completed_generation = 0, completed_frame = 0;
  uint64_t failed_generation = 0, failed_frame = 0, error = 0;
  uint32_t pending = 0;
  FrameInterpolationPhase phase = FrameInterpolationPhase::Idle;
  bool ready = false;
};

struct FrameInterpolationState {
  std::mutex mutex;
  FrameInterpolationStatus status;
  uint32_t consecutive = 0;
};

class FrameInterpolator {
public:
  FrameInterpolator(WMT::Device device, const WMTFrameInterpolationInfo &info)
      : info_(info), interpolator_(WMTFrameInterpolationCreate(device, &info_, &usage_)) {
    if (interpolator_)
      for (auto &fence : fences_) fence = device.newFence();
  }

  void incRef() { refs_.fetch_add(1, std::memory_order_relaxed); }
  void decRef() {
    if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
  }
  WMT::Object interpolator() const { return interpolator_; }
  const WMTFrameInterpolationUsage &usage() const { return usage_; }
  WMT::Fence fence(uint64_t sequence) const { return fences_[sequence % fences_.size()]; }
  bool matches(const WMTFrameInterpolationInfo &i) const {
    return i.color_format == info_.color_format && i.output_format == info_.output_format &&
      i.depth_format == info_.depth_format && i.motion_format == info_.motion_format &&
      i.ui_format == info_.ui_format && i.input_width == info_.input_width &&
      i.input_height == info_.input_height && i.output_width == info_.output_width &&
      i.output_height == info_.output_height && i.scaler == info_.scaler;
  }

private:
  std::atomic<uint32_t> refs_{0};
  WMTFrameInterpolationInfo info_{};
  WMTFrameInterpolationUsage usage_{};
  WMT::Reference<WMT::Object> interpolator_;
  std::array<WMT::Reference<WMT::Fence>, 32> fences_;
};

// Published by the D3D context into its command stream, then owned by the Metal
// completion block. The native texture snapshots survive encoder-arena reuse.
struct FrameInterpolationTicket {
  std::shared_ptr<FrameInterpolationState> state;
  Rc<FrameInterpolator> interpolator;
  std::array<WMT::Reference<WMT::Texture>, 6> resources;
  uint64_t generation = 0, frame = 0;
  std::atomic<bool> finished{false};

  ~FrameInterpolationTicket() { finish(false, 0, true); }

  void finish(bool success, uint64_t error, bool canceled = false) {
    if (finished.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard lock(state->mutex);
    auto &s = state->status;
    if (s.pending) --s.pending;
    if (success) {
      if (generation > s.completed_generation ||
          (generation == s.completed_generation && frame > s.completed_frame)) {
        s.completed_generation = generation;
        s.completed_frame = frame;
      }
    } else {
      if (generation > s.failed_generation ||
          (generation == s.failed_generation && frame > s.failed_frame)) {
        s.failed_generation = generation;
        s.failed_frame = frame;
        s.error = error;
      }
      if (s.generation == generation) {
        state->consecutive = 0;
        s.ready = false;
        s.phase = canceled ? FrameInterpolationPhase::Canceled : FrameInterpolationPhase::Failed;
      }
    }
    if (s.generation == generation && s.queued_frame == frame && s.failed_generation != generation) {
      s.phase = success ? FrameInterpolationPhase::Completed :
        canceled ? FrameInterpolationPhase::Canceled : FrameInterpolationPhase::Failed;
      if (!success) s.ready = false;
    }
  }

  static void completed(void *context, bool success, uint64_t error) {
    auto &ticket = *static_cast<std::shared_ptr<FrameInterpolationTicket> *>(context);
    ticket->finish(success, error);
  }
  static void release(void *context) {
    delete static_cast<std::shared_ptr<FrameInterpolationTicket> *>(context);
  }
};

} // namespace dxmt
#endif

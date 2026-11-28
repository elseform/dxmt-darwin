#pragma once
#include "Metal.hpp"
#include "dxmt_command.hpp"
#include "dxmt_texture.hpp"
#include "rc/util_rc.hpp"
#include "util_cpu_fence.hpp"
#include "winemetal.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#ifdef __APPLE__
#include "frame_present.h"
#include "dxmt_frame_interpolation.hpp"
#endif

namespace dxmt {

struct DXMTPresentMetadata {
  float edr_scale;
  float max_content_luminance;
  float max_display_luminance;
};

constexpr uint32_t DXMT_GAMMA_CP_COUNT = 1024;

struct DXMTGammaRamp {
  float red[DXMT_GAMMA_CP_COUNT];
  float green[DXMT_GAMMA_CP_COUNT];
  float blue[DXMT_GAMMA_CP_COUNT];
  uint64_t version;
};

#ifdef __APPLE__
struct FrameGenerationPresent {
  // First member retires last, after native snapshots and admission ownership.
  CpuFenceSignal latency;
  WMT::Reference<WMT::Object> state;
  std::array<Rc<Texture>, 2> textures;
  std::array<WMT::Reference<WMT::Texture>, 2> snapshots;
  std::shared_ptr<FrameInterpolationState> interpolation;
  uint64_t generation = 0, frame = 0;
  double delta = 0;
  bool active = false, scheduled = false, admitted = false;
  ~FrameGenerationPresent() {
    if (admitted && !scheduled) WMTFramePresentCancel(state, generation, frame, 2);
  }
  static bool valid(void *p) {
    auto &self = **static_cast<std::shared_ptr<FrameGenerationPresent> *>(p);
    std::lock_guard lock(self.interpolation->mutex);
    const auto &s = self.interpolation->status;
    // Called only after the containing command buffer completes. The status
    // completion handler may run later; queued identity plus encoding failure
    // state avoids mistaking callback order for an unavailable output.
    return s.generation == self.generation && s.failed_generation != self.generation && s.ready &&
      s.queued_frame >= self.frame;
  }
  static void release(void *p) { delete static_cast<std::shared_ptr<FrameGenerationPresent> *>(p); }
};
#endif

class Presenter : public RcObject {
public:
  Presenter(
      WMT::Device device, WMT::MetalLayer layer, InternalCommandLibrary &lib, float scale_factor, uint8_t sample_count,
      bool default_display_sync = false
  );
  ~Presenter();

#ifdef __APPLE__
  WMT::Object framePresentState() { return frame_present_state_; }
  void deferFrameGeneration(WMT::CommandBuffer source, std::shared_ptr<FrameGenerationPresent> pair,
      DXMTPresentMetadata metadata, double minimum);
  void observe(WMT::MetalDrawable drawable, uint64_t frame) { WMTFramePresentObserve(frame_present_state_, drawable, frame); }
#endif
  bool changeDisplaySync(bool enabled);

  bool canAsyncPresent() const {
    return !display_sync_enabled_.load(std::memory_order_acquire) && sample_count_ == 1;
  }
  WMT::Reference<WMT::Texture> acquireAsyncSnapshot(WMT::Texture backbuffer);
  void submitAsyncPresent(WMT::Reference<WMT::Texture> snapshot, DXMTPresentMetadata metadata, double after, uint64_t frame_id);
  void cancelAsyncPresent(WMT::Reference<WMT::Texture> snapshot);
  void waitForAsyncPresents();

  bool changeLayerProperties(
      WMTPixelFormat format, WMTColorSpace colorspace, double width, double height, uint8_t sample_count
  );

  bool changeLayerColorSpace(WMTColorSpace colorspace);

  void changeHDRMetadata(const WMTHDRMetadata *metadata);

  void changeGammaRamp(const DXMTGammaRamp *gamma_ramp);

  class PresentState {
  public:
    DXMTPresentMetadata metadata;
    uint64_t frame_id;
    Presenter *presenter;
    PresentState(DXMTPresentMetadata metadata, uint64_t frame_id, Presenter *presenter) :
        metadata(metadata),
        frame_id(frame_id),
        presenter(presenter) {}
    PresentState(const PresentState &copy) = delete;
    PresentState(PresentState &&move)  {
      metadata = move.metadata;
      frame_id = move.frame_id;
      presenter = move.presenter;
      move.presenter = nullptr;
    };
    ~PresentState() {
      if (presenter) {
        presenter->frame_presented_.signal(frame_id);
        presenter = nullptr;
      }
    };
  };

  PresentState synchronizeLayerProperties();

  WMT::MetalDrawable encodeCommands(
      WMT::CommandBuffer cmdbuf, WMT::Texture backbuffer, DXMTPresentMetadata metadata,
      std::function<void(WMT::RenderCommandEncoder)> &&wait_fences,
      std::function<void(WMT::RenderCommandEncoder)> &&update_fences
  );

private:
  void buildRenderPipelineState(bool is_pq, bool with_hdr_metadata, bool is_ms, bool gamma_enable);

#ifdef __APPLE__
  WMT::Reference<WMT::Object> frame_present_state_{WMTFramePresentCreate()};
#endif
  WMT::Device device_;
  WMT::MetalLayer layer_;
  InternalCommandLibrary &lib_;
  WMTLayerProps layer_props_;
  uint32_t sample_count_;
  WMTColorSpace colorspace_ = WMTColorSpaceSRGB;
  WMTHDRMetadata hdr_metadata_;
  bool has_hdr_metadata_ = false;
  WMTPixelFormat source_format_ = WMTPixelFormatInvalid;
  uint64_t display_setting_version_ = 0;
  WMTColorSpace display_colorspace_ = WMTColorSpaceSRGB;
  WMTHDRMetadata display_hdr_metadata_;
  WMTEDRValue display_edr_value_{0.0, 1.0};
  uint64_t gamma_version_ = 0;
  std::array<float, DXMT_GAMMA_CP_COUNT * 4> gamma_lut_rgba_;
  WMT::Reference<WMT::Texture> gamma_lut_texture_;
  WMT::Reference<WMT::RenderPipelineState> present_blit_;
  WMT::Reference<WMT::RenderPipelineState> present_scale_;
  std::atomic_flag pso_valid = 0;
  uint64_t frame_requested_ = 0;
  CpuFence frame_presented_ = 0;

  struct AsyncPresentJob {
    WMT::Reference<WMT::Texture> snapshot;
    DXMTPresentMetadata metadata{};
    double after = 0.0;
    uint64_t frame_id = 0;
  };
  void asyncPresentLoop();
  void recycleSnapshotLocked(WMT::Reference<WMT::Texture> &&tex);

  std::atomic_bool display_sync_enabled_{false};
  std::mutex async_mutex_;
  std::condition_variable async_cv_;
  WMT::Reference<WMT::CommandQueue> present_queue_;
  std::vector<WMT::Reference<WMT::Texture>> snapshot_pool_;
  uint64_t snapshot_width_ = 0;
  uint64_t snapshot_height_ = 0;
  WMTPixelFormat snapshot_format_ = WMTPixelFormatInvalid;
  std::optional<AsyncPresentJob> pending_present_;
  bool present_active_ = false;
  size_t async_present_outstanding_ = 0;
  bool async_stopping_ = false;
  std::thread async_present_thread_;
};

struct AsyncPresentTask {
  Rc<Presenter> presenter;
  WMT::Reference<WMT::Texture> snapshot;
  DXMTPresentMetadata metadata{};
  double after = 0.0;
  uint64_t frame_id = 0;

  AsyncPresentTask() = default;
  AsyncPresentTask(
      Rc<Presenter> presenter, WMT::Reference<WMT::Texture> snapshot, DXMTPresentMetadata metadata,
      double after, uint64_t frame_id
  ) :
      presenter(std::move(presenter)),
      snapshot(std::move(snapshot)),
      metadata(metadata),
      after(after),
      frame_id(frame_id) {}
  AsyncPresentTask(AsyncPresentTask &&other) noexcept = default;
  AsyncPresentTask &operator=(AsyncPresentTask &&other) noexcept {
    if (this != &other) {
      cancel();
      presenter = std::move(other.presenter);
      snapshot = std::move(other.snapshot);
      metadata = other.metadata;
      after = other.after;
      frame_id = other.frame_id;
    }
    return *this;
  }
  AsyncPresentTask(const AsyncPresentTask &) = delete;
  AsyncPresentTask &operator=(const AsyncPresentTask &) = delete;
  ~AsyncPresentTask() { cancel(); }

  void submit() {
    if (presenter) {
      auto p = std::move(presenter);
      p->submitAsyncPresent(std::move(snapshot), metadata, after, frame_id);
    }
  }

  void cancel() {
    if (presenter) {
      auto p = std::move(presenter);
      p->cancelAsyncPresent(std::move(snapshot));
    }
  }
};
} // namespace dxmt

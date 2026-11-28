
#include <algorithm>
#include <atomic>
#include "Metal.hpp"
#include "log/log.hpp"
#include "dxmt_format.hpp"
#include "dxmt_presenter.hpp"
#include "util_env.hpp"
#include "util_likely.hpp"


namespace dxmt {

namespace {
/* nextDrawable() returns nil when the layer's drawable pool (at most 3) stays exhausted past
 * its timeout. The frame is then dropped; count and report it so the loss is not silent. */
void noteMissingDrawable() {
  static std::atomic<uint64_t> count{0};
  auto n = ++count;
  if (n == 1 || (n & 0x3f) == 0)
    WARN("CAMetalLayer returned no drawable; presentation dropped (", n, " total)");
}
} // namespace

Presenter::Presenter(
    WMT::Device device, WMT::MetalLayer layer, InternalCommandLibrary &lib, float scale_factor, uint8_t sample_count,
    bool default_display_sync
) :
    device_(device),
    layer_(layer),
    lib_(lib),
    sample_count_(sample_count),
    display_sync_enabled_(default_display_sync) {
  layer_.getProps(layer_props_);
  layer_props_.device = device;
  layer_props_.opaque = true;
  layer_props_.display_sync_enabled = default_display_sync;
  layer_props_.framebuffer_only = false; // how strangely setting it true results in worse performance
  layer_props_.contents_scale = layer_props_.contents_scale * scale_factor;

  WMTTextureInfo texture_info;
  texture_info.type = WMTTextureType2D;
  texture_info.pixel_format = WMTPixelFormatRGBA32Float;
  texture_info.usage = WMTTextureUsageShaderRead;
  texture_info.options = WMTResourceStorageModeShared;
  texture_info.width = DXMT_GAMMA_CP_COUNT;
  texture_info.height = 1;
  texture_info.depth = 1;
  texture_info.mipmap_level_count = 1;
  texture_info.sample_count = 1;
  texture_info.array_length = 1;
  gamma_lut_texture_ = device.newTexture(texture_info);
}

Presenter::~Presenter() {
  waitForAsyncPresents();
  {
    std::lock_guard lock(async_mutex_);
    async_stopping_ = true;
  }
  async_cv_.notify_all();
  if (async_present_thread_.joinable())
    async_present_thread_.join();
}

bool
Presenter::changeDisplaySync(bool enabled) {
  if (layer_props_.display_sync_enabled == enabled)
    return false;
  if (pso_valid.test())
    waitForAsyncPresents();
  layer_props_.display_sync_enabled = enabled;
  display_sync_enabled_.store(enabled, std::memory_order_release);
  // While a deferred change is pending (pso_valid cleared), layer_props_ also
  // holds a new pixel format / drawable size that must not reach the layer
  // before synchronizeLayerProperties() drains in-flight frames and rebuilds
  // the present pipelines. That call pushes layer_props_ in full, including
  // this flag.
  if (pso_valid.test())
    layer_.setProps(layer_props_);
  return true;
}

bool
Presenter::changeLayerProperties(
    WMTPixelFormat format, WMTColorSpace colorspace, double width, double height, uint8_t sample_count
) {
  bool should_invalidated = colorspace_ != colorspace;
  should_invalidated |= source_format_ != format;
  source_format_ = format;
  should_invalidated |= sample_count_ != sample_count;
  sample_count_ = sample_count;
  layer_props_.pixel_format = Forget_sRGB(format);
  layer_props_.drawable_height = height;
  layer_props_.drawable_width = width;
  colorspace_ = colorspace;
  if (should_invalidated) {
    pso_valid.clear(); // defer changes
  } else {
    waitForAsyncPresents();
    layer_.setProps(layer_props_);
  }
  return should_invalidated;
}

bool
Presenter::changeLayerColorSpace(WMTColorSpace colorspace) {
  bool should_invalidated = colorspace_ != colorspace;
  colorspace_ = colorspace;
  if (should_invalidated)
    pso_valid.clear();
  return should_invalidated;
}

void
Presenter::changeHDRMetadata(const WMTHDRMetadata *metadata) {
  if (metadata) {
    has_hdr_metadata_ = true;
    hdr_metadata_ = *metadata;
    pso_valid.clear();
  } else {
    if (has_hdr_metadata_) {
      has_hdr_metadata_ = false;
      pso_valid.clear();
    }
  }
}

void
Presenter::changeGammaRamp(const DXMTGammaRamp *gamma_ramp) {
  if (!gamma_ramp && gamma_version_ != 0) {
    gamma_version_ = 0;
    pso_valid.clear();
    return;
  }
  if (gamma_ramp && gamma_version_ != gamma_ramp->version) {
    gamma_version_ = gamma_ramp->version;
    for (uint32_t i = 0; i < DXMT_GAMMA_CP_COUNT; i++) {
      gamma_lut_rgba_[i * 4 + 0] = std::clamp(gamma_ramp->red[i], 0.f, 1.f);
      gamma_lut_rgba_[i * 4 + 1] = std::clamp(gamma_ramp->green[i], 0.f, 1.f);
      gamma_lut_rgba_[i * 4 + 2] = std::clamp(gamma_ramp->blue[i], 0.f, 1.f);
      gamma_lut_rgba_[i * 4 + 3] = 1.0f;
    }
    // Deferred pairs retain their LUT version; a new ramp must not mutate it.
    waitForAsyncPresents();
    WMTTextureInfo lut_info{};
    lut_info.type = WMTTextureType2D; lut_info.pixel_format = WMTPixelFormatRGBA32Float;
    lut_info.usage = WMTTextureUsageShaderRead; lut_info.options = WMTResourceStorageModeShared;
    lut_info.width = DXMT_GAMMA_CP_COUNT; lut_info.height = lut_info.depth = 1;
    lut_info.mipmap_level_count = lut_info.sample_count = lut_info.array_length = 1;
    gamma_lut_texture_ = device_.newTexture(lut_info);
    gamma_lut_texture_.replaceRegion(
          {0, 0, 0}, {DXMT_GAMMA_CP_COUNT, 1, 1}, 0, 0,
          gamma_lut_rgba_.data(),
          DXMT_GAMMA_CP_COUNT * sizeof(float) * 4,
          0);
    pso_valid.clear();
  }
}

Presenter::PresentState
Presenter::synchronizeLayerProperties() {
  uint64_t display_setting_version = 0;

  WMTQueryDisplaySettingForLayer(
      layer_.handle, &display_setting_version, &display_colorspace_, &display_hdr_metadata_, &display_edr_value_
  );

  if (display_setting_version != display_setting_version_) {
    display_setting_version_ = display_setting_version;
    pso_valid.clear();
  }

  auto final_colorspace = display_setting_version_ > 0 ? display_colorspace_ : colorspace_;
  auto is_hdr = WMT_COLORSPACE_IS_HDR(final_colorspace);
  auto hdr_metadata = display_setting_version_ > 0 ? &display_hdr_metadata_
                      : has_hdr_metadata_          ? &hdr_metadata_
                                                   : nullptr;
  if (unlikely(!pso_valid.test_and_set())) {
    frame_presented_.wait(frame_requested_);
    waitForAsyncPresents();
    buildRenderPipelineState(final_colorspace == WMTColorSpaceHDR_PQ, is_hdr && hdr_metadata != nullptr, sample_count_ > 1, gamma_version_ != 0);
    layer_.setProps(layer_props_);
    layer_.setColorSpace(final_colorspace);
  }

  DXMTPresentMetadata metadata;

  metadata.edr_scale = 1.0;
  metadata.max_content_luminance = 10000;
  metadata.max_display_luminance = display_edr_value_.maximum_potential_edr_color_component_value * 100;

  if (is_hdr) {
    metadata.edr_scale = display_edr_value_.maximum_edr_color_component_value /
                display_edr_value_.maximum_potential_edr_color_component_value;

    if (hdr_metadata) {
      metadata.max_content_luminance = std::max<uint32_t>(
          {(uint32_t)metadata.max_display_luminance, hdr_metadata->max_content_light_level,
           hdr_metadata->max_mastering_luminance, hdr_metadata->max_frame_average_light_level}
      );
    }
  }

  if (final_colorspace == WMTColorSpaceHDR_scRGB)
    metadata.edr_scale *= 0.8;

  return {metadata, ++frame_requested_, this};
}

static void encodeConversion(WMT::CommandBuffer cmdbuf, WMT::MetalDrawable drawable,
    WMT::Texture backbuffer, WMT::Texture gamma, WMT::RenderPipelineState blit,
    WMT::RenderPipelineState scale, DXMTPresentMetadata metadata,
    const std::function<void(WMT::RenderCommandEncoder)> &wait_fences,
    const std::function<void(WMT::RenderCommandEncoder)> &update_fences) {
  const double width = drawable.texture().width(), height = drawable.texture().height();
  WMTRenderPassInfo info;
  WMT::InitializeRenderPassInfo(info);
  info.colors[0].load_action = WMTLoadActionDontCare;
  info.colors[0].store_action = WMTStoreActionStore;
  info.colors[0].texture = drawable.texture();
  auto encoder = cmdbuf.renderCommandEncoder(info);
  wait_fences(encoder);
  encoder.setFragmentTexture(backbuffer, 0);
  encoder.setFragmentTexture(gamma, 1);

  encoder.setFragmentBytes(&metadata, sizeof(metadata), 0);
  if (backbuffer.width() == (uint64_t)width && backbuffer.height() == (uint64_t)height) {
    encoder.setRenderPipelineState(blit);
  } else {
    encoder.setRenderPipelineState(scale);
  }
  encoder.setViewport({0, 0, width, height, 0, 1});
  encoder.drawPrimitives(WMTPrimitiveTypeTriangle, 0, 3);
  update_fences(encoder);
  encoder.endEncoding();
}

#ifdef __APPLE__
struct DeferredFrameConversion {
  std::shared_ptr<FrameGenerationPresent> pair;
  WMT::Reference<WMT::MetalLayer> layer;
  WMT::Reference<WMT::Texture> gamma;
  WMT::Reference<WMT::RenderPipelineState> blit, scale;
  DXMTPresentMetadata metadata;
  static bool valid(void *p) {
    return FrameGenerationPresent::valid(&static_cast<DeferredFrameConversion *>(p)->pair);
  }
  static void release(void *p) { delete static_cast<DeferredFrameConversion *>(p); }
  static void encode(void *p, obj_handle_t buffer, obj_handle_t *real, obj_handle_t *generated) {
    auto &s = *static_cast<DeferredFrameConversion *>(p);
    auto convert = [&](WMT::Texture texture) -> obj_handle_t {
      auto drawable = s.layer.nextDrawable();
      if (!drawable) { noteMissingDrawable(); return 0; }
      encodeConversion(WMT::CommandBuffer{buffer}, drawable, texture, s.gamma, s.blit, s.scale,
        s.metadata, [](auto) {}, [](auto) {});
      drawable.retain();
      return drawable;
    };
    *real = convert(s.pair->snapshots[0]);
    if (*real && s.pair->active && s.pair->snapshots[1])
      *generated = convert(s.pair->snapshots[1]);
  }
};
void Presenter::deferFrameGeneration(WMT::CommandBuffer source,
    std::shared_ptr<FrameGenerationPresent> pair, DXMTPresentMetadata metadata, double minimum) {
  auto owner = new DeferredFrameConversion{pair, layer_, gamma_lut_texture_, present_blit_, present_scale_, metadata};
  pair->scheduled = true;
  WMTFramePresentScheduleDeferred(pair->state, source, pair->generation, pair->frame,
    pair->delta, minimum, pair->active, owner, DeferredFrameConversion::valid,
    DeferredFrameConversion::release, DeferredFrameConversion::encode);
}
#endif

WMT::MetalDrawable
Presenter::encodeCommands(
    WMT::CommandBuffer cmdbuf, WMT::Texture backbuffer, DXMTPresentMetadata metadata,
    std::function<void(WMT::RenderCommandEncoder)> &&wait_fences,
    std::function<void(WMT::RenderCommandEncoder)> &&update_fences
) {
  auto drawable = layer_.nextDrawable();
  if (!drawable) { noteMissingDrawable(); return {}; }

  encodeConversion(cmdbuf, drawable, backbuffer, gamma_lut_texture_, present_blit_, present_scale_,
    metadata, wait_fences, update_fences);

  return drawable;
}

void
Presenter::recycleSnapshotLocked(WMT::Reference<WMT::Texture> &&tex) {
  if (tex && tex.width() == snapshot_width_ && tex.height() == snapshot_height_ &&
      tex.pixelFormat() == snapshot_format_ && snapshot_pool_.size() < 6) {
    snapshot_pool_.push_back(std::move(tex));
  }
}

WMT::Reference<WMT::Texture>
Presenter::acquireAsyncSnapshot(WMT::Texture backbuffer) {
  const uint64_t width = backbuffer.width();
  const uint64_t height = backbuffer.height();
  const uint64_t depth = backbuffer.depth();
  const WMTPixelFormat format = backbuffer.pixelFormat();
  if (!width || !height || depth != 1 || format == WMTPixelFormatInvalid)
    return {};

  std::lock_guard lock(async_mutex_);
  if (async_stopping_)
    return {};
  if (!present_queue_)
    present_queue_ = device_.newCommandQueue(4);
  if (!async_present_thread_.joinable())
    async_present_thread_ = std::thread([this]() { asyncPresentLoop(); });

  if (snapshot_width_ != width || snapshot_height_ != height || snapshot_format_ != format) {
    snapshot_pool_.clear();
    snapshot_width_ = width;
    snapshot_height_ = height;
    snapshot_format_ = format;
  }

  WMT::Reference<WMT::Texture> snapshot;
  if (!snapshot_pool_.empty()) {
    snapshot = std::move(snapshot_pool_.back());
    snapshot_pool_.pop_back();
  } else {
    WMTTextureInfo info{};
    info.type = WMTTextureType2D;
    info.pixel_format = format;
    info.usage = WMTTextureUsageShaderRead;
    info.options = WMTResourceStorageModePrivate;
    info.width = width;
    info.height = height;
    info.depth = 1;
    info.mipmap_level_count = 1;
    info.sample_count = 1;
    info.array_length = 1;
    snapshot = device_.newTexture(info);
  }
  if (snapshot)
    ++async_present_outstanding_;
  return snapshot;
}

void
Presenter::submitAsyncPresent(
    WMT::Reference<WMT::Texture> snapshot, DXMTPresentMetadata metadata, double after, uint64_t frame_id
) {
  {
    std::lock_guard lock(async_mutex_);
    if (pending_present_.has_value()) {
      recycleSnapshotLocked(std::move(pending_present_->snapshot));
      if (async_present_outstanding_ > 0)
        --async_present_outstanding_;
    }
    if (async_stopping_) {
      recycleSnapshotLocked(std::move(snapshot));
      if (async_present_outstanding_ > 0)
        --async_present_outstanding_;
    } else {
      pending_present_ = AsyncPresentJob{std::move(snapshot), metadata, after, frame_id};
    }
  }
  async_cv_.notify_all();
}

void
Presenter::cancelAsyncPresent(WMT::Reference<WMT::Texture> snapshot) {
  {
    std::lock_guard lock(async_mutex_);
    recycleSnapshotLocked(std::move(snapshot));
    if (async_present_outstanding_ > 0)
      --async_present_outstanding_;
  }
  async_cv_.notify_all();
}

void
Presenter::waitForAsyncPresents() {
  std::unique_lock lock(async_mutex_);
  async_cv_.wait(lock, [&] {
    return !present_active_ && !pending_present_.has_value() && async_present_outstanding_ == 0;
  });
}

void
Presenter::asyncPresentLoop() {
  env::setThreadName("dxmt-present-thread");
  while (true) {
    AsyncPresentJob job;
    {
      std::unique_lock lock(async_mutex_);
      async_cv_.wait(lock, [&] { return async_stopping_ || pending_present_.has_value(); });
      if (async_stopping_ && !pending_present_.has_value())
        break;
      job = std::move(*pending_present_);
      pending_present_.reset();
      present_active_ = true;
    }

    WMT::Reference<WMT::CommandBuffer> conversion_cmdbuf;
    {
      auto pool = WMT::MakeAutoreleasePool();
      auto drawable = layer_.nextDrawable();
      if (!drawable) {
        noteMissingDrawable();
      } else {
#ifdef __APPLE__
        observe(drawable, job.frame_id);
#endif
        conversion_cmdbuf = present_queue_.commandBuffer();
        encodeConversion(
            conversion_cmdbuf, drawable, job.snapshot, gamma_lut_texture_, present_blit_, present_scale_, job.metadata,
            [](auto) {}, [](auto) {}
        );
        if (job.after > 0)
          conversion_cmdbuf.presentDrawableAfterMinimumDuration(drawable, job.after);
        else
          conversion_cmdbuf.presentDrawable(drawable);
        conversion_cmdbuf.commit();
      }
    }
    if (conversion_cmdbuf)
      conversion_cmdbuf.waitUntilCompleted();
    {
      std::lock_guard lock(async_mutex_);
      recycleSnapshotLocked(std::move(job.snapshot));
      present_active_ = false;
      if (async_present_outstanding_ > 0)
        --async_present_outstanding_;
    }
    async_cv_.notify_all();
  }
}

void
Presenter::buildRenderPipelineState(bool is_pq, bool with_hdr_metadata, bool is_ms, bool gamma_enable) {
  auto pool = WMT::MakeAutoreleasePool();

  auto library = lib_.getLibrary();

  uint32_t true_data = true, false_data = false;
  WMTFunctionConstant constants[6];
  constants[0].data.set(&true_data);
  constants[0].type = WMTDataTypeBool;
  constants[0].index = kPresentFCIndex_BackbufferSizeMatched;
  constants[1].data.set(is_pq ? &true_data : &false_data);
  constants[1].type = WMTDataTypeBool;
  constants[1].index = kPresentFCIndex_HDRPQ;
  constants[2].data.set(with_hdr_metadata ? &true_data : &false_data);
  constants[2].type = WMTDataTypeBool;
  constants[2].index = kPresentFCIndex_WithHDRMetadata;
  constants[3].data.set(Is_sRGBVariant(source_format_) ? &true_data : &false_data);
  constants[3].type = WMTDataTypeBool;
  constants[3].index = kPresentFCIndex_BackbufferIsSRGB;
  constants[4].data.set(is_ms ? &true_data : &false_data);
  constants[4].type = WMTDataTypeBool;
  constants[4].index = kPresentFCIndex_BackbufferIsMS;
  constants[5].data.set(gamma_enable ? &true_data : &false_data);
  constants[5].type  = WMTDataTypeBool;
  constants[5].index = kPresentFCIndex_GammaEnabled;

  WMT::Reference<WMT::Error> error;
  auto vs_present_quad = library.newFunction("vs_present_quad");
  auto fs_present_quad = library.newFunctionWithConstants("fs_present_quad", constants, std::size(constants), error);

  constants[0].data.set(&false_data);
  auto fs_present_quad_scaled =
      library.newFunctionWithConstants("fs_present_quad", constants, std::size(constants), error);
  {
    WMTRenderPipelineInfo present_pipeline;
    WMT::InitializeRenderPipelineInfo(present_pipeline);
    present_pipeline.colors[0].pixel_format = layer_props_.pixel_format;
    present_pipeline.vertex_function = vs_present_quad;
    present_pipeline.fragment_function = fs_present_quad;
    present_blit_ = device_.newRenderPipelineState(present_pipeline, error);
    present_pipeline.fragment_function = fs_present_quad_scaled;
    present_scale_ = device_.newRenderPipelineState(present_pipeline, error);
  }
}

} // namespace dxmt
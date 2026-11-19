#include "dxmt_scaler.hpp"

namespace dxmt {

void
SpatialScaler::incRef() {
  refcount_.fetch_add(1u, std::memory_order_acquire);
}

void
SpatialScaler::decRef() {
  if (refcount_.fetch_sub(1u, std::memory_order_release) == 1u)
    delete this;
}

SpatialScaler::SpatialScaler(WMT::Device device, const WMTFXSpatialScalerInfo &info) {
  scaler_ = device.newSpatialScaler(info);
  for (size_t i = 0; i < kScalerFenceCount; ++i) {
    fences_[i] = device.newFence();
  }
}

void
TemporalScaler::incRef() {
  refcount_.fetch_add(1u, std::memory_order_acquire);
}

void
TemporalScaler::decRef() {
  if (refcount_.fetch_sub(1u, std::memory_order_release) == 1u)
    delete this;
}

TemporalScaler::TemporalScaler(WMT::Device device, WMTFXTemporalScalerInfo &info) {
  scaler_ = device.newTemporalScaler(info);
  if (scaler_) {
    required_usage_.color = info.required_color_usage;
    required_usage_.depth = info.required_depth_usage;
    required_usage_.motion = info.required_motion_usage;
    required_usage_.output = info.required_output_usage;
    required_usage_.reactive_mask = info.required_reactive_mask_usage;
  }
  for (size_t i = 0; i < kScalerFenceCount; ++i) {
    fences_[i] = device.newFence();
  }
}

} // namespace dxmt

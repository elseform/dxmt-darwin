#pragma once

#include "Metal.hpp"
#include <array>
#include <atomic>

namespace dxmt {

constexpr size_t kScalerFenceCount = 32;

class SpatialScaler {
public:
  void incRef();
  void decRef();

  SpatialScaler(WMT::Device device, const WMTFXSpatialScalerInfo &info);

  WMT::FXSpatialScaler scaler() {
    return scaler_;
  }

  WMT::Fence fence(uint64_t seq) {
    return fences_[seq % kScalerFenceCount];
  }

private:
  WMT::Reference<WMT::FXSpatialScaler> scaler_;
  std::array<WMT::Reference<WMT::Fence>, kScalerFenceCount> fences_;
  std::atomic<uint32_t> refcount_;
};

class TemporalScaler {
public:
  struct RequiredUsage {
    uint32_t color = 0;
    uint32_t depth = 0;
    uint32_t motion = 0;
    uint32_t output = 0;
    uint32_t reactive_mask = 0;
  };

  void incRef();
  void decRef();

  TemporalScaler(WMT::Device device, WMTFXTemporalScalerInfo &info);

  WMT::FXTemporalScaler scaler() {
    return scaler_;
  }

  WMT::Fence fence(uint64_t seq) {
    return fences_[seq % kScalerFenceCount];
  }

  const RequiredUsage &requiredUsage() const {
    return required_usage_;
  }

private:
  WMT::Reference<WMT::FXTemporalScaler> scaler_;
  std::array<WMT::Reference<WMT::Fence>, kScalerFenceCount> fences_;
  RequiredUsage required_usage_;
  std::atomic<uint32_t> refcount_;
};

} // namespace dxmt
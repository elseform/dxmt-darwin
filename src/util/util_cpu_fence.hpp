#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>

namespace dxmt {

class CpuFence {
public:
  void wait(uint64_t value) {
    auto current = value_.load(std::memory_order_acquire);
    while (current < value) {
      value_.wait(current);
      current = value_.load(std::memory_order_acquire);
    }
  }

  void signal(uint64_t value) {
    auto current = value_.load(std::memory_order_relaxed);
    do {
      if (value <= current)
        return;
    } while (!value_.compare_exchange_weak(current, value, std::memory_order_release, std::memory_order_relaxed));
    value_.notify_all();
  }

  uint64_t signaledValue() {
    return value_.load(std::memory_order_acquire);
  }

  CpuFence(): value_(0) {}
  CpuFence(uint64_t initial_value): value_(initial_value) {}

private:
  std::atomic<uint64_t> value_;
};

// Ordinary GPU completion can overtake an older FG presentation. Publish only
// the prefix before the oldest retained presentation, not the newest completion.
class FrameLatencyFence : public CpuFence {
public:
  void hold(uint64_t value) {
    std::lock_guard lock(mutex_);
    presentations_.insert(value);
  }
  void signal(uint64_t value) {
    std::lock_guard lock(mutex_);
    completed_ = std::max(completed_, value);
    publish();
  }
  void retire(uint64_t value) {
    std::lock_guard lock(mutex_);
    presentations_.erase(value);
    completed_ = std::max(completed_, value);
    publish();
  }
private:
  void publish() {
    CpuFence::signal(presentations_.empty() ? completed_ :
      std::min(completed_, *presentations_.begin() - 1));
  }
  std::mutex mutex_;
  std::set<uint64_t> presentations_;
  uint64_t completed_ = 0;
};

// An asynchronous consumer can outlive the queue that supplied its fence.
// Keep the fence alive and publish completion only after its owning payload
// retires, rather than when the GPU first finishes producing that payload.
struct CpuFenceSignal {
  std::shared_ptr<FrameLatencyFence> fence;
  uint64_t value = 0;
  CpuFenceSignal() = default;
  CpuFenceSignal(const CpuFenceSignal &) = delete;
  CpuFenceSignal &operator=(const CpuFenceSignal &) = delete;
  ~CpuFenceSignal() { if (fence) fence->retire(value); }
};
} // namespace dxmt

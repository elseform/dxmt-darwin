#pragma once
#include <cstdint>
#include <string>

namespace dxmt {

class CaptureState {
public:
  enum class NextAction {
    StartCapture,
    StopCapture,
    Nothing,
  };
  NextAction getNextAction(uint64_t frame);
  void scheduleNextFrameCapture(uint64_t next = 0);
  bool shouldCaptureNextFrame();
  bool isCapturing() const { return state == State::Capturing || state == State::WillCapture; }

  /* Metal capture requested for this process (MTL_CAPTURE_ENABLED=1 and
     DXMT_CAPTURE_EXECUTABLE matches); also gates debug labels */
  static bool enabled();

  CaptureState();

private:
  enum class State {
    Freezed,
    Idle,
    WillCapture,
    Capturing,
  };
  State state = State::Freezed;
  uint64_t next_capture_frame = 0;
  bool capture_key_pressed_ = false;
#ifdef __APPLE__
  std::string capture_trigger_file_;
#endif
};

} // namespace dxmt

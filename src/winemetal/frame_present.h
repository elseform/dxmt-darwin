#pragma once
#include "winemetal.h"
#ifdef __cplusplus
extern "C" {
#endif
// Reasons: 0 ready, 1 capacity, 2 stale, 3 GPU failure, 4 drawable unavailable,
// 5 missed midpoint, 6 inactive/minimized, 7 warm-up/real only.
obj_handle_t WMTFramePresentCreate(void);
void WMTFramePresentReset(obj_handle_t state, uint64_t generation);
bool WMTFramePresentAdmit(obj_handle_t state, uint64_t generation, uint64_t frame);
bool WMTFramePresentStatus(obj_handle_t state, uint64_t generation, uint64_t frame,
  uint32_t *pending, uint32_t *reason, uint64_t *real, uint64_t *generated,
  double *real_time, double *generated_time);
void WMTFramePresentSource(obj_handle_t state, uint64_t generation, uint64_t frame);
void WMTFramePresentObserve(obj_handle_t state, obj_handle_t drawable, uint64_t frame);
void WMTFramePresentCancel(obj_handle_t state, uint64_t generation, uint64_t frame, uint32_t reason);
void WMTFramePresentSchedule(obj_handle_t state, obj_handle_t buffer, obj_handle_t real,
  obj_handle_t generated, uint64_t generation, uint64_t frame, double delta, double minimum,
  bool active, void *context, bool (*valid)(void *), void (*release)(void *));
// Deferred conversion runs on the serial presentation queue after source GPU
// completion. encode returns retained drawables; the presenter owns and commits
// the supplied conversion buffer, then waits for its completion before handoff.
void WMTFramePresentScheduleDeferred(obj_handle_t state, obj_handle_t source,
  uint64_t generation, uint64_t frame, double delta, double minimum, bool active,
  void *context, bool (*valid)(void *), void (*release)(void *),
  void (*encode)(void *, obj_handle_t, obj_handle_t *, obj_handle_t *));
#ifdef __cplusplus
}
#endif

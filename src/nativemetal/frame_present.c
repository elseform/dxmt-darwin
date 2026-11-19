#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../winemetal/frame_present.h"

static char presentationQueueKey;
// A drawable that is presented and then skipped never invokes its presented
// handler. Release admission this long after the scheduled present time so
// the producer wait cannot sit there.
static const double kPresentFeedbackGrace = 0.25;

@interface WMTFramePresentState : NSObject {
@public
  pthread_mutex_t mutex;
  dispatch_queue_t queue;
  id pairs[3];
  id<MTLCommandQueue> conversionQueue;
  uint64_t generation, lastAdmitted, frames[3], generations[3], realCount, generatedCount;
  uint32_t pending, reason;
  double lastReal, lastGenerated, lastTarget, admittedAt[3];
  bool interpolationTimeline;
  FILE *log;
}
@end
@implementation WMTFramePresentState
- (id)init {
  if ((self = [super init])) {
    pthread_mutex_init(&mutex, NULL);
    // Generated/real handoffs are deadline-driven: run at user-interactive QoS so the system does not
    // coalesce or defer them while the app is idle (no input events).
    queue = dispatch_queue_create("dxmt.frame-presentation",
      dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
    dispatch_queue_set_specific(queue, &presentationQueueKey, self, NULL);
    const char *directory = getenv("DXMT_STATS_LOG");
    if (directory && *directory) {
      char path[4096];
      snprintf(path, sizeof(path), "%s/frame-generation-%d-%p.csv", directory, getpid(), self);
      log = fopen(path, "w");
      if (log) fputs("event,generation,frame,time,pending,reason,real_count,generated_count\n", log);
    }
  }
  return self;
}
- (void)dealloc { if (log) fclose(log); [conversionQueue release]; dispatch_release(queue); pthread_mutex_destroy(&mutex); [super dealloc]; }
@end

// Caller holds mutex; logs use the same monotonic clock as presentedTime.
static void event(WMTFramePresentState *s, const char *name, uint64_t generation, uint64_t frame, double time) {
  if (s->log) {
    fprintf(s->log, "%s,%llu,%llu,%.9f,%u,%u,%llu,%llu\n", name,
      (unsigned long long)generation, (unsigned long long)frame, time, s->pending, s->reason,
      (unsigned long long)s->realCount, (unsigned long long)s->generatedCount);
    fflush(s->log);
  }
}
void WMTFramePresentSource(obj_handle_t handle, uint64_t generation, uint64_t frame) {
  WMTFramePresentState *s = (id)handle;
  pthread_mutex_lock(&s->mutex); event(s, "source", generation, frame, CACurrentMediaTime()); pthread_mutex_unlock(&s->mutex);
}
void WMTFramePresentObserve(obj_handle_t handle, obj_handle_t drawable, uint64_t frame) {
  WMTFramePresentState *s = (id)handle;
  pthread_mutex_lock(&s->mutex); event(s, "ordinary_submit", 0, frame, CACurrentMediaTime()); pthread_mutex_unlock(&s->mutex);
  [(id<MTLDrawable>)drawable addPresentedHandler:^(id<MTLDrawable> d) {
    pthread_mutex_lock(&s->mutex);
    ++s->realCount; s->lastReal = d.presentedTime;
    event(s, "ordinary_real", 0, frame, d.presentedTime);
    pthread_mutex_unlock(&s->mutex);
  }];
}
static void invalidate(WMTFramePresentState *s);
obj_handle_t WMTFramePresentCreate(void) { return (obj_handle_t)[WMTFramePresentState new]; }
void WMTFramePresentReset(obj_handle_t handle, uint64_t generation) {
  WMTFramePresentState *s = (id)handle;
  // Order reset acceptance with the entire driver handoff, including the call
  // outside mutex. Never hold the state lock across a driver call or queue wait.
  void (^reset)(void) = ^{
    pthread_mutex_lock(&s->mutex);
    bool changed = generation > s->generation;
    if (changed) {
      s->generation = generation; s->lastAdmitted = 0; s->lastTarget = 0;
      s->interpolationTimeline = false; s->reason = 2;
    }
    pthread_mutex_unlock(&s->mutex);
    if (changed) invalidate(s);
  };
  if (dispatch_get_specific(&presentationQueueKey) == s) reset();
  else dispatch_sync(s->queue, reset);
}
bool WMTFramePresentAdmit(obj_handle_t handle, uint64_t generation, uint64_t frame) {
  WMTFramePresentState *s = (id)handle;
  pthread_mutex_lock(&s->mutex);
  bool ok = generation == s->generation && frame > s->lastAdmitted && s->pending < 3;
  if (ok) {
    s->lastAdmitted = frame;
    for (int i = 0; i < 3; ++i) if (!s->frames[i]) {
      s->frames[i] = frame; s->admittedAt[i] = CACurrentMediaTime(); s->generations[i] = generation; ++s->pending; event(s, "admit", generation, frame, CACurrentMediaTime()); break;
    }
  } else s->reason = generation == s->generation ? 1 : 2;
  pthread_mutex_unlock(&s->mutex);
  return ok;
}
bool WMTFramePresentStatus(obj_handle_t handle, uint64_t generation, uint64_t frame,
  uint32_t *pending, uint32_t *reason, uint64_t *real, uint64_t *generated,
  double *real_time, double *generated_time) {
  WMTFramePresentState *s = (id)handle;
  pthread_mutex_lock(&s->mutex);
  bool retired = true;
  for (int i = 0; i < 3; ++i)
    if (s->frames[i] && s->frames[i] == frame && s->generations[i] == generation) retired = false;
  *pending = s->pending; *reason = s->reason; *real = s->realCount; *generated = s->generatedCount;
  *real_time = s->lastReal; *generated_time = s->lastGenerated;
  pthread_mutex_unlock(&s->mutex);
  return retired;
}
static void drain(WMTFramePresentState *s);
void WMTFramePresentCancel(obj_handle_t handle, uint64_t generation, uint64_t frame, uint32_t reason) {
  WMTFramePresentState *s = (id)handle;
  pthread_mutex_lock(&s->mutex);
  id retired = nil;
  for (int i = 0; i < 3; ++i) if (s->frames[i] == frame && s->generations[i] == generation) {
    s->frames[i] = 0; --s->pending; retired = s->pairs[i]; s->pairs[i] = nil; break;
  }
  if (reason != UINT32_MAX && generation == s->generation) s->reason = reason;
  event(s, "retire", generation, frame, CACurrentMediaTime());
  pthread_mutex_unlock(&s->mutex);
  [retired release];
  dispatch_async(s->queue, ^{ drain(s); });
}

// Holds caller resources until BOTH presentation callbacks retire.
// Drawable references transfer to queued handoffs and are released after use.
// GPU errors/cancellation have no presentation callbacks and retire on completion.
@interface WMTFramePresentPair : NSObject {
@public
  WMTFramePresentState *state;
  id<MTLDrawable> real, generated;
  uint64_t generation, frame;
  double delta, minimum, admittedAt;
  bool active;
  void *context;
  bool (*valid)(void *);
  void (*releaseContext)(void *);
  unsigned remaining;
  bool ready, started, failed;
  void (*encode)(void *, obj_handle_t, obj_handle_t *, obj_handle_t *);
  id<MTLDevice> device;
}
@end
@implementation WMTFramePresentPair
- (void)dealloc {
  if (context) releaseContext(context);
  [device release]; [state release]; [real release]; [generated release]; [super dealloc];
}
- (void)cancel {
  pthread_mutex_lock(&state->mutex); remaining = 0; pthread_mutex_unlock(&state->mutex);
  [real release]; real = nil; [generated release]; generated = nil;
  void *payload = context; context = NULL;
  WMTFramePresentCancel((obj_handle_t)state, generation, frame, 2);
  if (payload) releaseContext(payload);
}
- (void)retireOne:(id<MTLDrawable>)drawable generated:(bool)isGenerated {
  pthread_mutex_lock(&state->mutex);
  if (!remaining) { pthread_mutex_unlock(&state->mutex); return; }
  if (drawable) {
    if (isGenerated) { ++state->generatedCount; state->lastGenerated = drawable.presentedTime; }
    else { ++state->realCount; state->lastReal = drawable.presentedTime; }
    event(state, isGenerated ? "generated" : "real", generation, frame, drawable.presentedTime);
  }
  bool done = remaining > 0 && --remaining == 0;
  pthread_mutex_unlock(&state->mutex);
  if (done) {
    // Both present callbacks, their feedback deadlines, or a reset have
    // retired. Break the drawable/handler cycle before releasing snapshots.
    [real release]; real = nil; [generated release]; generated = nil;
    void *payload = context; context = NULL;
    WMTFramePresentCancel((obj_handle_t)state, generation, frame, UINT32_MAX);
    if (payload) releaseContext(payload);
  }
}
- (void)present:(id<MTLDrawable>)drawable generated:(bool)isGenerated at:(double)time {
  double delay = fmax(0, time - CACurrentMediaTime());
  [self retain];
  // Strict one-shot timer with no leeway: dispatch_after leaves timing slack to the system, which
  // grows when the app is idle and delays presentation deadlines.
  dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, DISPATCH_TIMER_STRICT, state->queue);
  dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), DISPATCH_TIME_FOREVER, 0);
  dispatch_source_set_event_handler(timer, ^{
    dispatch_source_cancel(timer);
    pthread_mutex_lock(&state->mutex);
    bool stale = state->generation != generation;
    if (stale || !remaining) {
      pthread_mutex_unlock(&state->mutex);
      [self retireOne:nil generated:isGenerated];
      [self release];
      return;
    }
    [self retain];
    [drawable addPresentedHandler:^(id<MTLDrawable> d) {
      dispatch_async(state->queue, ^{
        [self retireOne:d generated:isGenerated];
        [self release];
      });
    }];
    pthread_mutex_unlock(&state->mutex);
    // Submit only when due, so reset can invalidate a future partner before it
    // is handed to CoreAnimation. No simulation-thread display wait is added.
    [drawable present];
    [self release];
  });
  dispatch_resume(timer);
  dispatch_release(timer); // the armed source and its handler's capture keep it alive until it fires
  // The deadline shares the presentation queue, so it cannot retire a drawable
  // before that queue has handed it to CoreAnimation. A missing callback still
  // releases the admission and the producer's latency wait.
  double feedbackDelay = fmax(0.0, time + kPresentFeedbackGrace - CACurrentMediaTime());
  [self retain];
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(feedbackDelay * NSEC_PER_SEC)), state->queue, ^{
    [self retireOne:nil generated:isGenerated];
    [self release];
  });
}
- (void)start {
  pthread_mutex_lock(&state->mutex);
  bool stale = state->generation != generation;
  pthread_mutex_unlock(&state->mutex);
  if (!stale && !failed && encode) {
    // Source completion is the explicit cross-queue GPU ordering boundary.
    // No drawable acquisition can delay submission of that source buffer.
    if (!state->conversionQueue) state->conversionQueue = [device newCommandQueue];
    id<MTLCommandBuffer> conversion = [state->conversionQueue commandBuffer];
    if (!conversion) { failed = true; [self start]; return; }
    obj_handle_t r = 0, g = 0;
    pthread_mutex_lock(&state->mutex);
    ready = false;
    event(state, "drawable_begin", generation, frame, CACurrentMediaTime());
    pthread_mutex_unlock(&state->mutex);
    @autoreleasepool { encode(context, (obj_handle_t)conversion, &r, &g); }
    real = (id)r; generated = (id)g; // callback transfers retained references
    encode = NULL;
    pthread_mutex_lock(&state->mutex);
    event(state, "drawable_end", generation, frame, CACurrentMediaTime());
    event(state, "conversion_submit", generation, frame, CACurrentMediaTime());
    pthread_mutex_unlock(&state->mutex);
    [conversion addCompletedHandler:^(id<MTLCommandBuffer> b) { [self completed:b]; }];
    [conversion commit];
    return;
  }
  if (stale || failed || !real) {
    unsigned failure = stale ? 2 : failed ? 3 : 4;
    [real release]; real = nil; [generated release]; generated = nil;
    void *payload = context; context = NULL;
    WMTFramePresentCancel((obj_handle_t)state, generation, frame, failure);
    if (payload) releaseContext(payload);
    return;
  }
  bool generationValid = !generated || valid(context);
  double now = CACurrentMediaTime();
  pthread_mutex_lock(&state->mutex);
  bool useGenerated = generated && active && generationValid;
  double interval = fmax(fmin(delta, 0.5), minimum);
  // Keep planned deadlines independent of actual display feedback. Adding delta
  // to lastReal feeds every missed refresh/timer delay back into the producer's
  // next measured delta, so presentation latency can only grow.
  double target;
  if (useGenerated && !state->interpolationTimeline) {
    target = fmax(now + interval * .5, state->lastTarget + minimum);
    state->interpolationTimeline = true;
  } else {
    target = state->lastTarget + (state->interpolationTimeline ? interval : minimum);
  }
  // Preserve the selected minimum real cadence without inheriting an entire
  // source interval from late feedback.
  target = fmax(target, state->lastReal + minimum);
  bool missedMidpoint = useGenerated && target - interval * .5 < now;
  if (missedMidpoint) useGenerated = false;
  // Late work catches up through real-only presentation; never delay that real
  // partner by another half interval to manufacture an already missed midpoint.
  target = fmax(now, target);
  state->lastTarget = target;
  state->reason = useGenerated ? 0 : !generationValid ? 3 : !active ? 6 : !generated ? 7 : 5;
  remaining = useGenerated ? 2 : 1;
  event(state, "target_real", generation, frame, target);
  if (useGenerated) event(state, "target_generated", generation, frame, target - interval * .5);
  pthread_mutex_unlock(&state->mutex);
  if (useGenerated) {
    double generatedTarget = target - interval * .5;
    double realTarget = target;
    [self present:generated generated:true at:generatedTarget];
    [self present:real generated:false at:realTarget];
  } else {
    [self present:real generated:false at:target];
  }
  [real release]; real = nil; [generated release]; generated = nil;
}
- (void)completed:(id<MTLCommandBuffer>)buffer {
  // Record completion before queueing: a blocked nextDrawable must not inflate
  // source GPU/completion times in the presentation CSV.
  pthread_mutex_lock(&state->mutex);
  event(state, encode ? "source_complete" : "gpu_complete", generation, frame, CACurrentMediaTime());
  event(state, encode ? "source_gpu_begin" : "conversion_gpu_begin", generation, frame, buffer.GPUStartTime);
  event(state, encode ? "source_gpu_end" : "conversion_gpu_end", generation, frame, buffer.GPUEndTime);
  pthread_mutex_unlock(&state->mutex);
  dispatch_async(state->queue, ^{
    pthread_mutex_lock(&state->mutex);
    started = false; ready = true; failed = buffer.status == MTLCommandBufferStatusError;
    pthread_mutex_unlock(&state->mutex);
    drain(state);
  });
}
@end
// Cancel only after GPU consumers finish. Driver-owned drawable copies no
// longer read the caller snapshots, even if an occluded window gives no feedback.
static void invalidate(WMTFramePresentState *s) {
  WMTFramePresentPair *old[3] = {nil, nil, nil};
  pthread_mutex_lock(&s->mutex);
  for (int i = 0; i < 3; ++i) {
    WMTFramePresentPair *p = s->pairs[i];
    if (p && p->ready && p->generation != s->generation) old[i] = [p retain];
  }
  pthread_mutex_unlock(&s->mutex);
  for (int i = 0; i < 3; ++i) if (old[i]) { [old[i] cancel]; [old[i] release]; }
}
// Admission order and actual feedback serialize pairs even if GPU completion
// handlers arrive out of order. Only the oldest pair may schedule drawables.
static void drain(WMTFramePresentState *s) {
  pthread_mutex_lock(&s->mutex);
  int oldest = -1;
  for (int i = 0; i < 3; ++i) if (s->frames[i] && (oldest < 0 || s->generations[i] < s->generations[oldest] ||
      (s->generations[i] == s->generations[oldest] && s->frames[i] < s->frames[oldest]))) oldest = i;
  WMTFramePresentPair *p = oldest >= 0 ? [s->pairs[oldest] retain] : nil;
  bool start = p && p->ready && !p->started;
  if (start) p->started = true;
  pthread_mutex_unlock(&s->mutex);
  if (start) [p start];
  [p release];
}
void WMTFramePresentSchedule(obj_handle_t handle, obj_handle_t buffer, obj_handle_t real,
  obj_handle_t generated, uint64_t generation, uint64_t frame, double delta, double minimum,
  bool active, void *context, bool (*valid)(void *), void (*releaseContext)(void *)) {
  WMTFramePresentPair *p = [WMTFramePresentPair new];
  p->state = [(id)handle retain]; p->real = [(id)real retain]; p->generated = [(id)generated retain];
  p->generation = generation; p->frame = frame; p->delta = delta; p->minimum = minimum;
  p->active = active; p->context = context; p->valid = valid; p->releaseContext = releaseContext;
  pthread_mutex_lock(&p->state->mutex);
  for (int i = 0; i < 3; ++i) if (p->state->frames[i] == frame && p->state->generations[i] == generation) {
    p->admittedAt = p->state->admittedAt[i];
    p->state->pairs[i] = [p retain]; break;
  }
  pthread_mutex_unlock(&p->state->mutex);
  [(id<MTLCommandBuffer>)buffer addCompletedHandler:^(id<MTLCommandBuffer> b) { [p completed:b]; }];
  [p release];
}

void WMTFramePresentScheduleDeferred(obj_handle_t handle, obj_handle_t source,
  uint64_t generation, uint64_t frame, double delta, double minimum, bool active,
  void *context, bool (*valid)(void *), void (*releaseContext)(void *),
  void (*encode)(void *, obj_handle_t, obj_handle_t *, obj_handle_t *)) {
  WMTFramePresentPair *p = [WMTFramePresentPair new];
  p->state = [(id)handle retain]; p->device = [[(id<MTLCommandBuffer>)source device] retain];
  p->generation = generation; p->frame = frame; p->delta = delta; p->minimum = minimum;
  p->active = active; p->context = context; p->valid = valid; p->releaseContext = releaseContext;
  p->encode = encode;
  pthread_mutex_lock(&p->state->mutex);
  for (int i = 0; i < 3; ++i) if (p->state->frames[i] == frame && p->state->generations[i] == generation) {
    p->admittedAt = p->state->admittedAt[i]; p->state->pairs[i] = [p retain]; break;
  }
  event(p->state, "source_scheduled", generation, frame, CACurrentMediaTime());
  pthread_mutex_unlock(&p->state->mutex);
  [(id<MTLCommandBuffer>)source addScheduledHandler:^(id<MTLCommandBuffer> b) {
    pthread_mutex_lock(&p->state->mutex);
    event(p->state, "source_submitted", generation, frame, CACurrentMediaTime());
    pthread_mutex_unlock(&p->state->mutex);
  }];
  [(id<MTLCommandBuffer>)source addCompletedHandler:^(id<MTLCommandBuffer> b) { [p completed:b]; }];
  [p release];
}

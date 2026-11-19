# Native MetalFX frame interpolation bridge

The native Darwin D3D11 context exposes MetalFX frame interpolation through
`IMTLD3D11ContextExt4`. The separate `IMTLDXGIFrameGeneration` swapchain
interface
attaches an immutable real/generated pair to the next ordinary `Present`.
Neither
interface enables itself or changes the saved display-sync choice.
The API requires macOS 26 and a successful device capability query. The Wine
payload is unchanged; the new feature query reports unsupported there.

## Interface and inputs

Query `IMTLD3D11ContextExt4` from the immediate context. Existing extension
interfaces retain their GUIDs and vtable slots. Deferred contexts reject
submission and status calls. `CheckFeatureSupport` accepts
`MTL_FEATURE_METALFX_FRAME_INTERPOLATION` with a `BOOL` result.

`InterpolateFrame` takes `MTL_FRAME_INTERPOLATION_D3D11_DESC`, with `Version=1`
and `Size=sizeof(desc)`. It consumes six caller-owned resources:

- Current and previous main-view color, at output dimensions.
- Stencil-less `Depth32Float` and float motion at matching input dimensions.
- Optional output-sized UI, either premultiplied transparent UI or the complete
  current image with UI, selected by `UIComposited`.
- A distinct output texture with the required write/render usage and private
  storage. It must not alias an input.

Color, previous color, output and supplied UI have matching formats and sizes.
Supported color formats are RGBA8 Unorm, BGRA8 Unorm and RGBA16 Float. Motion
supports RG16 Float, RG32 Float and RGBA16 Float. Textures must belong to the
context's device, be single-sample 2D resources and satisfy the usage bits
reported by the native interpolator. Array resources are rejected.

Motion points from current pixels to their previous locations. The two scales
convert stored motion into input pixel units. Depth direction, raster jitter,
near/far planes, vertical FOV in degrees, aspect ratio and elapsed seconds are
explicit. Nonfinite values and invalid camera/time ranges are rejected.
Lower-resolution depth/motion can accompany output-resolution color; the GPU
sample covers a 2:1 ratio without a second motion pass or temporal scaler.

A temporal scaler is linked only when it was submitted in the same source
frame and its input/output dimensions match the interpolation inputs. Cached
scalers from earlier frames or fixed-mode transitions are not active scalers.
The native factory also checks the created effect's actual dimensions/formats
and retries without the scaler if linkage overrides the requested layout.

## History, bounds and results

`Generation` and `FrameId` are positive. Frame IDs increase within a generation;
`PreviousFrameId` must identify its last accepted submission unless resetting.
A new generation or changed resource layout requires `Reset`. Reset creates a
fresh native interpolator. Older jobs retain their own instance through GPU
completion, so replacing it does not release their inputs or history early.

The first two accepted submissions after reset return `S_FALSE`: work is queued
to initialize history, but its generated image is not presentation-ready.
The third valid submission returns `S_OK`. The caller continues ordinary real
presentation during warm-up. Reset's output is a real-frame copy; the first
post-reset interpolated image was not a valid midpoint in the native probe.

At most three submissions may be pending per immediate context. Further work
returns `DXGI_ERROR_WAS_STILL_DRAWING` without advancing frame/history state.
Invalid requests return `E_POINTER` or `E_INVALIDARG`; unsupported devices
return
`E_NOTIMPL`; failed interpolator creation returns `E_FAIL`.

`GetFrameInterpolationStatus` takes the versioned status struct. It reports
queued and completed generation/frame identities, pending count, readiness,
phase and the last failed identity/native error. `Ready` describes history
eligibility; `CompletedFrame` establishes GPU retirement. An accepted submission
is not proof of successful encoding or completion. Historical failures retain
their generation, so consumers must compare identities when recovering.
Any failure invalidates its generation. Recovery requires a newer generation
with `Reset`; later successful callbacks cannot make failed history ready.

## Resource and thread ownership

Submission validates resources on the D3D thread and publishes owning references
into its command stream. Encoding uses the normal texture dependency tracking,
fences and immutable native allocation snapshots. Interpolation is an optimizer
ordering barrier because optical-flow history adds a dependency beyond visible
texture overlap.

The caller keeps input contents immutable until completion. Retaining an object
does not freeze pixels in a reused render target. Completion payloads retain
native resources and the interpolator, then retire them explicitly when the GPU
finishes. Status has its own mutex; completion never takes the context mutex.

Queued work that never reaches encoding retires through the owning ticket's
destructor. After native encoding succeeds, the command buffer must be
committed.
Do not rely on discarding an uncommitted MetalFX buffer to release framework
history or completion handlers. Rejected encoding leaves payload ownership with
the caller. Both successful and failed GPU completion retire accepted payloads.

## Native swapchain presentation v1

Query `IMTLDXGIFrameGeneration` (`8c7da702-f137-4c73-a790-62d79e921681`) from
the
native swapchain. Its slots follow IUnknown: `QueueFrameGeneration`,
`ResetFrameGeneration`, `GetFrameGenerationStatus`. Existing context interfaces
and descriptors keep their layouts and slots. Wine does not expose this
interface.

Call `ResetFrameGeneration` with a positive, increasing generation, then attach
`MTL_FRAME_GENERATION_PRESENT_DESC` (Size, Version=1, Generation, FrameId,
DeltaTime, Real, Generated). Real is required; Generated may be null during
warm-up. Resources must belong to the swapchain device, be single-sample 2D,
and match its format and dimensions. The whole-frame MetalFX spatial swapchain
rejects this route. Current R4 consumers use RGBA8, BGRA8 or RGBA16F.

Queue admission occurs before the corresponding interpolation submission, and
must be canceled with a newer reset if interpolation admission fails. The next
ordinary `Present` consumes the attached pair; no separate engine-side Present
or simulation-thread display wait is needed. Only one attachment can be waiting
for Present. At most three pairs may be pending across all reset generations;
full admission returns `DXGI_ERROR_WAS_STILL_DRAWING`. Frame IDs increase within
a generation. The caller should preflight interpolation capacity before
attaching
a pair; any failed interpolation after attachment must cancel it before
`Present`
can consume an unproduced output. Immutable textures are translated into native
allocation snapshots
with the normal dependency tracking. The source command buffer waits/updates
its presentation-boundary fences without acquiring drawables. Generated output
stays private.

FG source work commits without waiting for drawable acquisition. The serial
presentation queue waits for source GPU completion and the previous pair's
retirement before acquiring the real drawable, then its optional generated
partner. A separate Metal 3 command queue encodes both normal conversion passes
and commits them before presentation. Source completion is the explicit GPU
ordering boundary for the immutable, untracked input allocations; conversion
completion precedes handoff. No GPU wait depends on a future source submission.
The normal presentation shader applies the same gamma, HDR/EDR, color and scale
conversion to both images, using each acquired drawable's actual dimensions.
The payload retains the layer, source allocation snapshots, pipelines, metadata
and gamma LUT version; ramp updates allocate a new LUT rather than overwriting
queued inputs. Format/resize changes still require a generation reset.

A missing generated drawable preserves the converted real path. Missing real
drawables retire without a generated present. Source/conversion GPU errors
cancel the pair; interpolation failures suppress generated content. A serial
queue orders admitted pairs even when completion callbacks arrive out of order.
It does not acquire the next pair's drawables until the previous pair's callbacks
retire. Pair admission, input snapshots and producer latency remain owned across
both GPU stages and both presentation callbacks. Drawable references transfer to
the timed handoff blocks and are released after use, independently of the
longer-lived input payload.

Planned prior real deadlines, source DeltaTime and the existing minimum real
cadence determine targets. The first generated pair establishes a timeline with
half an interval of spacing; real-only history warm-up does not consume that
initial spacing. Subsequent deadlines advance from the planned target, never
from actual `presentedTime`, except for the selected minimum real cadence floor.
Display/timer lateness must not feed back into the
producer's measured DeltaTime and accumulate presentation latency. If conversion
finishes after a midpoint's deadline, that pair presents only its real image at
the planned real deadline, or immediately if that too is late (reason 5).
Actual feedback still controls admission/resource retirement and pair ordering.
Timers hand drawables to
CoreAnimation
only when due, checking reset generation under the same lock as invalidation.
The layer's existing display-sync policy determines scanout. This has no 60 Hz
clamp, fixed base-rate gate or custom real-frame dropping policy. The ordinary
path retains its existing `afterMinimumDuration:` behavior; that argument is the
previous drawable's minimum duration, not a target timestamp.

`GetFrameGenerationStatus` takes Size/Version=1 plus the queried Generation and
FrameId. `S_FALSE` means the queried pair still owns resources; `S_OK` means it
has retired (or was never admitted). The existing DXMT producer frame-latency
fence signals when an FG presentation
payload retires, rather than at its rendering command buffer's GPU completion.
`PresentBoundary` uses an effective FG allowance of `min(configured latency, 2)`
older frames, leaving a slot for the next source frame in the three-pair bound.
This is the existing producer wait; the saved latency and display-sync choices
are unchanged, and ordinary frames still complete at GPU completion. The fence
publishes progress only up to the oldest retained FG frame: a newer ordinary or
secondary-view frame cannot bypass its presentation wait. This preserves the
three-pair bound across mixed presentation paths and avoids busy/reset churn.
The fence has
shared lifetime independent of the queue object. Native retirement removes
admission before releasing the payload, so a woken producer sees the freed slot.

Status also reports total Pending, Reason,
actual RealCount/GeneratedCount and latest real/generated presented timestamps.
A history texture's consumer can be a later pair, so consumers must query the
last pair using a slot, not only its original frame. Normal pairs retain their
payload until both generated and real callbacks complete, including reversed
callback arrival. Reset acceptance runs on the same serial queue as the complete
driver handoff, closing the gap between generation validation and `present`.
External reset callers wait for the acquisition/conversion and driver handoff
boundary, not for GPU completion, scanout or presentation feedback. A blocked
`nextDrawable` can delay reset acceptance, but cannot block source submission.
Queue-local reset executes directly to permit reentry;
neither the queue wait nor the driver call holds the state mutex.
Reset/teardown cancels future timers. Canceled pairs retain
inputs through GPU completion, then release them even if an occluded window
never reports presentation. A drawable already handed to CoreAnimation cannot
be withdrawn; later stale partners are canceled before handoff.

Reason values: 0 active, 1 capacity, 2 reset/stale, 3 GPU/interpolation failure,
4 no real drawable, 5 missed midpoint, 6 inactive/minimized, 7 real-only
warm-up.
No interpolation/admission HRESULT alone proves that an image reached a display.

When `DXMT_STATS_LOG` names an existing directory, the native presenter writes
`frame-generation-<pid>-<state>.csv` with `source`, ordinary encode/present,
admit, GPU-complete, generated/real feedback and retire events. All times use
the
CoreAnimation monotonic clock. Source and feedback identities permit matched
FG-off/on presentation-latency proxies; they do not measure physical input
delay.
FG adds `source_scheduled` (deferred job registration), `source_submitted`
(Metal scheduled callback), `source_complete`, `drawable_begin`/`drawable_end`,
`conversion_submit` and `gpu_complete` events. Source completion is logged on
the completion thread before serial dispatch, so a blocked acquisition cannot
inflate it. `source_gpu_begin`/`source_gpu_end` and
`conversion_gpu_begin`/`conversion_gpu_end` use the command buffers' GPU
execution timestamps (zero means unavailable). Subtract each GPU pair for its
cost and the drawable event pair for acquisition/conversion CPU time; compare
existing source commit statistics separately. FG conversion is no longer part
of the source buffer's GPU/drawable-wait statistics. Feedback intervals measure
cadence; `source` to real feedback is a presentation-latency proxy. These are
separate quantities. `target_real` and, when eligible, `target_generated` log
planned deadlines on the same clock; their timestamps may be in the future.
Logging is opt-in.

## Verification and limits

The engine's `XRay.FrameInterpolationGpuSample` calls this actual D3D interface.
It checks all nine horizontal/vertical/diagonal and no/separate/composited-UI
combinations, lower-resolution depth/motion, FP16 color, resets, warm-up,
three-submission backpressure, invalid requests, deferred rejection and early
release of caller-owned inputs. Readback checks the known moving interior and
opaque UI within one 8-bit channel unit. Disocclusions are not asserted exact.

`tests/frame_interpolation_lifetime.mm` checks queued cancellation, late
callback
ordering, native rejection ownership and exactly-once GPU payload retirement.
The same lifetime check now exercises the actual native presentation state and
scheduler with callback-controlled drawable doubles: the three-pair bound,
stale/duplicate rejection, canceled GPU work, missing drawables, both-feedback
retirement, canceled delayed partners, late driver callbacks and reordered GPU
completion. Delayed-feedback cases also hold the producer latency fence after
GPU completion and after the first drawable callback, then verify admission is
reusable before payload release can signal the fence. Reset must similarly wake
the existing wait after canceling GPU-ready admission. The retirement-order
assertion fails against the prior presenter. These checks establish
ownership/order policy, not live scanout.
Deferred coverage additionally blocks acquisition while three real source
command buffers complete, preserving the three-pair bound and unreusable input
payloads. It verifies source-to-conversion GPU visibility, reset before source
completion, reset during blocked acquisition and conversion GPU work, missing
real/generated drawables, reversed converted feedback and teardown without
feedback. Metal API validation passes. A logged synthetic run held acquisition
for 23.5 ms while all three source buffers completed before release; that
controlled wait establishes progress, not drawable-pool performance.
These checks do not establish live-game appearance, display cadence or input
latency.
Late-feedback pacing coverage verifies that a delayed callback does not shift
the next planned deadline, including initial real-only warm-up and a missed
midpoint that retains its real deadline and payload lifetime, plus preservation
of the selected minimum real cadence after delayed feedback. The prior native
presenter fails the late-feedback assertion. This is scheduler regression
evidence; production off/on timing still requires an owner run.
The observed machine is an M1 Pro running macOS 27.0.1. Deployment-target/API
checks use 26.0; runtime behavior on macOS 26 is unobserved.

The standalone native prototype's 1440p GPU command buffers took approximately
20–32 ms including uploads and readback. These small synthetic runs are not an
isolated interpolation benchmark or a game performance prediction. Measure
presentation and remaining GPU headroom during consumer integration.

## Source map

- `src/d3d11/d3d11_interfaces.hpp`: versioned extension and descriptor/status
ABI.
- `src/d3d11/d3d11_context_impl.cpp`: validation, admission and stream
submission.
- `src/dxmt/dxmt_frame_interpolation.hpp`: ownership, history and completion
state.
- `src/dxmt/dxmt_context.cpp`: dependency tracking and encoding order.
- `src/winemetal/frame_interpolation.h`: native Metal boundary.
- `src/nativemetal/frame_interpolation.c`: MetalFX creation and completion
bridge.

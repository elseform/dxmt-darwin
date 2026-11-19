#pragma once

#include "winemetal.h"

#ifdef __cplusplus
extern "C" {
#endif

// Native Darwin interface. Texture dimensions and usage are validated before
// encoding; callers retain immutable input contents until GPU completion.
struct WMTFrameInterpolationInfo {
  enum WMTPixelFormat color_format, output_format, depth_format, motion_format, ui_format;
  uint32_t input_width, input_height, output_width, output_height;
  obj_handle_t scaler;
};

struct WMTFrameInterpolationUsage {
  uint64_t color, output, depth, motion, ui;
  bool scaler_linked;
};

struct WMTFrameInterpolationProps {
  float motion_scale_x, motion_scale_y, jitter_x, jitter_y;
  float delta_time, near_plane, far_plane, field_of_view, aspect_ratio;
  bool reset, depth_reversed, ui_composited;
};

struct WMTFrameInterpolationTextures {
  obj_handle_t color, previous_color, depth, motion, ui, output, fence;
};

typedef void (*WMTFrameInterpolationCompleted)(void *context, bool success, uint64_t error);
typedef void (*WMTFrameInterpolationRelease)(void *context);

bool WMTFrameInterpolationSupported(obj_handle_t device);
obj_handle_t WMTFrameInterpolationCreate(obj_handle_t device, const struct WMTFrameInterpolationInfo *info,
                                       struct WMTFrameInterpolationUsage *usage);
// On true, the caller must commit the command buffer. Its completion handler
// owns context, calls completed, then release exactly once. On false, ownership
// stays with the caller. Cancel queued work before native encoding, not after.
bool WMTFrameInterpolationEncode(obj_handle_t interpolator, obj_handle_t command_buffer,
                                const struct WMTFrameInterpolationTextures *textures,
                                const struct WMTFrameInterpolationProps *props,
                                WMTFrameInterpolationCompleted completed,
                                WMTFrameInterpolationRelease release, void *context);

#ifdef __cplusplus
}
#endif

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#include <math.h>
#include "../winemetal/frame_interpolation.h"

extern MTLPixelFormat to_metal_pixel_format(enum WMTPixelFormat format);

static bool matching_layout(id<MTLFXFrameInterpolator> fx, const struct WMTFrameInterpolationInfo *info) {
  return fx && fx.inputWidth == info->input_width && fx.inputHeight == info->input_height &&
    fx.outputWidth == info->output_width && fx.outputHeight == info->output_height &&
    fx.colorTextureFormat == to_metal_pixel_format(info->color_format) &&
    fx.outputTextureFormat == to_metal_pixel_format(info->output_format) &&
    fx.depthTextureFormat == to_metal_pixel_format(info->depth_format) &&
    fx.motionTextureFormat == to_metal_pixel_format(info->motion_format) &&
    fx.uiTextureFormat == to_metal_pixel_format(info->ui_format);
}

// Completed buffers retire the payload immediately, rather than extending its
// resource lifetime through the framework's command-buffer/history caches.
@interface WMTFrameInterpolationToken : NSObject {
@public
  void *context;
  WMTFrameInterpolationCompleted completed;
  WMTFrameInterpolationRelease release_context;
}
@end

@implementation WMTFrameInterpolationToken
- (void)dealloc {
  if (context && release_context) release_context(context);
  [super dealloc];
}
@end

bool WMTFrameInterpolationSupported(obj_handle_t device) {
  return device && [MTLFXFrameInterpolatorDescriptor supportsDevice:(id<MTLDevice>)device];
}

obj_handle_t WMTFrameInterpolationCreate(obj_handle_t device, const struct WMTFrameInterpolationInfo *info,
                                       struct WMTFrameInterpolationUsage *usage) {
  if (!info || !usage || !info->input_width || !info->input_height ||
      !info->output_width || !info->output_height || !WMTFrameInterpolationSupported(device))
    return 0;
  MTLFXFrameInterpolatorDescriptor *desc = [MTLFXFrameInterpolatorDescriptor new];
  desc.colorTextureFormat = to_metal_pixel_format(info->color_format);
  desc.outputTextureFormat = to_metal_pixel_format(info->output_format);
  desc.depthTextureFormat = to_metal_pixel_format(info->depth_format);
  desc.motionTextureFormat = to_metal_pixel_format(info->motion_format);
  desc.uiTextureFormat = to_metal_pixel_format(info->ui_format);
  desc.inputWidth = info->input_width;
  desc.inputHeight = info->input_height;
  desc.outputWidth = info->output_width;
  desc.outputHeight = info->output_height;
  if (info->scaler) {
    id sc = (id)info->scaler;
    if ([sc conformsToProtocol:@protocol(MTLFXFrameInterpolatableScaler)]) {
      desc.scaler = (id<MTLFXFrameInterpolatableScaler>)sc;
    }
  }
  id<MTLFXFrameInterpolator> fx = nil;
  bool scaler_linked = false;
  if (desc.scaler) {
    fx = [desc newFrameInterpolatorWithDevice:(id<MTLDevice>)device];
    // A linked scaler can silently override the requested input dimensions.
    // A non-nil effect is not sufficient evidence that it accepts our inputs.
    if (matching_layout(fx, info)) {
      scaler_linked = true;
    } else {
      [fx release];
      desc.scaler = nil;
      fx = [desc newFrameInterpolatorWithDevice:(id<MTLDevice>)device];
    }
  } else {
    fx = [desc newFrameInterpolatorWithDevice:(id<MTLDevice>)device];
  }
  [desc release];
  if (!matching_layout(fx, info)) { [fx release]; return 0; }
  *usage = (struct WMTFrameInterpolationUsage){fx.colorTextureUsage, fx.outputTextureUsage,
    fx.depthTextureUsage, fx.motionTextureUsage, fx.uiTextureUsage, scaler_linked};
  return (obj_handle_t)fx;
}

static bool compatible(id<MTLTexture> texture, MTLPixelFormat format,
                       NSUInteger width, NSUInteger height, MTLTextureUsage usage) {
  return texture && texture.textureType == MTLTextureType2D && texture.sampleCount == 1 &&
    texture.pixelFormat == format && texture.width == width && texture.height == height &&
    (texture.usage & usage) == usage;
}

bool WMTFrameInterpolationEncode(obj_handle_t interpolator, obj_handle_t command_buffer,
                                const struct WMTFrameInterpolationTextures *textures,
                                const struct WMTFrameInterpolationProps *props,
                                WMTFrameInterpolationCompleted completed,
                                WMTFrameInterpolationRelease release, void *context) {
  if (!interpolator || !command_buffer || !textures || !props || !release || !completed)
    return false;
  id<MTLFXFrameInterpolator> fx = (id<MTLFXFrameInterpolator>)interpolator;
  id<MTLCommandBuffer> buffer = (id<MTLCommandBuffer>)command_buffer;
  id<MTLTexture> color = (id<MTLTexture>)textures->color;
  id<MTLTexture> previous = (id<MTLTexture>)textures->previous_color;
  id<MTLTexture> depth = (id<MTLTexture>)textures->depth;
  id<MTLTexture> motion = (id<MTLTexture>)textures->motion;
  id<MTLTexture> ui = (id<MTLTexture>)textures->ui;
  id<MTLTexture> output = (id<MTLTexture>)textures->output;
  if (buffer.status >= MTLCommandBufferStatusCommitted ||
      !compatible(color, fx.colorTextureFormat, fx.outputWidth, fx.outputHeight, fx.colorTextureUsage) ||
      !compatible(previous, fx.colorTextureFormat, fx.outputWidth, fx.outputHeight, fx.colorTextureUsage) ||
      !compatible(depth, fx.depthTextureFormat, fx.inputWidth, fx.inputHeight, fx.depthTextureUsage) ||
      !compatible(motion, fx.motionTextureFormat, fx.inputWidth, fx.inputHeight, fx.motionTextureUsage) ||
      !compatible(output, fx.outputTextureFormat, fx.outputWidth, fx.outputHeight, fx.outputTextureUsage) ||
      output.storageMode != MTLStorageModePrivate ||
      (ui && !compatible(ui, fx.uiTextureFormat, fx.outputWidth, fx.outputHeight, fx.uiTextureUsage)) ||
      (props->ui_composited && !ui) || output == color || output == previous || output == ui ||
      output == depth || output == motion ||
      !isfinite(props->delta_time) || props->delta_time <= 0 ||
      !isfinite(props->near_plane) || props->near_plane <= 0 ||
      !isfinite(props->far_plane) || props->far_plane <= props->near_plane ||
      !isfinite(props->field_of_view) || props->field_of_view <= 0 || props->field_of_view >= 180 ||
      !isfinite(props->aspect_ratio) || props->aspect_ratio <= 0 ||
      !isfinite(props->motion_scale_x) || !isfinite(props->motion_scale_y) ||
      !isfinite(props->jitter_x) || !isfinite(props->jitter_y))
    return false;

  fx.colorTexture = color;
  fx.prevColorTexture = previous;
  fx.depthTexture = depth;
  fx.motionTexture = motion;
  fx.uiTexture = ui;
  fx.outputTexture = output;
  fx.fence = (id<MTLFence>)textures->fence;
  fx.motionVectorScaleX = props->motion_scale_x;
  fx.motionVectorScaleY = props->motion_scale_y;
  fx.jitterOffsetX = props->jitter_x;
  fx.jitterOffsetY = props->jitter_y;
  fx.deltaTime = props->delta_time;
  fx.nearPlane = props->near_plane;
  fx.farPlane = props->far_plane;
  fx.fieldOfView = props->field_of_view;
  fx.aspectRatio = props->aspect_ratio;
  fx.shouldResetHistory = props->reset;
  fx.depthReversed = props->depth_reversed;
  fx.uiTextureComposited = props->ui_composited;
  [fx encodeToCommandBuffer:buffer];

  WMTFrameInterpolationToken *token = [WMTFrameInterpolationToken new];
  token->context = context;
  token->completed = completed;
  token->release_context = release;
  [buffer addCompletedHandler:^(id<MTLCommandBuffer> finished) {
    void *payload = token->context;
    token->context = NULL;
    token->completed(payload, finished.status == MTLCommandBufferStatusCompleted,
                     finished.error ? (uint64_t)finished.error.code : 0);
    token->release_context(payload);
  }];
  [token release];
  return true;
}

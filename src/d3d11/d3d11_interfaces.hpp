#pragma once
#include "com/com_guid.hpp"
#include "d3d11.h"

struct MTL_TEMPORAL_UPSCALE_D3D11_DESC {
  UINT InputContentWidth; // can be 0, which means full width
  UINT InputContentHeight; // can be 0, which means full height
  UINT ColorSubrectBaseX;
  UINT ColorSubrectBaseY;
  UINT DepthSubrectBaseX;
  UINT DepthSubrectBaseY;
  UINT MotionVectorSubrectBaseX;
  UINT MotionVectorSubrectBaseY;
  UINT OutputSubrectBaseX;
  UINT OutputSubrectBaseY;
  BOOL AutoExposure;
  BOOL InReset;
  BOOL DepthReversed;
  BOOL MotionVectorInDisplayRes;
  ID3D11Resource *Color;
  ID3D11Resource *Depth;
  ID3D11Resource *MotionVector;
  ID3D11Resource *Output;
  FLOAT MotionVectorScaleX;
  FLOAT MotionVectorScaleY;
  FLOAT PreExposure;
  ID3D11Resource *ExposureTexture;
  FLOAT JitterOffsetX;
  FLOAT JitterOffsetY;
  // Optional single-channel mask at Color size: 0 keeps history, 1 ignores it.
  ID3D11Resource *ReactiveMask;
};

DEFINE_COM_INTERFACE("43ace3ce-1956-448b-a4eb-aee68bdeb283",
                     IMTLD3D11ContextExt)
    : public IUnknown{
   virtual HRESULT STDMETHODCALLTYPE TemporalUpscale(const MTL_TEMPORAL_UPSCALE_D3D11_DESC *pDesc) = 0;
   virtual void STDMETHODCALLTYPE BeginUAVOverlap() = 0;
   virtual void STDMETHODCALLTYPE EndUAVOverlap() = 0;
};

typedef enum MTL_FEATURE {
  MTL_FEATURE_METALFX_TEMPORAL_SCALER = 0,
  MTL_FEATURE_METALFX_SPATIAL_SCALER = 1,
  MTL_FEATURE_METALFX_FRAME_INTERPOLATION = 2,
} MTL_FEATURE;

DEFINE_COM_INTERFACE("19a8e35a-38be-418f-94e3-9f7323936870", IMTLD3D11ContextExt1) : public IMTLD3D11ContextExt {
  virtual HRESULT STDMETHODCALLTYPE CheckFeatureSupport(
      MTL_FEATURE Feature, void *pFeatureSupportData, UINT FeatureSupportDataSize
  ) = 0;
};

struct MTL_SPATIAL_UPSCALE_D3D11_DESC {
  ID3D11Resource *Color;  // input, 2D, single sample
  ID3D11Resource *Output; // render target usage, larger than or equal to Color in both dimensions
};

DEFINE_COM_INTERFACE("5d8b3f0c-6a2e-4c1f-9b47-2e0a8c91f6d3", IMTLD3D11ContextExt2) : public IMTLD3D11ContextExt1 {
  // Scales Color into Output with MetalFX Spatial on the context's own command
  // stream. Returns E_FAIL with no GPU work submitted when the device lacks the
  // scaler, the textures are unsupported, or scaler creation fails.
  virtual HRESULT STDMETHODCALLTYPE SpatialUpscale(const MTL_SPATIAL_UPSCALE_D3D11_DESC *pDesc) = 0;
};

// Diagnostic request, restricted to immediate contexts. Capture is consumed by the
// next valid temporal submission, even if loading-screen chunks precede it.
DEFINE_COM_INTERFACE("b1d82f74-52ad-49cc-93d7-72f8e9a04136", IMTLD3D11ContextExt3) : public IMTLD3D11ContextExt2 {
  virtual HRESULT STDMETHODCALLTYPE CaptureNextTemporalUpscale() = 0;
};

// Version 1 requires immutable, single-sample textures. S_FALSE accepts warm-up
// work while the caller presents only its real frame. No presentation is added
// by this method; the caller owns the generated output and its presentation.
struct MTL_FRAME_INTERPOLATION_D3D11_DESC {
  UINT Size, Version;
  UINT64 Generation, FrameId, PreviousFrameId;
  BOOL Reset, DepthReversed, UIComposited;
  FLOAT MotionScaleX, MotionScaleY, JitterX, JitterY;
  FLOAT DeltaTime, NearPlane, FarPlane, FieldOfView, AspectRatio;
  ID3D11Resource *Color, *PreviousColor, *Depth, *Motion, *UI, *Output;
};

struct MTL_FRAME_INTERPOLATION_D3D11_STATUS {
  UINT Size, Version, Phase, Pending;
  BOOL Ready;
  UINT64 Generation, QueuedFrame, CompletedGeneration, CompletedFrame;
  UINT64 FailedGeneration, FailedFrame, Error;
};

enum MTL_FRAME_INTERPOLATION_PHASE {
  MTL_FRAME_INTERPOLATION_IDLE = 0,
  MTL_FRAME_INTERPOLATION_QUEUED = 1,
  MTL_FRAME_INTERPOLATION_WARMING = 2,
  MTL_FRAME_INTERPOLATION_COMPLETED = 3,
  MTL_FRAME_INTERPOLATION_FAILED = 4,
  MTL_FRAME_INTERPOLATION_CANCELED = 5,
};

DEFINE_COM_INTERFACE("2a390d61-84a3-4d51-bc91-326c1ea26573", IMTLD3D11ContextExt4) : public IMTLD3D11ContextExt3 {
  virtual HRESULT STDMETHODCALLTYPE InterpolateFrame(const MTL_FRAME_INTERPOLATION_D3D11_DESC *desc) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFrameInterpolationStatus(MTL_FRAME_INTERPOLATION_D3D11_STATUS *status) = 0;
};

// MSC draws run Metal Shader Converter libraries inside the context's command
// stream. A binding places one bound D3D11 SRV, constant buffer or sampler of the
// shader's stage into its 24-byte top-level argument buffer entry. An SRV is a
// texture, or a raw or structured buffer; a typed buffer SRV rejects the draw.
enum MTL_MSC_BINDING_TYPE : UINT {
  MTL_MSC_BINDING_SRV = 0,
  MTL_MSC_BINDING_CBV = 1,
  MTL_MSC_BINDING_SAMPLER = 2,
};

struct MTL_MSC_BINDING {
  UINT Type;   // MTL_MSC_BINDING_TYPE
  UINT Slot;   // D3D11 register of the shader's stage
  UINT Offset; // byte offset of the entry in the top-level argument buffer
};

struct MTL_MSC_VERTEX_ATTRIBUTE {
  UINT Index;         // Metal attribute index from the converter's reflection
  DXGI_FORMAT Format;
  UINT Offset;        // byte offset in the attribute's vertex buffer
};

struct MTL_MSC_PIPELINE_D3D11_DESC {
  UINT Size; // sizeof(MTL_MSC_PIPELINE_D3D11_DESC)
  const void *VertexLibrary;
  UINT64 VertexLibrarySize;
  const void *PixelLibrary;
  UINT64 PixelLibrarySize;
  const MTL_MSC_BINDING *VertexBindings;
  UINT NumVertexBindings;
  UINT VertexTableSize;
  const MTL_MSC_BINDING *PixelBindings;
  UINT NumPixelBindings;
  UINT PixelTableSize;
  const MTL_MSC_VERTEX_ATTRIBUTE *Attributes;
  UINT NumAttributes;
  UINT VertexStride;
  // UNKNOWN selects a color-only pass.
  DXGI_FORMAT DepthStencilFormat;
  // Zero targets is a depth-only pass; the converted fragment shader still
  // runs, so discard in the source still applies. RenderTargetFormats[i] may
  // be UNKNOWN below NumRenderTargets for a slot that stays unbound.
  UINT NumRenderTargets;
  DXGI_FORMAT RenderTargetFormats[8];
  // Optional per-instance attributes in vertex buffer slot 1, one step per
  // instance. Zero attributes keep the pipeline per-vertex only.
  const MTL_MSC_VERTEX_ATTRIBUTE *InstanceAttributes;
  UINT NumInstanceAttributes;
  UINT InstanceStride;
  // Bit i is set when the pixel shader writes SV_Target i. Attachments it
  // does not write keep their contents.
  UINT PixelOutputMask;
  UINT Flags; // MTL_MSC_PIPELINE_FLAG_*
};

enum MTL_MSC_PIPELINE_FLAG : UINT {
  // The vertex library reads SV_VertexID or SV_InstanceID. Each draw passes
  // the converter's draw arguments and index type in vertex slots 4 and 5.
  MTL_MSC_PIPELINE_FLAG_DRAW_PARAMS = 1,
};

// Draws with viewport 0, vertex buffer slot 0 (and slot 1 for instanced
// pipelines), the index buffer and reflected VS/PS resources. The bound RTVs,
// depth/stencil view, blend state, blend factor, scissor, depth/stencil and
// rasterizer state apply as for a translated draw. Unbound SRVs, constant
// buffers and samplers read as DXMT's translated draws read them. The D3D11
// state is left unchanged.
struct MTL_MSC_DRAW_D3D11_DESC {
  UINT Size; // sizeof(MTL_MSC_DRAW_D3D11_DESC)
  UINT Flags; // MTL_MSC_DRAW_FLAG_*
  UINT64 Pipeline;
  UINT IndexCount, StartIndex;
  INT BaseVertex;
  // As DrawIndexedInstanced; plain draws pass 1.
  UINT InstanceCount, StartInstance;
  // When the bound state is rejected, the reason is written here,
  // NUL-terminated and truncated to ReasonSize.
  char *Reason;
  UINT ReasonSize;
};

enum MTL_MSC_DRAW_FLAG : UINT {
  // As Draw/DrawInstanced: IndexCount is the vertex count and StartIndex the
  // start vertex; BaseVertex is ignored and no index buffer is read.
  MTL_MSC_DRAW_FLAG_NON_INDEXED = 1,
};

DEFINE_COM_INTERFACE("e74b97ab-af3b-4a6f-9920-dc03541e74a2", IMTLD3D11ContextExt5) : public IMTLD3D11ContextExt4 {
  virtual HRESULT STDMETHODCALLTYPE CreateMSCPipeline(const MTL_MSC_PIPELINE_D3D11_DESC *desc, UINT64 *pipeline) = 0;
  virtual void STDMETHODCALLTYPE DestroyMSCPipeline(UINT64 pipeline) = 0;
  virtual HRESULT STDMETHODCALLTYPE DrawMSCIndexed(const MTL_MSC_DRAW_D3D11_DESC *desc) = 0;
};

DEFINE_COM_INTERFACE("efc77ae6-2179-4c0a-b844-7661ca0dcde7", IMTLD3D11DeviceExt)
    : public IUnknown {
  virtual void STDMETHODCALLTYPE SetShaderExtensionSlot(UINT Slot) = 0;
};

// One-shot immutable real/generated pair consumed by the next ordinary Present.
struct MTL_FRAME_GENERATION_PRESENT_DESC {
  UINT Size, Version;
  UINT64 Generation, FrameId;
  FLOAT DeltaTime;
  ID3D11Resource *Real, *Generated;
};
struct MTL_FRAME_GENERATION_PRESENT_STATUS {
  UINT Size, Version;
  UINT64 Generation, FrameId;
  UINT Pending, Reason;
  UINT64 RealCount, GeneratedCount;
  double LastRealTime, LastGeneratedTime;
};
DEFINE_COM_INTERFACE("8c7da702-f137-4c73-a790-62d79e921681", IMTLDXGIFrameGeneration) : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE QueueFrameGeneration(const MTL_FRAME_GENERATION_PRESENT_DESC *desc) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetFrameGeneration(UINT64 generation) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFrameGenerationStatus(MTL_FRAME_GENERATION_PRESENT_STATUS *status) = 0;
};

// Separate versioned interface: existing device extension vtables stay unchanged.
// Prepare is synchronous. Callback false / Cancel stops new submissions; all
// submitted work is joined before Prepare returns. No draw or swapchain needed.
struct MTL_PIPELINE_PREPARATION_STATUS {
  UINT Size, Version, Completed, Total, Failed, Unsupported;
  BOOL Canceled;
};
typedef BOOL (STDMETHODCALLTYPE *MTL_PIPELINE_PROGRESS)(const MTL_PIPELINE_PREPARATION_STATUS*, void*);
DEFINE_COM_INTERFACE("283c9e55-3d63-4f5f-bace-5e06255e8f41", IMTLD3D11PipelinePreparation1) : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE PreparePipelines(MTL_PIPELINE_PROGRESS callback, void* context) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPipelinePreparationStatus(MTL_PIPELINE_PREPARATION_STATUS* status) = 0;
  virtual void STDMETHODCALLTYPE CancelPipelinePreparation() = 0;
};

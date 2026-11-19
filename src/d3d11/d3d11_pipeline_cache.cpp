#include "d3d11_pipeline_cache.hpp"
#include "d3d11_pipeline_store.hpp"
#include "airconv_public.h"
#include "d3d11_device.hpp"
#include "d3d11_shader.hpp"
#include "d3d11_pipeline.hpp"
#include "dxmt_shader_cache.hpp"
#include "dxmt_tasks.hpp"
#include "log/log.hpp"
#include "sha1/sha1_util.hpp"
#include "../d3d10/d3d10_shader.hpp"
#include "../d3d10/d3d10_input_layout.hpp"
#include <cstring>
#include <shared_mutex>

namespace dxmt {

class MTLD3D11InputLayout final
    : public MTLD3D11DeviceChild<IMTLD3D11InputLayout> {
public:
  MTLD3D11InputLayout(MTLD3D11Device *device, ManagedInputLayout input_layout)
      : MTLD3D11DeviceChild<IMTLD3D11InputLayout>(device),
        input_layout(input_layout), d3d10(this) {}

  ~MTLD3D11InputLayout() {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                           void **ppvObject) final {
    if (ppvObject == nullptr)
      return E_POINTER;

    *ppvObject = nullptr;

    if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3D11DeviceChild) ||
        riid == __uuidof(ID3D11InputLayout) ||
        riid == __uuidof(IMTLD3D11InputLayout)) {
      *ppvObject = ref(this);
      return S_OK;
    }

    if (riid == __uuidof(ID3D10DeviceChild) ||
        riid == __uuidof(ID3D10InputLayout)) {
      *ppvObject = ref(&d3d10);
      return S_OK;
    }

    if (logQueryInterfaceError(__uuidof(ID3D11InputLayout), riid)) {
      WARN("D3D311InputLayout: Unknown interface query ", str::format(riid));
    }

    return E_NOINTERFACE;
  };

  ManagedInputLayout GetManagedInputLayout() override { return input_layout; }

private:
  ManagedInputLayout input_layout;
  MTLD3D10InputLayout d3d10;
};

template <> struct task_trait<ThreadpoolWork *> {
  ThreadpoolWork *run_task(ThreadpoolWork *task) {
    // Drain Metal temporaries after each task, before worker thread teardown.
    auto pool = WMT::MakeAutoreleasePool();
    return task->RunThreadpoolWork();
  }
  bool get_done(ThreadpoolWork *task) { return task->GetIsDone(); }
  void set_done(ThreadpoolWork *task) { task->SetIsDone(true); }
};

class PipelineCache : public MTLD3D11PipelineCacheBase {

  class CachedSM50Shader final : public Shader {
    PipelineCache *cache;
    sm50_shader_t shader = nullptr;
    Sha1Digest sha1_;
    MTL_SHADER_REFLECTION reflection_;
    MTL_SM50_SHADER_ARGUMENT *arguments_info_buffer;
    std::unordered_map<ShaderVariant, std::unique_ptr<CompiledShader>> variants;

  public:
    CachedSM50Shader(PipelineCache *cache, sm50_shader_t shader_transferred,
                     const Sha1Digest &hash, MTL_SHADER_REFLECTION &reflection)
        : cache(cache), shader(shader_transferred), sha1_(hash),
          reflection_(reflection) {
      if (reflection_.NumConstantBuffers + reflection_.NumArguments) {
        arguments_info_buffer = (MTL_SM50_SHADER_ARGUMENT *)malloc(
            sizeof(MTL_SM50_SHADER_ARGUMENT) *
            (reflection_.NumConstantBuffers + reflection_.NumArguments));
        SM50GetArgumentsInfo(shader, arguments_info_buffer,
                             arguments_info_buffer +
                                 reflection_.NumConstantBuffers);
      } else {
        arguments_info_buffer = nullptr;
      }
    }

    ~CachedSM50Shader() {
      if (shader) {
        SM50Destroy(shader);
#ifdef DXMT_DEBUG
        free(bytecode);
#endif
        if (arguments_info_buffer)
          free(arguments_info_buffer);
        shader = nullptr;
      }
    };

    CachedSM50Shader(CachedSM50Shader &&moved) = delete;
    CachedSM50Shader(const CachedSM50Shader &copy) = delete;

    virtual sm50_shader_t handle() { return shader; };
    virtual MTL_SHADER_REFLECTION &reflection() { return reflection_; }
    virtual MTL_SM50_SHADER_ARGUMENT *constant_buffers_info() {
      return arguments_info_buffer;
    };
    virtual MTL_SM50_SHADER_ARGUMENT *arguments_info() {
      return arguments_info_buffer + reflection_.NumConstantBuffers;
    };
    virtual CompiledShader *get_shader(ShaderVariant variant) {
      auto c = variants.insert({variant, nullptr});
      if (c.second) {
        c.first->second = std::visit(
            [=, this](auto var) {
              return CreateVariantShader(cache->device, this, var);
            },
            variant);
        cache->scheduler_.submit(c.first->second.get());
      }
      return c.first->second.get();
    }
    virtual const Sha1Digest &sha1() { return sha1_; };

#ifdef DXMT_DEBUG
    void *bytecode = nullptr;
    size_t bytecode_length = 0;

    virtual void dump() {
      std::fstream dump_out;
      dump_out.open("shader_dump_" + sha1_.string() + ".cso",
                    std::ios::out | std::ios::binary);
      if (dump_out) {
        dump_out.write((char *)bytecode, bytecode_length);
      }
      dump_out.close();
      WARN("shader dumped to ./shader_dump_" + sha1_.string() + ".cso");
    }
#else
    virtual void dump() {}
#endif

    virtual WMT::Reference<WMT::DispatchData> find_cached_variant(Sha1Digest &variant_digest) final {
      auto reader = cache->scache_.getReader();
      if (reader)
        return reader->get(std::make_pair(sha1_, variant_digest));
      return {};
    };
    virtual void update_cached_variant(Sha1Digest &variant_digest, WMT::DispatchData data) final {
      auto writer = cache->scache_.getWriter();
      if (writer)
        writer->set(std::make_pair(sha1_, variant_digest), data);
    }
  };

  class CachedInputLayout final : public InputLayout {
  private:
  public:
    CachedInputLayout(
        std::vector<MTL_SHADER_INPUT_LAYOUT_ELEMENT_DESC> &&attributes,
        uint32_t input_slot_mask)
        : attributes_(attributes), input_slot_mask_(input_slot_mask) {
      Sha1HashState h;
      h.update(input_slot_mask);
      h.update(attributes_.size());
      for (auto &el : attributes_) {
        h.update(el);
      }
      sha1_ = h.final();
    }

    virtual uint32_t input_slot_mask() final { return input_slot_mask_; }

    virtual uint32_t input_layout_element(
        MTL_SHADER_INPUT_LAYOUT_ELEMENT_DESC **ppElements) final {
      *ppElements = attributes_.data();
      return attributes_.size();
    }

    virtual Sha1Digest &sha1() final { return sha1_; }

    std::vector<MTL_SHADER_INPUT_LAYOUT_ELEMENT_DESC> attributes_;
    Sha1Digest sha1_;
    uint32_t input_slot_mask_;
  };

  PipelineStore store_;
  std::mutex preparation_mutex_, progress_mutex_;
  std::atomic_bool canceled_ = false;
  MTL_PIPELINE_PREPARATION_STATUS progress_{sizeof(MTL_PIPELINE_PREPARATION_STATUS), 1};

  PipelineBytes describe(const MTL_GRAPHICS_PIPELINE_DESC& d) {
    PipelineBytes out;
    for (auto shader : {d.VertexShader, d.HullShader, d.DomainShader, d.GeometryShader, d.PixelShader}) {
      out.put(shader != nullptr);
      if (shader) out.digest(shader->sha1());
    }
    out.put(d.InputLayout != nullptr);
    if (d.InputLayout) {
      out.put(d.InputLayout->input_slot_mask());
      MTL_SHADER_INPUT_LAYOUT_ELEMENT_DESC* elements;
      auto count = d.InputLayout->input_layout_element(&elements); out.put(count);
      for (unsigned i = 0; i < count; ++i) {
        auto& e = elements[i];
        out.put(e.Index); out.put(e.Slot); out.put(e.Offset); out.put(e.Format);
        out.put(e.StepFunction); out.put(e.InstanceStepRate);
      }
    }
    out.put(d.BlendState != nullptr);
    if (d.BlendState) {
      D3D11_BLEND_DESC1 blend{}; d.BlendState->GetDesc1(&blend);
      out.put(blend.AlphaToCoverageEnable); out.put(blend.IndependentBlendEnable);
      for (auto& t : blend.RenderTarget) {
        out.put(t.BlendEnable); out.put(t.LogicOpEnable); out.put(t.SrcBlend); out.put(t.DestBlend);
        out.put(t.BlendOp); out.put(t.SrcBlendAlpha); out.put(t.DestBlendAlpha); out.put(t.BlendOpAlpha);
        out.put(t.LogicOp); out.put(t.RenderTargetWriteMask);
      }
    }
    out.put(d.SOLayout != nullptr);
    if (d.SOLayout) {
      uint32_t strides[4]; MTL_SHADER_STREAM_OUTPUT_ELEMENT_DESC* elements;
      auto count = d.SOLayout->GetStreamOutputElements(&elements, strides);
      out.put(d.SOLayout->RasterizedStream());
      for (auto stride : strides) out.put(stride);
      out.put(count);
      for (unsigned i = 0; i < count; ++i) {
        auto& e = elements[i]; out.put(e.Register); out.put(e.Component); out.put(e.OutputSlot); out.put(e.Offset);
      }
    }
    out.put(d.NumColorAttachments);
    for (unsigned i = 0; i < 8; ++i) out.put(i < d.NumColorAttachments ? d.ColorAttachmentFormats[i] : WMTPixelFormatInvalid);
    out.put(d.DepthStencilFormat); out.put(d.TopologyClass); out.put(d.RasterizationEnabled);
    out.put(d.SampleCount); out.put(d.GSStripTopology); out.put(d.IndexBufferFormat);
    out.put(d.SampleMask); out.put(d.GSPassthrough);
    // The production tessellation constructor derives its effective factor from
    // both shader reflection and these GPU/configuration limits.
    out.put(d.HullShader && device->GetMTLDevice().supportsFamily(WMTGPUFamilyApple9));
    return out;
  }

  ManagedShader restore_shader(PipelineBytes& in, uint32_t expected_stage) {
    if (!bounded(in, 1)) return nullptr;
    auto digest = in.digest(); auto bytes = store_.blob(digest);
    if (bytes.size() < 32) throw std::runtime_error("missing DXBC blob");
    auto word = [&](size_t offset) {
      if (offset > bytes.size() - 4) throw std::runtime_error("invalid DXBC offset");
      uint32_t v = 0; for (unsigned i = 0; i < 4; ++i) v |= uint32_t(bytes[offset + i]) << (8 * i); return v;
    };
    auto count = word(28);
    if (word(24) != bytes.size() || count > (bytes.size() - 32) / 4) throw std::runtime_error("invalid DXBC container");
    bool found = false;
    for (uint32_t i = 0; i < count; ++i) {
      auto offset = word(32 + i * 4); auto tag = word(offset);
      if (offset > bytes.size() - 8 || word(offset + 4) > bytes.size() - offset - 8) throw std::runtime_error("invalid DXBC chunk");
      if (tag == 0x52444853 || tag == 0x58454853) { // SHDR / SHEX
        if (word(offset + 4) < 4 || (word(offset + 8) >> 16) != expected_stage)
          throw std::runtime_error("DXBC stage mismatch");
        found = true;
      }
    }
    if (!found) throw std::runtime_error("missing DXBC shader chunk");
    auto shader = CreateShader(bytes.data(), bytes.size());
    if (!shader) throw std::runtime_error("cannot restore shader");
    return shader;
  }
  static uint32_t bounded(PipelineBytes& in, uint32_t max) {
    auto v = in.get(); if (v > max) throw std::runtime_error("invalid pipeline field"); return v;
  }
  MTL_GRAPHICS_PIPELINE_DESC restore(PipelineBytes& in, Com<IMTLD3D11BlendState>& blend,
      Com<IMTLD3D11StreamOutputLayout>& so) {
    MTL_GRAPHICS_PIPELINE_DESC d{};
    d.VertexShader = restore_shader(in, 1); d.HullShader = restore_shader(in, 3);
    d.DomainShader = restore_shader(in, 4); d.GeometryShader = restore_shader(in, 2);
    d.PixelShader = restore_shader(in, 0);
    if (bounded(in, 1)) {
      auto mask = in.get(); auto count = bounded(in, 32);
      std::vector<MTL_SHADER_INPUT_LAYOUT_ELEMENT_DESC> elements(count);
      uint32_t actual_mask = 0;
      for (auto& e : elements) {
        e.Index = bounded(in, 31); e.Slot = bounded(in, 31); e.Offset = bounded(in, 2048);
        e.Format = bounded(in, WMTAttributeFormatFloatRGB9E5);
        if (!e.Format || e.Format == 43 || e.Format == 44) throw std::runtime_error("invalid input format");
        e.StepFunction = D3D11_INPUT_CLASSIFICATION(bounded(in, 1)); e.InstanceStepRate = bounded(in, 0x7fffffff);
        actual_mask |= 1u << e.Slot;
      }
      if (mask != actual_mask) throw std::runtime_error("invalid input slot mask");
      std::lock_guard lock(mutex_ia_);
      auto& layout = input_layouts[elements];
      if (!layout) layout = std::make_unique<CachedInputLayout>(std::vector(elements), mask);
      d.InputLayout = layout.get();
    }
    if (bounded(in, 1)) {
      D3D11_BLEND_DESC1 b{}; b.AlphaToCoverageEnable = bounded(in, 1); b.IndependentBlendEnable = bounded(in, 1);
      for (auto& t : b.RenderTarget) {
        t.BlendEnable = bounded(in, 1); t.LogicOpEnable = bounded(in, 1);
        t.SrcBlend = D3D11_BLEND(bounded(in, 19)); t.DestBlend = D3D11_BLEND(bounded(in, 19));
        t.BlendOp = D3D11_BLEND_OP(bounded(in, 5)); t.SrcBlendAlpha = D3D11_BLEND(bounded(in, 19));
        t.DestBlendAlpha = D3D11_BLEND(bounded(in, 19)); t.BlendOpAlpha = D3D11_BLEND_OP(bounded(in, 5));
        t.LogicOp = D3D11_LOGIC_OP(bounded(in, 15)); t.RenderTargetWriteMask = bounded(in, 15);
      }
      if (FAILED(AddBlendState(&b, &blend))) throw std::runtime_error("cannot restore blend state");
      d.BlendState = blend.ptr();
    }
    if (bounded(in, 1)) {
      MTL_STREAM_OUTPUT_DESC output{}; output.RasterizedStream = in.get();
      if (output.RasterizedStream != D3D11_SO_NO_RASTERIZED_STREAM && output.RasterizedStream > 3)
        throw std::runtime_error("invalid rasterized stream");
      for (auto& stride : output.Strides) stride = bounded(in, 2048);
      auto count = bounded(in, 512); output.Elements.resize(count);
      for (auto& e : output.Elements) {
        e.Register = in.get();
        if (e.Register != 0xffffffff && e.Register > 31) throw std::runtime_error("invalid stream output register");
        e.Component = bounded(in, 3);
        e.OutputSlot = bounded(in, 3); e.Offset = bounded(in, 2048);
      }
      if (FAILED(so_layouts.CreateStateObject(&output, &so))) throw std::runtime_error("cannot restore stream output");
      d.SOLayout = so.ptr();
    }
    auto pixel_format = [&] {
      auto value = in.get(); auto swizzle = value & WMTPixelFormatCustomSwizzle;
      if (swizzle != 0 && swizzle != WMTPixelFormatAlphaIsOne && swizzle != WMTPixelFormatR001Swizzle &&
          swizzle != WMTPixelFormat0R01Swizzle && swizzle != WMTPixelFormatGBARSwizzle)
        throw std::runtime_error("invalid format swizzle");
      if (value && uint32_t(device->GetMTLPixelFormatCapability(WMTPixelFormat(value))) == 0)
        throw std::runtime_error("unsupported pixel format");
      return WMTPixelFormat(value);
    };
    d.NumColorAttachments = bounded(in, 8);
    for (auto& format : d.ColorAttachmentFormats) format = pixel_format();
    d.DepthStencilFormat = pixel_format();
    d.TopologyClass = WMTPrimitiveTopologyClass(bounded(in, 3)); d.RasterizationEnabled = bounded(in, 1);
    d.SampleCount = bounded(in, 255);
    if (!d.SampleCount || !device->GetMTLDevice().supportsTextureSampleCount(d.SampleCount))
      throw std::runtime_error("unsupported sample count");
    d.GSStripTopology = bounded(in, 1); d.IndexBufferFormat = SM50_INDEX_BUFFER_FORMAT(bounded(in, 2));
    d.SampleMask = in.get(); d.GSPassthrough = in.get();
    if (bounded(in, 1) != (d.HullShader && device->GetMTLDevice().supportsFamily(WMTGPUFamilyApple9)))
      throw std::runtime_error("different tessellation GPU limit");
    if (!in.end() || !d.VertexShader || !d.BlendState) throw std::runtime_error("incomplete graphics record");
    return d;
  }
  template<class Work> void record(RecordedPipelineKind kind, const PipelineBytes& description, Work* task, bool supported = true) {
    if (!store_.enabled()) return;
    auto key = store_.request(kind, description, supported);
    task->completion = [this, key](bool ok) { store_.complete(key, ok); };
  }

  ShaderCache& scache_;


  MTLD3D11Device *device;
  StateObjectCache<D3D11_BLEND_DESC1, IMTLD3D11BlendState> blend_states;

  std::unordered_map<MTL_INPUT_LAYOUT_DESC, std::unique_ptr<CachedInputLayout>> input_layouts;
  dxmt::mutex mutex_ia_;

  StateObjectCache<MTL_STREAM_OUTPUT_DESC, IMTLD3D11StreamOutputLayout>
      so_layouts;
  dxmt::mutex mutex_so_;

  std::unordered_map<Sha1Digest, std::unique_ptr<CachedSM50Shader>> shaders_;
  std::shared_mutex mutex_shares;

  std::unordered_map<MTL_GRAPHICS_PIPELINE_DESC, std::unique_ptr<MTLCompiledGraphicsPipeline>> pipelines_;
  dxmt::mutex mutex_;

  std::unordered_map<MTL_GRAPHICS_PIPELINE_DESC, std::unique_ptr<MTLCompiledGeometryPipeline>> pipelines_gs_;
  dxmt::mutex mutex_gs_;

  std::unordered_map<MTL_GRAPHICS_PIPELINE_DESC, std::unique_ptr<MTLCompiledTessellationMeshPipeline>> pipelines_ts_;
  dxmt::mutex mutex_ts_;

  std::unordered_map<ManagedShader, std::unique_ptr<MTLCompiledComputePipeline>> pipelines_cs_;
  dxmt::mutex mutex_cs_;

  /* Declared last so it is destroyed first: its destructor joins the compile
     workers while the shader and pipeline tasks they may still be running are
     alive. Declared earlier, the task maps were freed before the join, and a
     running compute pipeline task could read a garbage device handle. */
  task_scheduler<ThreadpoolWork *> scheduler_;

  CachedSM50Shader *CreateShader(const void *pBytecode,
                                 uint32_t BytecodeLength) {
    auto sha1 = Sha1HashState::compute(pBytecode, BytecodeLength);
    {
      std::shared_lock<std::shared_mutex> lock(mutex_shares);
      auto result = shaders_.find(sha1);
      if (result != shaders_.end()) {
        return shaders_.at(sha1).get();
      }
    }
    sm50_error_t err;
    sm50_shader_t sm50;
    MTL_SHADER_REFLECTION reflection;
    if (SM50Initialize(pBytecode, BytecodeLength, &sm50, &reflection, &err)) {
      ERR("Failed to initialize shader: ", SM50GetErrorMessageString(err));
      SM50FreeError(err);
      return nullptr;
    }
    auto shader = std::make_unique<CachedSM50Shader>(this, sm50, sha1, reflection);
    store_.blob(sha1, {static_cast<const uint8_t*>(pBytecode), BytecodeLength});
    {
      std::unique_lock<std::shared_mutex> lock(mutex_shares);
      auto result = shaders_.find(sha1);
      if (result != shaders_.end()) {
        return shaders_.at(sha1).get();
      }
#ifdef DXMT_DEBUG
      shader->bytecode = malloc(BytecodeLength);
      shader->bytecode_length = BytecodeLength;
      memcpy(shader->bytecode, pBytecode, BytecodeLength);
#endif
      return shaders_.emplace(sha1, std::move(shader)).first->second.get();
    }
  }

  virtual HRESULT AddVertexShader(const void *pBytecode,
                                  uint32_t BytecodeLength,
                                  ID3D11VertexShader **ppShader) override {
    auto managed_shader = CreateShader(pBytecode, BytecodeLength);
    if (!managed_shader) {
      return E_FAIL;
    }
    *ppShader =
        ref(new TShaderBase<ID3D11VertexShader, MTLD3D10VertexShader>(device, managed_shader));
    return S_OK;
  }

  virtual HRESULT AddPixelShader(const void *pBytecode, uint32_t BytecodeLength,
                                 ID3D11PixelShader **ppShader) override {
    auto managed_shader = CreateShader(pBytecode, BytecodeLength);
    if (!managed_shader) {
      return E_FAIL;
    }
    *ppShader = ref(new TShaderBase<ID3D11PixelShader, MTLD3D10PixelShader>(device, managed_shader));
    return S_OK;
  }

  virtual HRESULT AddHullShader(const void *pBytecode, uint32_t BytecodeLength,
                                ID3D11HullShader **ppShader) override {
    auto managed_shader = CreateShader(pBytecode, BytecodeLength);
    if (!managed_shader) {
      return E_FAIL;
    }
    *ppShader = ref(new TShaderBase<ID3D11HullShader>(device, managed_shader));
    return S_OK;
  }

  virtual HRESULT AddDomainShader(const void *pBytecode,
                                  uint32_t BytecodeLength,
                                  ID3D11DomainShader **ppShader) override {
    auto managed_shader = CreateShader(pBytecode, BytecodeLength);
    if (!managed_shader) {
      return E_FAIL;
    }
    *ppShader =
        ref(new TShaderBase<ID3D11DomainShader>(device, managed_shader));
    return S_OK;
  }

  virtual HRESULT AddGeometryShader(const void *pBytecode,
                                    uint32_t BytecodeLength,
                                    ID3D11GeometryShader **ppShader) override {
    auto managed_shader = CreateShader(pBytecode, BytecodeLength);
    if (!managed_shader) {
      return E_FAIL;
    }
    *ppShader =
        ref(new TShaderBase<ID3D11GeometryShader, MTLD3D10GeometryShader>(device, managed_shader));
    return S_OK;
  }

  virtual HRESULT AddComputeShader(const void *pBytecode,
                                   uint32_t BytecodeLength,
                                   ID3D11ComputeShader **ppShader) override {
    auto managed_shader = CreateShader(pBytecode, BytecodeLength);
    if (!managed_shader) {
      return E_FAIL;
    }
    *ppShader =
        ref(new TShaderBase<ID3D11ComputeShader>(device, managed_shader));
    return S_OK;
  }

  HRESULT AddInputLayout(const void *pShaderBytecodeWithInputSignature,
                         const D3D11_INPUT_ELEMENT_DESC *pInputElementDesc,
                         UINT NumElements,
                         IMTLD3D11InputLayout **ppInputLayout) override {
    std::lock_guard<dxmt::mutex> lock(mutex_ia_);
    std::vector<MTL_SHADER_INPUT_LAYOUT_ELEMENT_DESC> buffer(NumElements);
    uint32_t num_metal_ia_elements;
    HRESULT hr;
    if (FAILED(hr = ExtractMTLInputLayoutElements(
            device, pShaderBytecodeWithInputSignature, pInputElementDesc,
            NumElements, buffer.data(), &num_metal_ia_elements))) {
      return hr;
    }
    buffer.resize(num_metal_ia_elements);
    if (!input_layouts.contains(buffer)) {
      uint32_t input_slot_mask = 0;
      for (auto &element : buffer) {
        input_slot_mask |= (1 << element.Slot);
      }
      input_layouts.emplace(buffer, std::make_unique<CachedInputLayout>(
                                        std::move(buffer), input_slot_mask));
    }
    *ppInputLayout =
        ref(new MTLD3D11InputLayout(device, input_layouts.at(buffer).get()));
    return hr;
  }

  HRESULT
  AddStreamOutputLayout(const void *pShaderBytecode, UINT NumEntries,
                        const D3D11_SO_DECLARATION_ENTRY *pEntries,
                        UINT NumStrides, const UINT *pStrides,
                        UINT RasterizedStream,
                        IMTLD3D11StreamOutputLayout **ppSOLayout) override {
    std::lock_guard<dxmt::mutex> lock(mutex_so_);
    std::vector<MTL_SHADER_STREAM_OUTPUT_ELEMENT_DESC> buffer(NumEntries * 4);
    std::array<uint32_t, 4> strides = {{}};
    uint32_t num_metal_so_elements;
    if (FAILED(ExtractMTLStreamOutputElements(
            device, pShaderBytecode, NumEntries, pEntries, buffer.data(),
            &num_metal_so_elements))) {
      return E_FAIL;
    }
    buffer.resize(num_metal_so_elements);
    for (unsigned i = 0; i < NumStrides; i++) {
      strides[i] = pStrides[i];
    }
    MTL_STREAM_OUTPUT_DESC desc;
    memcpy(desc.Strides, strides.data(), sizeof(strides));
    desc.Elements = std::move(buffer);
    desc.RasterizedStream = RasterizedStream;
    return so_layouts.CreateStateObject(&desc, ppSOLayout);
  };

  HRESULT AddBlendState(const D3D11_BLEND_DESC1 *pBlendDesc,
                        IMTLD3D11BlendState **ppBlendState) override {
    return blend_states.CreateStateObject(pBlendDesc, ppBlendState);
  }

  void GetGraphicsPipeline(MTL_GRAPHICS_PIPELINE_DESC *pDesc,
                           MTLCompiledGraphicsPipeline **ppPipeline) override {
    std::lock_guard<dxmt::mutex> lock(mutex_);

    if (auto iter = pipelines_.find(*pDesc); iter != pipelines_.end()) {
      *ppPipeline = iter->second.get();
      return;
    }
    auto [iter, inserted] = pipelines_.insert({*pDesc, CreateGraphicsPipeline(device, pDesc)});
    if (store_.enabled()) record(RecordedPipelineKind::Graphics, describe(*pDesc), iter->second.get());
    if (!inserted) {
      D3D11_ASSERT(0 && "duplicated graphics pipeline");
    } else {
      scheduler_.submit(iter->second.get());
    }
    *ppPipeline = iter->second.get();
  }

  void GetGeometryPipeline(
      MTL_GRAPHICS_PIPELINE_DESC *pDesc,
      MTLCompiledGeometryPipeline **ppPipeline) override {
    std::lock_guard<dxmt::mutex> lock(mutex_gs_);

    if (auto iter = pipelines_gs_.find(*pDesc); iter != pipelines_gs_.end()) {
      *ppPipeline = iter->second.get();
      return;
    }
    auto [iter, inserted] = pipelines_gs_.insert({*pDesc, CreateGeometryPipeline(device, pDesc)});
    if (store_.enabled()) record(RecordedPipelineKind::Geometry, describe(*pDesc), iter->second.get());
    if (!inserted) {
      D3D11_ASSERT(0 && "duplicated geometry pipeline");
    } else {
      scheduler_.submit(iter->second.get());
    }
    *ppPipeline = iter->second.get();
  }

  void GetTessellationPipeline(MTL_GRAPHICS_PIPELINE_DESC * pDesc,
                                   MTLCompiledTessellationMeshPipeline *
                                       *ppPipeline) override {
    std::lock_guard<dxmt::mutex> lock(mutex_ts_);

    if (auto iter = pipelines_ts_.find(*pDesc); iter != pipelines_ts_.end()) {
      *ppPipeline = iter->second.get();
      return;
    }
    auto [iter, inserted] = pipelines_ts_.insert({*pDesc, CreateTessellationMeshPipeline(device, pDesc)});
    if (store_.enabled()) record(RecordedPipelineKind::Tessellation, describe(*pDesc), iter->second.get());
    if (!inserted) {
      D3D11_ASSERT(0 && "duplicated tessellation pipeline");
    } else {
      scheduler_.submit(iter->second.get());
    }
    *ppPipeline = iter->second.get();
  }

  void GetComputePipeline(MTL_COMPUTE_PIPELINE_DESC *pDesc,
                                  MTLCompiledComputePipeline **ppPipeline) override {
   std::lock_guard<dxmt::mutex> lock(mutex_cs_);

    if (auto iter = pipelines_cs_.find(pDesc->ComputeShader); iter != pipelines_cs_.end()) {
      *ppPipeline = iter->second.get();
      return;
    }
    auto [iter, inserted] = pipelines_cs_.insert({pDesc->ComputeShader, CreateComputePipeline(device, pDesc->ComputeShader)});
    if (store_.enabled()) {
      PipelineBytes description; description.put(1); description.digest(pDesc->ComputeShader->sha1());
      record(RecordedPipelineKind::Compute, description, iter->second.get());
    }
    if (!inserted) {
      D3D11_ASSERT(0 && "duplicated compute pipeline");
    } else {
      scheduler_.submit(iter->second.get());
    }
    *ppPipeline = iter->second.get();
  }

public:
  PipelineStore& Store() override { return store_; }
  void Cancel() override { canceled_.store(true); }
  HRESULT Progress(MTL_PIPELINE_PREPARATION_STATUS* status) override {
    if (!status || status->Size != sizeof(*status) || status->Version != 1) return E_INVALIDARG;
    std::lock_guard lock(progress_mutex_); *status = progress_; return S_OK;
  }
  HRESULT Prepare(MTL_PIPELINE_PROGRESS callback, void* context) override {
    std::unique_lock preparation(preparation_mutex_, std::try_to_lock);
    if (!preparation.owns_lock()) return E_FAIL;
    canceled_.store(false);
    auto records = store_.records();
    MTL_PIPELINE_PREPARATION_STATUS status{sizeof(status), 1, 0, UINT(records.size())};
    auto report = [&] {
      status.Canceled = canceled_.load();
      { std::lock_guard lock(progress_mutex_); progress_ = status; }
      if (callback && !callback(&status, context)) canceled_.store(true);
    };
    report();
    for (auto& entry : records) {
      if (canceled_.load()) break;
      if (entry.result == PipelineResult::Unsupported) {
        ++status.Unsupported; ++status.Completed; report(); continue;
      }
      try {
        auto in = entry.description;
        if (entry.kind == RecordedPipelineKind::Compute) {
          MTL_COMPUTE_PIPELINE_DESC desc{restore_shader(in, 5)};
          if (!desc.ComputeShader || !in.end()) throw std::runtime_error("incomplete compute record");
          MTLCompiledComputePipeline* task; GetComputePipeline(&desc, &task);
          MTL_COMPILED_COMPUTE_PIPELINE result; task->GetPipeline(&result);
          if (!result.PipelineState) ++status.Failed;
        } else {
          Com<IMTLD3D11BlendState> blend; Com<IMTLD3D11StreamOutputLayout> so;
          auto desc = restore(in, blend, so);
          MTL_COMPILED_GRAPHICS_PIPELINE result{};
          if (entry.kind == RecordedPipelineKind::Graphics) {
            MTLCompiledGraphicsPipeline* task; GetGraphicsPipeline(&desc, &task); task->GetPipeline(&result);
          } else if (entry.kind == RecordedPipelineKind::Geometry) {
            if (!desc.GeometryShader) throw std::runtime_error("missing paired geometry shader");
            MTLCompiledGeometryPipeline* task; GetGeometryPipeline(&desc, &task); task->GetPipeline(&result);
          } else {
            if (!desc.HullShader || !desc.DomainShader) throw std::runtime_error("missing paired tessellation shaders");
            MTLCompiledTessellationMeshPipeline* task; GetTessellationPipeline(&desc, &task);
            MTL_COMPILED_TESSELLATION_MESH_PIPELINE tess; task->GetPipeline(&tess); result.PipelineState = tess.PipelineState;
          }
          if (!result.PipelineState) ++status.Failed;
        }
      } catch (const std::exception& e) { ++status.Unsupported; WARN("Skipping pipeline record: ", e.what()); }
      ++status.Completed; report();
    }
    scheduler_.wait_idle(); // Includes every paired-stage continuation.
    store_.prepared(!canceled_.load());
    report();
    return S_OK;
  }
  ~PipelineCache() override {
#ifdef __APPLE__
    scheduler_.wait_idle(); store_.stop();
#endif
  }
  PipelineCache(MTLD3D11Device *pDevice) :
      store_(pDevice->GetMTLDevice(), pDevice->GetDXMTDevice().metalVersion(), pDevice->GetDXMTDevice().maxObjectThreadgroups()),
      scache_(ShaderCache::getInstance(pDevice->GetDXMTDevice().metalVersion())),
      device(pDevice),
      blend_states(pDevice),
      so_layouts(pDevice) {};
};

std::unique_ptr<MTLD3D11PipelineCacheBase>
InitializePipelineCache(MTLD3D11Device *device) {
  return std::make_unique<PipelineCache>(device);
}

}; // namespace dxmt
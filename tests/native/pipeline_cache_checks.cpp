#include "d3d11_pipeline.hpp"
#include "d3d11_pipeline_store.hpp"
#include "d3d11_interfaces.hpp"
#include "pipeline_cache_fixtures.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace dxmt;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Com<ID3D11Device> device() {
  Com<ID3D11Device> result;
  D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
    &level, 1, D3D11_SDK_VERSION, &result, nullptr, nullptr)), "create headless D3D11 device");
  return result;
}
ManagedShader managed(ID3D11DeviceChild* shader) {
  Com<IMTLD3D11Shader> result;
  require(SUCCEEDED(shader->QueryInterface(IID_PPV_ARGS(&result))), "get managed shader");
  return result->GetManagedShader();
}
MTL_PIPELINE_PREPARATION_STATUS prepare(ID3D11Device* device, bool cancel = false) {
  Com<IMTLD3D11PipelinePreparation1> extension;
  require(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&extension))), "query preparation interface");
  require(SUCCEEDED(extension->PreparePipelines([](const MTL_PIPELINE_PREPARATION_STATUS*, void* context) -> BOOL {
    return context == nullptr;
  }, cancel ? device : nullptr)), "prepare recorded pipelines");
  MTL_PIPELINE_PREPARATION_STATUS status{sizeof(status), 1};
  require(SUCCEEDED(extension->GetPipelinePreparationStatus(&status)), "read preparation progress");
  return status;
}
void record(ID3D11Device* public_device, bool persistent = true) {
  auto dev = static_cast<MTLD3D11Device*>(public_device);
  Com<ID3D11VertexShader> vs; Com<ID3D11PixelShader> ps;
  require(SUCCEEDED(dev->CreateVertexShader(kPipeline_vs, sizeof(kPipeline_vs), nullptr, &vs)), "create fixture VS");
  require(SUCCEEDED(dev->CreatePixelShader(kPipeline_ps, sizeof(kPipeline_ps), nullptr, &ps)), "create fixture PS");
  const D3D11_INPUT_ELEMENT_DESC elements[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
  };
  Com<ID3D11InputLayout> layout;
  require(SUCCEEDED(dev->CreateInputLayout(elements, 2, kPipeline_vs, sizeof(kPipeline_vs), &layout)), "create input layout");
  Com<IMTLD3D11InputLayout> metal_layout;
  require(SUCCEEDED(layout->QueryInterface(IID_PPV_ARGS(&metal_layout))), "query input layout description");
  D3D11_BLEND_DESC1 desc{};
  for (auto& t : desc.RenderTarget) {
    t.SrcBlend = t.SrcBlendAlpha = D3D11_BLEND_ONE; t.DestBlend = t.DestBlendAlpha = D3D11_BLEND_ZERO;
    t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.RenderTargetWriteMask = 15;
  }
  Com<ID3D11BlendState1> blend;
  require(SUCCEEDED(dev->CreateBlendState1(&desc, &blend)), "create blend state");
  Com<IMTLD3D11BlendState> metal_blend;
  require(SUCCEEDED(blend->QueryInterface(IID_PPV_ARGS(&metal_blend))), "query blend description");
  MTL_GRAPHICS_PIPELINE_DESC d{};
  d.VertexShader = managed(vs.ptr()); d.PixelShader = managed(ps.ptr()); d.BlendState = metal_blend.ptr();
  d.InputLayout = metal_layout->GetManagedInputLayout();
  d.NumColorAttachments = 1; d.ColorAttachmentFormats[0] = WMTPixelFormatBGRA8Unorm;
  d.SampleCount = 1; d.SampleMask = ~0u; d.RasterizationEnabled = true;
  d.TopologyClass = WMTPrimitiveTopologyClassTriangle; d.GSPassthrough = ~0u;
  MTLCompiledGraphicsPipeline* first = nullptr;
  require(SUCCEEDED(dev->CreateGraphicsPipeline(&d, &first)), "request graphics pipeline");
  MTL_COMPILED_GRAPHICS_PIPELINE result{}; first->GetPipeline(&result);
  require(result.PipelineState != nullptr, "compile graphics fixture");
  MTLCompiledGraphicsPipeline* duplicate = nullptr;
  dev->CreateGraphicsPipeline(&d, &duplicate); require(first == duplicate, "deduplicate graphics request");
  d.SampleMask = 0x7fffffff;
  MTLCompiledGraphicsPipeline* second = nullptr;
  dev->CreateGraphicsPipeline(&d, &second); second->GetPipeline(&result);
  require(result.PipelineState != nullptr && first != second, "sample mask preserves distinct variant");
  Com<ID3D11GeometryShader> gs; Com<ID3D11HullShader> hs; Com<ID3D11DomainShader> ds; Com<ID3D11ComputeShader> cs;
  require(SUCCEEDED(dev->CreateGeometryShader(kPipeline_gs, sizeof(kPipeline_gs), nullptr, &gs)), "create GS");
  require(SUCCEEDED(dev->CreateHullShader(kPipeline_hs, sizeof(kPipeline_hs), nullptr, &hs)), "create HS");
  require(SUCCEEDED(dev->CreateDomainShader(kPipeline_ds, sizeof(kPipeline_ds), nullptr, &ds)), "create DS");
  require(SUCCEEDED(dev->CreateComputeShader(kPipeline_cs, sizeof(kPipeline_cs), nullptr, &cs)), "create CS");
  d.GeometryShader = managed(gs.ptr());
  MTLCompiledGeometryPipeline* geometry = nullptr;
  dev->CreateGeometryPipeline(&d, &geometry); geometry->GetPipeline(&result);
  require(result.PipelineState != nullptr, "compile paired VS/GS pipeline");
  d.GeometryShader = nullptr; d.HullShader = managed(hs.ptr()); d.DomainShader = managed(ds.ptr());
  MTLCompiledTessellationMeshPipeline* tessellation = nullptr; MTL_COMPILED_TESSELLATION_MESH_PIPELINE tess{};
  dev->CreateTessellationMeshPipeline(&d, &tessellation); tessellation->GetPipeline(&tess);
  require(tess.PipelineState != nullptr, "compile paired VS/HS/DS pipeline");
  MTL_COMPUTE_PIPELINE_DESC compute_desc{managed(cs.ptr())};
  MTLCompiledComputePipeline* compute = nullptr; MTL_COMPILED_COMPUTE_PIPELINE compute_result{};
  dev->CreateComputePipeline(&compute_desc, &compute); compute->GetPipeline(&compute_result);
  require(compute_result.PipelineState != nullptr, "compile compute pipeline");
  const D3D11_SO_DECLARATION_ENTRY output[] = {{0, "SV_Position", 0, 0, 4, 0}};
  const UINT stride = 16;
  Com<ID3D11GeometryShader> output_shader;
  require(SUCCEEDED(dev->CreateGeometryShaderWithStreamOutput(kPipeline_vs, sizeof(kPipeline_vs), output, 1,
    &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &output_shader)), "create stream output");
  Com<IMTLD3D11StreamOutputLayout> output_layout;
  require(SUCCEEDED(output_shader->QueryInterface(IID_PPV_ARGS(&output_layout))), "query stream output");
  d.HullShader = d.DomainShader = d.PixelShader = nullptr;
  d.SOLayout = output_layout.ptr(); d.RasterizationEnabled = false;
  MTLCompiledGraphicsPipeline* output_pipeline = nullptr;
  dev->CreateGraphicsPipeline(&d, &output_pipeline); output_pipeline->GetPipeline(&result);
  require(result.PipelineState != nullptr, "compile stream-output variant with absent pixel stage");
  auto records = dev->GetPipelineStore().records();
  require(!persistent || records.size() == 6, "persist exactly six deduplicated requests");
  for (auto& r : records) require(r.result == PipelineResult::Compiled, "persist successful status");
  require(dev->GetPipelineStore().checkpoint(), "publish initial archive generation");
  // Exercise repeated publication while the same mutable archive gains entries.
  // Reusing a renamed serialization URL only failed during real gameplay.
  d.SOLayout = nullptr; d.PixelShader = managed(ps.ptr()); d.RasterizationEnabled = true;
  for (auto mask : {0xffffu, 0x7fffu, 0x3fffu}) {
    d.SampleMask = mask;
    MTLCompiledGraphicsPipeline* added = nullptr;
    dev->CreateGraphicsPipeline(&d, &added); added->GetPipeline(&result);
    require(result.PipelineState != nullptr, "compile checkpoint addition");
    require(dev->GetPipelineStore().checkpoint(), "publish updated archive to a fresh serialization URL");
  }
}
}

int pipeline_cache_checks() {
  char directory[] = "/tmp/dxmt-pipeline-checks-XXXXXX";
  if (!mkdtemp(directory)) return 1;
  setenv("DXMT_SHADER_CACHE_PATH", directory, 1);
  setenv("DXMT_PIPELINE_PROFILE", std::string(64, 'a').c_str(), 1);
  try {
    { auto first = device(); record(first.ptr()); }
    setenv("DXMT_PIPELINE_ARCHIVE_VERIFY", "1", 1);
    {
      auto second = device(); auto result = prepare(second.ptr());
      require(result.Completed == 9 && !result.Failed && !result.Unsupported && !result.Canceled,
        "reconstruct and prepare recorded production descriptors");
      auto native_device = static_cast<MTLD3D11Device*>(second.ptr());
      auto metal = native_device->GetMTLDevice(); WMT::Reference<WMT::Error> error;
      auto library = metal.newLibraryWithSource(
        "#include <metal_stdlib>\nusing namespace metal;\n"
        "vertex float4 unrecorded_vertex(uint id [[vertex_id]]) { return float4(0, 0, 0, 1); }", error);
      require(library != nullptr, "compile archive-miss probe");
      auto function = library.newFunction("unrecorded_vertex");
      WMTRenderPipelineInfo info; WMT::InitializeRenderPipelineInfo(info);
      info.vertex_function = function; info.rasterization_enabled = true;
      info.colors[0].pixel_format = WMTPixelFormatBGRA8Unorm;
      auto fallback = native_device->GetPipelineStore().create(metal, info, error);
      if (!fallback || error) std::fprintf(stderr, "Archive fallback error: %s\n",
        error ? error.description().getUTF8String().c_str() : "no state");
      require(fallback != nullptr && !error, "archive miss retries normal pipeline creation");
      auto canceled = prepare(second.ptr(), true);
      require(canceled.Canceled && canceled.Completed == 0, "cancel before submission");
      // A second concurrent cache owner can read/replay but cannot replace the
      // first writer's generation (flock is held until device destruction).
      fs::path owner_generation;
      for (auto& file : fs::recursive_directory_iterator(directory))
        if (file.path().filename() == "records.bin") owner_generation = file.path();
      auto read_generation = [&] {
        std::ifstream input(owner_generation, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
      };
      const auto before = read_generation();
      auto reader = device(); auto read_result = prepare(reader.ptr());
      require(read_result.Completed == 9 && !read_result.Failed, "concurrent reader replays valid generation");
      auto reader_dev = static_cast<MTLD3D11Device*>(reader.ptr());
      PipelineBytes other_request; other_request.put(0xabcdef);
      reader_dev->GetPipelineStore().request(RecordedPipelineKind::Graphics, other_request, false);
      reader_dev->GetPipelineStore().checkpoint();
      require(read_generation() == before, "concurrent writer cannot replace the owned generation");
    }
    setenv("DXMT_PIPELINE_PROFILE", std::string(64, 'b').c_str(), 1);
    {
      auto changed = device(); require(prepare(changed.ptr()).Total == 0, "changed profile rejects prior set");
      auto dev = static_cast<MTLD3D11Device*>(changed.ptr());
      PipelineBytes unknown; unknown.put(0xdeadbeef);
      for (auto kind : {RecordedPipelineKind::Graphics, RecordedPipelineKind::Compute,
          RecordedPipelineKind::Geometry, RecordedPipelineKind::Tessellation})
        dev->GetPipelineStore().request(kind, unknown, false);
      auto unsupported = prepare(changed.ptr());
      require(unsupported.Total == 4 && unsupported.Completed == 4 && unsupported.Unsupported == 4 && !unsupported.Failed,
        "unsupported entries never reach the compiler");
    }
    setenv("DXMT_PIPELINE_PROFILE", std::string(64, 'a').c_str(), 1);
    fs::path generation;
    for (auto& file : fs::recursive_directory_iterator(directory)) if (file.path().filename() == "records.bin" && file.path().parent_path().filename().string().starts_with(std::string(64, 'a'))) generation = file.path();
    require(!generation.empty(), "published portable generation");
    { std::ofstream corrupt(generation, std::ios::binary | std::ios::trunc); corrupt << "broken"; }
    { auto damaged = device(); require(prepare(damaged.ptr()).Total == 0, "corrupt generation fails open"); record(damaged.ptr()); }
    // An interruption leaves the atomically published generation intact.
    { std::ofstream interrupted(generation.string() + ".tmp"); interrupted << "interrupted"; }
    { auto restart = device(); require(prepare(restart.ptr()).Completed == 9, "ignore interrupted temporary generation"); }
    setenv("DXMT_SHADER_CACHE_PATH", "/dev/null/unwritable", 1);
    {
      auto unwritable = device(); require(prepare(unwritable.ptr()).Total == 0, "unwritable cache fails open");
      record(unwritable.ptr(), false);
    }
    setenv("DXMT_SHADER_CACHE_PATH", directory, 1);
    fs::resize_file(generation, 256ull * 1024 * 1024 + 1);
    { auto oversized = device(); require(prepare(oversized.ptr()).Total == 0, "reject oversized file before allocation"); }
    fs::remove_all(directory);
    std::puts("Pipeline recording/replay, archive lookup, cancellation and cache failure checks passed");
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "Pipeline cache check failed: %s (cache retained at %s)\n", e.what(), directory);
    return 1;
  }
}

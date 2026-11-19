#include "com/com_pointer.hpp"
#include "d3d11_interfaces.hpp"
#include "depth_stencil_fragment.h"
#include "depth_stencil_vertex.h"
#include "pipeline_cache_fixtures.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using dxmt::Com;

namespace {

void require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}

Com<ID3D11Buffer> create_buffer(ID3D11Device *device, UINT bind, const void *data, UINT size) {
  D3D11_BUFFER_DESC desc{};
  desc.ByteWidth = size;
  desc.Usage = D3D11_USAGE_IMMUTABLE;
  desc.BindFlags = bind;
  const D3D11_SUBRESOURCE_DATA initial{data};
  Com<ID3D11Buffer> buffer;
  require(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)), "create geometry buffer");
  return buffer;
}

void check_msc_depth_stencil() {
  Com<ID3D11Device> device;
  Com<ID3D11DeviceContext> context;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1,
      D3D11_SDK_VERSION, &device, nullptr, &context)), "create headless D3D11 device");
  Com<IMTLD3D11ContextExt5> msc;
  require(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&msc))), "query MSC draw interface");

  // Two overlapping triangles. The farther one must fail the depth test.
  const float vertices[][4] = {
      {-1, -1, 0.5f, 1}, {-1, 1, 0.5f, 1}, {1, -1, 0.5f, 1},
      {-1, -1, 0.875f, 1}, {-1, 1, 0.875f, 1}, {1, -1, 0.875f, 1},
  };
  const uint16_t indices[] = {0, 1, 2, 3, 4, 5};
  auto vertex_buffer = create_buffer(device.ptr(), D3D11_BIND_VERTEX_BUFFER, vertices, sizeof(vertices));
  auto index_buffer = create_buffer(device.ptr(), D3D11_BIND_INDEX_BUFFER, indices, sizeof(indices));
  auto *vertex = vertex_buffer.ptr();
  const UINT stride = sizeof(vertices[0]), offset = 0;
  context->IASetVertexBuffers(0, 1, &vertex, &stride, &offset);
  context->IASetIndexBuffer(index_buffer.ptr(), DXGI_FORMAT_R16_UINT, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  const D3D11_INPUT_ELEMENT_DESC input{
      "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  Com<ID3D11InputLayout> layout;
  require(SUCCEEDED(device->CreateInputLayout(&input, 1, kPipeline_vs, sizeof(kPipeline_vs), &layout)),
          "create translated input layout");
  Com<ID3D11VertexShader> translated_vs;
  require(SUCCEEDED(device->CreateVertexShader(kPipeline_vs, sizeof(kPipeline_vs), nullptr, &translated_vs)),
          "create translated vertex shader");
  context->IASetInputLayout(layout.ptr());
  context->VSSetShader(translated_vs.ptr(), nullptr, 0);

  constexpr UINT size = 8;
  constexpr DXGI_FORMAT depth_format = DXGI_FORMAT_D24_UNORM_S8_UINT;
  const D3D11_VIEWPORT viewport{0, 0, size, size, 0, 1};
  context->RSSetViewports(1, &viewport);
  D3D11_RASTERIZER_DESC raster{};
  raster.FillMode = D3D11_FILL_SOLID;
  raster.CullMode = D3D11_CULL_NONE;
  raster.DepthClipEnable = TRUE;
  Com<ID3D11RasterizerState> rasterizer;
  require(SUCCEEDED(device->CreateRasterizerState(&raster, &rasterizer)), "create rasterizer");
  context->RSSetState(rasterizer.ptr());

  const MTL_MSC_VERTEX_ATTRIBUTE attribute{0, input.Format, 0};
  MTL_MSC_PIPELINE_D3D11_DESC pipeline{};
  pipeline.Size = sizeof(pipeline);
  pipeline.VertexLibrary = depth_stencil_vertex;
  pipeline.VertexLibrarySize = depth_stencil_vertex_len;
  pipeline.PixelLibrary = depth_stencil_fragment;
  pipeline.PixelLibrarySize = depth_stencil_fragment_len;
  pipeline.Attributes = &attribute;
  pipeline.NumAttributes = 1;
  pipeline.VertexStride = stride;
  pipeline.DepthStencilFormat = depth_format;
  UINT64 handle = 0;
  require(SUCCEEDED(msc->CreateMSCPipeline(&pipeline, &handle)), "create MSC depth-only pipeline");

  D3D11_TEXTURE2D_DESC texture{size, size, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0},
      D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL};
  Com<ID3D11Texture2D> target;
  require(SUCCEEDED(device->CreateTexture2D(&texture, nullptr, &target)), "create depth/stencil texture");
  D3D11_DEPTH_STENCIL_VIEW_DESC view{};
  view.Format = depth_format;
  view.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
  Com<ID3D11DepthStencilView> dsv;
  require(SUCCEEDED(device->CreateDepthStencilView(target.ptr(), &view, &dsv)), "create depth/stencil view");
  texture.Usage = D3D11_USAGE_STAGING;
  texture.BindFlags = 0;
  texture.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Com<ID3D11Texture2D> staging;
  require(SUCCEEDED(device->CreateTexture2D(&texture, nullptr, &staging)), "create depth/stencil readback");

  constexpr UINT clear_stencil = 0x47, stencil_ref = 0xa5;
  constexpr float clear_depth = 0.75f;
  auto render = [&](bool use_msc) {
    context->OMSetRenderTargets(0, nullptr, dsv.ptr());
    context->ClearDepthStencilView(dsv.ptr(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, clear_depth, clear_stencil);
    for (UINT start : {0u, 3u}) {
      if (use_msc) {
        const MTL_MSC_DRAW_D3D11_DESC draw{sizeof(draw), 0, handle, 3, start, 0, 1, 0};
        require(SUCCEEDED(msc->DrawMSCIndexed(&draw)), "stencil-enabled depth-only draw rejected");
      } else {
        context->DrawIndexed(3, start, 0);
      }
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CopyResource(staging.ptr(), target.ptr());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    require(SUCCEEDED(context->Map(staging.ptr(), 0, D3D11_MAP_READ, 0, &mapped)), "map depth/stencil output");
    std::array<uint32_t, size * size> result{};
    for (UINT y = 0; y < size; ++y) {
      const auto *row = static_cast<const char *>(mapped.pData) + y * mapped.RowPitch;
      std::memcpy(result.data() + y * size, row, size * sizeof(uint32_t));
    }
    context->Unmap(staging.ptr(), 0);
    return result;
  };

  for (bool replace : {false, true}) {
    D3D11_DEPTH_STENCIL_DESC desc{};
    desc.DepthEnable = TRUE;
    desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    desc.StencilEnable = TRUE;
    // EQUAL passes only with the masked reference. REPLACE must preserve
    // the low nibble of the original value, yielding 0xa7 rather than 0xa5.
    desc.StencilReadMask = replace ? 0x01 : 0xff;
    desc.StencilWriteMask = replace ? 0xf0 : 0xff;
    desc.FrontFace = desc.BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP,
        replace ? D3D11_STENCIL_OP_REPLACE : D3D11_STENCIL_OP_KEEP,
        replace ? D3D11_COMPARISON_EQUAL : D3D11_COMPARISON_ALWAYS};
    Com<ID3D11DepthStencilState> state;
    require(SUCCEEDED(device->CreateDepthStencilState(&desc, &state)), "create shadow depth/stencil state");
    context->OMSetDepthStencilState(state.ptr(), stencil_ref);

    const auto translated = render(false);
    const auto converted = render(true);
    require(converted == translated, replace ? "masked stencil write differs" : "Always/Keep depth/stencil differs");
    constexpr uint32_t depth_mask = 0xffffff;
    const UINT written_stencil = replace ? 0xa7 : clear_stencil;
    unsigned covered = 0;
    for (auto packed : converted) {
      const bool written = (packed & depth_mask) == static_cast<uint32_t>(0.5f * depth_mask);
      require(written || (packed & depth_mask) == static_cast<uint32_t>(clear_depth * depth_mask),
              "unexpected depth readback");
      require((packed >> 24) == (written ? written_stencil : clear_stencil), "unexpected stencil readback");
      covered += written;
    }
    require(covered > 0 && covered < converted.size(), "expected both covered and untouched pixels");
  }

  msc->DestroyMSCPipeline(handle);
}

} // namespace

int main() {
  try {
    check_msc_depth_stencil();
    std::puts("MSC depth/stencil matches translated depth/stencil");
  } catch (const std::exception &error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
  }
}

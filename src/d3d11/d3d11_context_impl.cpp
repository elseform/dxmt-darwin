/*
 * This file is included by d3d11_context_{imm|def}.cpp
 * and should be not used as a compilation unit
 * since it is for internal use only (and I don't want to deal with several thousands line of code)
 *
 * Copyright 2026 Feifan He for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <algorithm>
#include "Metal.hpp"
#include "d3d11_annotation.hpp"
#include "util_string.hpp"
#include <unordered_map>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include "d3d11_context.hpp"
#include "d3d11_device_child.hpp"
#include "d3d11_enumerable.hpp"
#include "d3d11_interfaces.hpp"
#include "d3d11_private.h"
#include "d3d11_context_state.hpp"
#include "d3d11_device.hpp"
#include "d3d11_pipeline.hpp"
#include "d3d11_pipeline_store.hpp"
#include "d3d11_query.hpp"
#include "dxmt_buffer.hpp"
#include "dxmt_context.hpp"
#include "dxmt_format.hpp"
#include "dxmt_ring_bump_allocator.hpp"
#include "dxmt_staging.hpp"
#include "d3d11_resource.hpp"
#include "dxmt_texture.hpp"
#include "util_flags.hpp"
#include "util_env.hpp"
#include "util_math.hpp"
#include "util_win32_compat.h"

namespace dxmt {

template<typename Object> Rc<Object> forward_rc(Rc<Object>& obj);

inline bool
to_metal_primitive_type(D3D11_PRIMITIVE_TOPOLOGY topo, WMTPrimitiveType& primitive, uint32_t& control_point_num) {
  control_point_num = 0;
  switch (topo) {
  case D3D_PRIMITIVE_TOPOLOGY_POINTLIST:
    primitive = WMTPrimitiveTypePoint;
    break;
  case D3D_PRIMITIVE_TOPOLOGY_LINELIST:
    primitive = WMTPrimitiveTypeLine;
    break;
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP:
    primitive = WMTPrimitiveTypeLineStrip;
    break;
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST:
    primitive = WMTPrimitiveTypeTriangle;
    break;
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:
    primitive = WMTPrimitiveTypeTriangleStrip;
    break;
  case D3D_PRIMITIVE_TOPOLOGY_LINELIST_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ:
    // geometry
    primitive = WMTPrimitiveTypePoint;
    break;
  case D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_2_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_5_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_6_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_7_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_8_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_9_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_10_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_11_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_12_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_13_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_14_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_15_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_16_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_17_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_18_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_19_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_20_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_21_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_22_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_23_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_24_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_25_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_26_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_27_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_28_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_29_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_30_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_31_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST:
    primitive = WMTPrimitiveTypePoint;
    control_point_num = topo - 32;
    break;
  default:
    return false;
  }
  return true;
}

inline WMTPrimitiveTopologyClass
to_metal_primitive_topology(D3D11_PRIMITIVE_TOPOLOGY topo) {
  switch (topo) {
  case D3D_PRIMITIVE_TOPOLOGY_POINTLIST:
    return WMTPrimitiveTopologyClassPoint;
  case D3D_PRIMITIVE_TOPOLOGY_LINELIST:
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP:
    return WMTPrimitiveTopologyClassLine;
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:
    return WMTPrimitiveTopologyClassTriangle;
  case D3D_PRIMITIVE_TOPOLOGY_LINELIST_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ:
    break;
  case D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_2_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_5_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_6_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_7_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_8_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_9_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_10_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_11_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_12_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_13_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_14_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_15_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_16_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_17_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_18_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_19_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_20_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_21_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_22_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_23_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_24_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_25_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_26_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_27_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_28_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_29_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_30_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_31_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST:
    break;
  case D3D_PRIMITIVE_TOPOLOGY_UNDEFINED:
    D3D11_ASSERT(0 && "Invalid topology");
  }
  return WMTPrimitiveTopologyClassUnspecified;
}

inline bool is_strip_topology(D3D11_PRIMITIVE_TOPOLOGY topo) {
  switch (topo) {
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP:
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ:
    return true;
  default:
    break;
  }
  return false;
}

inline std::pair<uint32_t, uint32_t>
get_gs_vertex_count(D3D11_PRIMITIVE_TOPOLOGY primitive) {
  switch (primitive) {
  case D3D_PRIMITIVE_TOPOLOGY_POINTLIST:
    return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_LINELIST:
    return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP:
    return {32, 31};
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST:
    return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:
    return {32, 30};
  case D3D_PRIMITIVE_TOPOLOGY_LINELIST_ADJ:
    return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ:
    return {32, 29};
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ:
    return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ:
    return {32, 28};
  case D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST:
  return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_2_CONTROL_POINT_PATCHLIST:
  return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST:
  return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST:
  return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_5_CONTROL_POINT_PATCHLIST:
  return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_6_CONTROL_POINT_PATCHLIST:
  return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_7_CONTROL_POINT_PATCHLIST:
  return {28, 28};
  case D3D_PRIMITIVE_TOPOLOGY_8_CONTROL_POINT_PATCHLIST:
  return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_9_CONTROL_POINT_PATCHLIST:
  return {27, 27};
  case D3D_PRIMITIVE_TOPOLOGY_10_CONTROL_POINT_PATCHLIST:
  return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_11_CONTROL_POINT_PATCHLIST:
  return {22, 22};
  case D3D_PRIMITIVE_TOPOLOGY_12_CONTROL_POINT_PATCHLIST:
  return {24, 24};
  case D3D_PRIMITIVE_TOPOLOGY_13_CONTROL_POINT_PATCHLIST:
  return {26, 26};
  case D3D_PRIMITIVE_TOPOLOGY_14_CONTROL_POINT_PATCHLIST:
  return {28, 28};
  case D3D_PRIMITIVE_TOPOLOGY_15_CONTROL_POINT_PATCHLIST:
  return {30, 30};
  case D3D_PRIMITIVE_TOPOLOGY_16_CONTROL_POINT_PATCHLIST:
  return {32, 32};
  case D3D_PRIMITIVE_TOPOLOGY_17_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_18_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_19_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_20_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_21_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_22_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_23_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_24_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_25_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_26_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_27_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_28_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_29_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_30_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_31_CONTROL_POINT_PATCHLIST:
  case D3D_PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST:
    return {
      uint32_t(primitive) - uint32_t(D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST) + 1, 
      uint32_t(primitive) - uint32_t(D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST) + 1
    };
  default:
    break;
  }
  DXMT_UNREACHABLE
}

struct Subresource {
  DXGI_FORMAT Format;
  uint32_t MipLevel;
  uint32_t ArraySlice;
  uint32_t Width;
  uint32_t Height;
  uint32_t Depth;
};

class BlitObject {
public:
  ID3D11Resource *pResource;
  MTL_DXGI_FORMAT_DESC FormatDescription;
  D3D11_RESOURCE_DIMENSION Dimension;
  union {
    D3D11_TEXTURE1D_DESC Texture1DDesc;
    D3D11_TEXTURE2D_DESC1 Texture2DDesc;
    D3D11_TEXTURE3D_DESC1 Texture3DDesc;
    D3D11_BUFFER_DESC BufferDesc;
  };

  BlitObject(MTLD3D11Device *pDevice, ID3D11Resource *pResource) : pResource(pResource) {
    pResource->GetType(&Dimension);
    switch (Dimension) {
    case D3D11_RESOURCE_DIMENSION_UNKNOWN:
      break;
    case D3D11_RESOURCE_DIMENSION_BUFFER:
      static_cast<ID3D11Buffer *>(pResource)->GetDesc(&BufferDesc);
      break;
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D:
      static_cast<ID3D11Texture1D *>(pResource)->GetDesc(&Texture1DDesc);
      MTLQueryDXGIFormat(pDevice->GetMTLDevice(), Texture1DDesc.Format, FormatDescription);
      break;
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D:
      static_cast<ID3D11Texture2D1 *>(pResource)->GetDesc1(&Texture2DDesc);
      MTLQueryDXGIFormat(pDevice->GetMTLDevice(), Texture2DDesc.Format, FormatDescription);
      break;
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D:
      static_cast<ID3D11Texture3D1 *>(pResource)->GetDesc1(&Texture3DDesc);
      MTLQueryDXGIFormat(pDevice->GetMTLDevice(), Texture3DDesc.Format, FormatDescription);
      break;
    }
  };
};

class TextureCopyCommand {
public:
  ID3D11Resource *pSrc;
  ID3D11Resource *pDst;
  uint32_t SrcSubresource;
  uint32_t DstSubresource;

  Subresource Src;
  Subresource Dst;
  WMTOrigin SrcOrigin;
  WMTSize SrcSize;
  WMTOrigin DstOrigin;

  MTL_DXGI_FORMAT_DESC SrcFormat;
  MTL_DXGI_FORMAT_DESC DstFormat;

  bool DimensionIncompatible;
  bool Invalid = true;

  TextureCopyCommand(
      BlitObject &Dst_, UINT DstSubresource, UINT DstX, UINT DstY, UINT DstZ, BlitObject &Src_, UINT SrcSubresource,
      const D3D11_BOX *pSrcBox
  ) :
      pSrc(Src_.pResource),
      pDst(Dst_.pResource),
      SrcSubresource(SrcSubresource),
      DstSubresource(DstSubresource),
      SrcFormat(Src_.FormatDescription),
      DstFormat(Dst_.FormatDescription),
      DimensionIncompatible(Dst_.Dimension != Src_.Dimension) {

    if (SrcFormat.PixelFormat == WMTPixelFormatInvalid)
      return;
    if (DstFormat.PixelFormat == WMTPixelFormatInvalid)
      return;

    switch (Dst_.Dimension) {
    default: {
      return;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D: {
      D3D11_TEXTURE1D_DESC &dst_desc = Dst_.Texture1DDesc;
      if (DstSubresource >= dst_desc.MipLevels * dst_desc.ArraySize) return;

      Dst.Format = dst_desc.Format;
      Dst.MipLevel = DstSubresource % dst_desc.MipLevels;
      Dst.ArraySlice = DstSubresource / dst_desc.MipLevels;
      Dst.Width = std::max(1u, dst_desc.Width >> Dst.MipLevel);
      Dst.Height = 1;
      Dst.Depth = 1;
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D: {
      D3D11_TEXTURE2D_DESC1 &dst_desc = Dst_.Texture2DDesc;
      if (DstSubresource >= dst_desc.MipLevels * dst_desc.ArraySize) return;

      Dst.Format = dst_desc.Format;
      Dst.MipLevel = DstSubresource % dst_desc.MipLevels;
      Dst.ArraySlice = DstSubresource / dst_desc.MipLevels;
      Dst.Width = std::max(1u, dst_desc.Width >> Dst.MipLevel);
      Dst.Height = std::max(1u, dst_desc.Height >> Dst.MipLevel);
      Dst.Depth = 1;
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D: {
      D3D11_TEXTURE3D_DESC1 &dst_desc = Dst_.Texture3DDesc;
      if (DstSubresource >= dst_desc.MipLevels) return;

      Dst.Format = dst_desc.Format;
      Dst.MipLevel = DstSubresource;
      Dst.ArraySlice = 0;
      Dst.Width = std::max(1u, dst_desc.Width >> Dst.MipLevel);
      Dst.Height = std::max(1u, dst_desc.Height >> Dst.MipLevel);
      Dst.Depth = std::max(1u, dst_desc.Depth >> Dst.MipLevel);
      break;
    }
    }

    switch (Src_.Dimension) {
    default: {
      return;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D: {
      D3D11_TEXTURE1D_DESC &src_desc = Src_.Texture1DDesc;
      if (SrcSubresource >= src_desc.MipLevels * src_desc.ArraySize) return;

      Src.Format = src_desc.Format;
      Src.MipLevel = SrcSubresource % src_desc.MipLevels;
      Src.ArraySlice = SrcSubresource / src_desc.MipLevels;
      Src.Width = std::max(1u, src_desc.Width >> Src.MipLevel);
      Src.Height = 1;
      Src.Depth = 1;

      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D: {
      D3D11_TEXTURE2D_DESC1 &src_desc = Src_.Texture2DDesc;
      if (SrcSubresource >= src_desc.MipLevels * src_desc.ArraySize) return;

      Src.Format = src_desc.Format;
      Src.MipLevel = SrcSubresource % src_desc.MipLevels;
      Src.ArraySlice = SrcSubresource / src_desc.MipLevels;
      Src.Width = std::max(1u, src_desc.Width >> Src.MipLevel);
      Src.Height = std::max(1u, src_desc.Height >> Src.MipLevel);
      Src.Depth = 1;

      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D: {
      D3D11_TEXTURE3D_DESC1 &src_desc = Src_.Texture3DDesc;
      if (SrcSubresource >= src_desc.MipLevels) return;

      Src.Format = src_desc.Format;
      Src.MipLevel = SrcSubresource;
      Src.ArraySlice = 0;
      Src.Width = std::max(1u, src_desc.Width >> Src.MipLevel);
      Src.Height = std::max(1u, src_desc.Height >> Src.MipLevel);
      Src.Depth = std::max(1u, src_desc.Depth >> Src.MipLevel);
      break;
    }
    }

    D3D11_BOX SrcBox;

    if (pSrcBox) {
      if (pSrcBox->left >= pSrcBox->right)
        return;
      if (pSrcBox->top >= pSrcBox->bottom)
        return;
      if (pSrcBox->front >= pSrcBox->back)
        return;
      SrcBox = *pSrcBox;
    } else {
      SrcBox = {0, 0, 0, Src.Width, Src.Height, Src.Depth};
    }

    // Discard, if source box does't overlap with source size at all
    if (SrcBox.left >= Src.Width)
      return;
    if (SrcBox.top >= Src.Height)
      return;
    if (SrcBox.front >= Src.Depth)
      return;

    // Discard, if dest origin is not even within dest
    if (DstX >= Dst.Width)
      return;
    if (DstY >= Dst.Height)
      return;
    if (DstZ >= Dst.Depth)
      return;

    // Clip source box, if it's larger than source size
    // It is useful for copying between BC textures
    // since Metal takes virtual size
    // while D3D11 requires block size aligned (typically 4x)
    SrcBox.right = std::min(SrcBox.right, Src.Width);
    SrcBox.bottom = std::min(SrcBox.bottom, Src.Height);
    SrcBox.back = std::min(SrcBox.back, Src.Depth);

    if ((DstFormat.Flag & MTL_DXGI_FORMAT_BC) == (SrcFormat.Flag & MTL_DXGI_FORMAT_BC)) {
      // Discard, if the copy overflow
      if ((DstX + SrcBox.right - SrcBox.left) > Dst.Width)
        return;
      if ((DstY + SrcBox.bottom - SrcBox.top) > Dst.Height)
        return;
      if ((DstZ + SrcBox.back - SrcBox.front) > Dst.Depth)
        return;
    }

    DstOrigin = {DstX, DstY, DstZ};
    SrcOrigin = {SrcBox.left, SrcBox.top, SrcBox.front};
    SrcSize = {SrcBox.right - SrcBox.left, SrcBox.bottom - SrcBox.top, SrcBox.back - SrcBox.front};

    Invalid = false;
  }
};

class TextureUpdateCommand {
public:
  ID3D11Resource *pDst;
  UINT DstSubresource;
  Subresource Dst;
  WMTOrigin DstOrigin;
  WMTSize DstSize;
  uint32_t EffectiveBytesPerRow;
  uint32_t EffectiveRows;

  MTL_DXGI_FORMAT_DESC DstFormat;

  bool Invalid = true;

  TextureUpdateCommand(BlitObject &Dst_, UINT DstSubresource, const D3D11_BOX *pDstBox) :
      pDst(Dst_.pResource),
      DstSubresource(DstSubresource),
      DstFormat(Dst_.FormatDescription) {

    if (DstFormat.PixelFormat == WMTPixelFormatInvalid || DstFormat.BytesPerTexel == 0)
      return;

    switch (Dst_.Dimension) {
    default: {
      return;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D: {
      D3D11_TEXTURE1D_DESC &dst_desc = Dst_.Texture1DDesc;

      if (DstSubresource >= dst_desc.MipLevels * dst_desc.ArraySize)
        return;

      Dst.Format = dst_desc.Format;
      Dst.MipLevel = DstSubresource % dst_desc.MipLevels;
      Dst.ArraySlice = DstSubresource / dst_desc.MipLevels;
      Dst.Width = std::max(1u, dst_desc.Width >> Dst.MipLevel);
      Dst.Height = 1;
      Dst.Depth = 1;
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D: {
      D3D11_TEXTURE2D_DESC1 dst_desc = Dst_.Texture2DDesc;

      if (DstSubresource >= dst_desc.MipLevels * dst_desc.ArraySize)
        return;

      Dst.Format = dst_desc.Format;
      Dst.MipLevel = DstSubresource % dst_desc.MipLevels;
      Dst.ArraySlice = DstSubresource / dst_desc.MipLevels;
      Dst.Width = std::max(1u, dst_desc.Width >> Dst.MipLevel);
      Dst.Height = std::max(1u, dst_desc.Height >> Dst.MipLevel);
      Dst.Depth = 1;
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D: {
      D3D11_TEXTURE3D_DESC1 dst_desc = Dst_.Texture3DDesc;

      if (DstSubresource >= dst_desc.MipLevels)
        return;

      Dst.Format = dst_desc.Format;
      Dst.MipLevel = DstSubresource;
      Dst.ArraySlice = 0;
      Dst.Width = std::max(1u, dst_desc.Width >> Dst.MipLevel);
      Dst.Height = std::max(1u, dst_desc.Height >> Dst.MipLevel);
      Dst.Depth = std::max(1u, dst_desc.Depth >> Dst.MipLevel);
      break;
    }
    }

    D3D11_BOX DstBox;

    if (pDstBox) {
      if (pDstBox->left >= pDstBox->right)
        return;
      if (pDstBox->top >= pDstBox->bottom)
        return;
      if (pDstBox->front >= pDstBox->back)
        return;
      DstBox = *pDstBox;
    } else {
      DstBox = {0, 0, 0, Dst.Width, Dst.Height, Dst.Depth};
    }

    // Discard, if box does't overlap with the texture at all
    if (DstBox.left >= Dst.Width)
      return;
    if (DstBox.top >= Dst.Height)
      return;
    if (DstBox.front >= Dst.Depth)
      return;

    // It is useful for copying between BC textures
    // since Metal takes virtual size
    // while D3D11 requires block size aligned (typically 4x)
    DstBox.right = std::min(DstBox.right, Dst.Width);
    DstBox.bottom = std::min(DstBox.bottom, Dst.Height);
    DstBox.back = std::min(DstBox.back, Dst.Depth);

    DstOrigin = {DstBox.left, DstBox.top, DstBox.front};
    DstSize = {DstBox.right - DstBox.left, DstBox.bottom - DstBox.top, DstBox.back - DstBox.front};

    if (DstFormat.Flag & MTL_DXGI_FORMAT_BC) {
      EffectiveBytesPerRow = (align(DstSize.width, 4u) >> 2) * DstFormat.BytesPerTexel;
      EffectiveRows = align(DstSize.height, 4u) >> 2;
    } else {
      EffectiveBytesPerRow = DstSize.width * DstFormat.BytesPerTexel;
      EffectiveRows = DstSize.height;
    }

    Invalid = false;
  }
};

struct DXMT_DRAW_ARGUMENTS {
  uint32_t VertexCount;
  uint32_t InstanceCount;
  uint32_t StartVertex;
  uint32_t StartInstance;
};

struct DXMT_DRAW_INDEXED_ARGUMENTS {
  uint32_t IndexCount;
  uint32_t InstanceCount;
  uint32_t StartIndex;
  int32_t BaseVertex;
  uint32_t StartInstance;
};

struct DXMT_DISPATCH_ARGUMENTS {
  uint32_t X;
  uint32_t Y;
  uint32_t Z;
};

template <typename ContextInternalState>
class MTLD3D11ContextExt;

enum class DrawCallStatus { Invalid, Ordinary, Tessellation, Geometry };

template <typename ContextInternalState> class MTLD3D11DeviceContextImplBase : public MTLD3D11DeviceContextBase {
  template<typename ContextInternalState_>
  friend class MTLD3D11ContextExt;

  using mutex_t = ContextInternalState::device_mutex_t;
public:
#ifdef __APPLE__
  std::shared_ptr<dxmt::FrameInterpolationState> GetFrameInterpolationState() override {
    return ext_.presentationState();
  }
#endif

  HRESULT
  STDMETHODCALLTYPE
  QueryInterface(REFIID riid, void **ppvObject) override {
    if (ppvObject == nullptr)
      return E_POINTER;

    *ppvObject = nullptr;

    if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3D11DeviceChild) || riid == __uuidof(ID3D11DeviceContext) ||
        riid == __uuidof(ID3D11DeviceContext1) || riid == __uuidof(ID3D11DeviceContext2) ||
        riid == __uuidof(ID3D11DeviceContext3) || riid == __uuidof(ID3D11DeviceContext4) ||
        riid == __uuidof(IMTLD3D11DeviceContext)) {
      *ppvObject = ref(this);
      return S_OK;
    }

    if (riid == __uuidof(IMTLD3D11ContextExt) || riid == __uuidof(IMTLD3D11ContextExt1) ||
        riid == __uuidof(IMTLD3D11ContextExt2) || riid == __uuidof(IMTLD3D11ContextExt3)
#ifdef __APPLE__
        || riid == __uuidof(IMTLD3D11ContextExt4)
        || riid == __uuidof(IMTLD3D11ContextExt5)
#endif
        ) {
      *ppvObject = ref(&ext_);
      return S_OK;
    }

    if (riid == __uuidof(ID3DUserDefinedAnnotation)) {
      *ppvObject = ref(&annotation_);
      return S_OK;
    }

    if (logQueryInterfaceError(__uuidof(ID3D11DeviceContext4), riid)) {
      WARN("D3D11DeviceContext: Unknown interface query ", str::format(riid));
    }
    return E_NOINTERFACE;
  }

  void
  STDMETHODCALLTYPE
  SetResourceMinLOD(ID3D11Resource *pResource, FLOAT MinLOD) override {
    if (auto expected = com_cast<IMTLMinLODClampable>(pResource)) {
      expected->SetMinLOD(MinLOD);
    }
  }

  FLOAT
  STDMETHODCALLTYPE
  GetResourceMinLOD(ID3D11Resource *pResource) override {
    if (auto expected = com_cast<IMTLMinLODClampable>(pResource)) {
      return expected->GetMinLOD();
    }
    return 0.0f;
  }

#pragma region Resource Manipulation

  void
  STDMETHODCALLTYPE
  ClearRenderTargetView(ID3D11RenderTargetView *pRenderTargetView, const FLOAT ColorRGBA[4]) override {
    std::lock_guard<mutex_t> lock(mutex);

    ClearRenderTargetView(static_cast<D3D11RenderTargetView *>(pRenderTargetView), ColorRGBA);
  }

  void
  STDMETHODCALLTYPE
  ClearUnorderedAccessViewUint(ID3D11UnorderedAccessView *pUnorderedAccessView, const UINT Values[4]) override {
    std::lock_guard<mutex_t> lock(mutex);

    ClearUnorderedAccessViewUint(static_cast<D3D11UnorderedAccessView *>(pUnorderedAccessView), Values);
  }

  void
  STDMETHODCALLTYPE
  ClearUnorderedAccessViewUint(D3D11UnorderedAccessView *pUAV, const UINT Values[4]) {
    if (auto tex = pUAV->texture())
      InvalidateDiscardedTexture(tex.ptr());
    InvalidateCurrentPass(true);
    SwitchToComputeEncoder();
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc;
    pUAV->GetDesc(&desc);
    if (desc.ViewDimension == D3D11_UAV_DIMENSION_BUFFER)
      EmitOP([=, buffer = pUAV->buffer(), viewId = pUAV->viewId(), slice = pUAV->bufferSlice(),
            value = std::array<uint32_t, 4>({Values[0], Values[1], Values[2], Values[3]}),
            is_raw = desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_RAW,
            format = desc.Format](ArgumentEncodingContext &enc) {
        if (is_raw) {
          auto [buffer_alloc, offset] = enc.access(buffer, slice.byteOffset, slice.byteLength, ResourceAccess::Write);
          enc.emulated_cmd.ClearBufferUint(buffer_alloc->buffer(), slice.byteOffset + offset, slice.byteLength >> 2, value);
        } else {
          if (format == DXGI_FORMAT_UNKNOWN) {
            auto [buffer_alloc, offset] = enc.access(buffer, slice.byteOffset, slice.byteLength, ResourceAccess::Write);
            enc.emulated_cmd.ClearBufferUint(buffer_alloc->buffer(), slice.byteOffset + offset, slice.byteLength >> 2, value);
          } else {
            auto [view, element_offset] = enc.access(buffer, viewId, ResourceAccess::Write);
            enc.emulated_cmd.ClearTextureBufferUint(view.texture, slice.firstElement + element_offset, slice.elementCount, value);
          }
        }
      });
    else
      EmitOP([=, texture = pUAV->texture(), viewId = pUAV->viewId(),
            value = std::array<uint32_t, 4>({Values[0], Values[1], Values[2], Values[3]}),
            dimension = desc.ViewDimension](ArgumentEncodingContext &enc) mutable {
        auto view_format = texture->pixelFormat(viewId);
        auto uint_format = MTLGetUnsignedIntegerFormat((WMTPixelFormat)view_format);
        /* RG11B10Float is a special case */
        if (view_format == WMTPixelFormatRG11B10Float) {
          uint_format = WMTPixelFormatR32Uint;
          value[0] = ((value[0] & 0x7FF) << 0) | ((value[1] & 0x7FF) << 11) | ((value[2] & 0x3FF) << 22);
        }

        if (uint_format == WMTPixelFormatInvalid) {
          WARN("ClearUnorderedAccessViewUint: unhandled format ", view_format);
          return;
        }
        auto viewChecked = texture->checkViewUseFormat(viewId, uint_format);
        WMT::Texture texture_handle = enc.access(texture, viewChecked, ResourceAccess::Write).texture;
        switch (dimension) {
        default:
          break;
        case D3D11_UAV_DIMENSION_TEXTURE1D:
        case D3D11_UAV_DIMENSION_TEXTURE2D:
          enc.emulated_cmd.ClearTexture2DUint(texture_handle, value);
          break;
        case D3D11_UAV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_UAV_DIMENSION_TEXTURE2DARRAY:
          enc.emulated_cmd.ClearTexture2DArrayUint(texture_handle, value);
          break;
        case D3D11_UAV_DIMENSION_TEXTURE3D:
          enc.emulated_cmd.ClearTexture3DUint(texture_handle, value);
          break;
        }
      });
    InvalidateCurrentPass();
  }

  void
  STDMETHODCALLTYPE
  ClearUnorderedAccessViewFloat(ID3D11UnorderedAccessView *pUnorderedAccessView, const FLOAT Values[4]) override {
    std::lock_guard<mutex_t> lock(mutex);

    ClearUnorderedAccessViewFloat(static_cast<D3D11UnorderedAccessView *>(pUnorderedAccessView), Values);
  }

  void
  STDMETHODCALLTYPE
  ClearUnorderedAccessViewFloat(D3D11UnorderedAccessView *pUAV, const FLOAT Values[4])  {
    if (auto tex = pUAV->texture())
      InvalidateDiscardedTexture(tex.ptr());
    InvalidateCurrentPass(true);
    SwitchToComputeEncoder();
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc;
    pUAV->GetDesc(&desc);
    if (desc.ViewDimension == D3D11_UAV_DIMENSION_BUFFER)
      EmitOP([=, buffer = pUAV->buffer(), viewId = pUAV->viewId(), slice = pUAV->bufferSlice(),
            value = std::array<float, 4>({Values[0], Values[1], Values[2], Values[3]}),
            is_raw = desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_RAW,
            format = desc.Format](ArgumentEncodingContext &enc) {
        if (is_raw) {
          auto [buffer_alloc, offset] = enc.access(buffer, slice.byteOffset, slice.byteLength, ResourceAccess::Write);
          enc.emulated_cmd.ClearBufferFloat(buffer_alloc->buffer(), slice.byteOffset + offset, slice.byteLength >> 2, value);
        } else {
          if (format == DXGI_FORMAT_UNKNOWN) {
            auto [buffer_alloc, offset] = enc.access(buffer, slice.byteOffset, slice.byteLength, ResourceAccess::Write);
            enc.emulated_cmd.ClearBufferFloat(buffer_alloc->buffer(), slice.byteOffset + offset, slice.byteLength >> 2, value);
          } else {
            auto [view, element_offset] = enc.access(buffer, viewId, ResourceAccess::Write);
            enc.emulated_cmd.ClearTextureBufferFloat(view.texture, slice.firstElement + element_offset, slice.elementCount, value);
          }
        }
      });
    else
      EmitOP([=, texture = pUAV->texture(), viewId = pUAV->viewId(), dimension = desc.ViewDimension,
            value = std::array<float, 4>({Values[0], Values[1], Values[2], Values[3]})](ArgumentEncodingContext &enc) {
        WMT::Texture texture_handle = enc.access(texture, viewId, ResourceAccess::Write).texture;
        switch (dimension) {
        default:
          break;
        case D3D11_UAV_DIMENSION_TEXTURE1D:
        case D3D11_UAV_DIMENSION_TEXTURE2D:
          enc.emulated_cmd.ClearTexture2DFloat(texture_handle, value);
          break;
        case D3D11_UAV_DIMENSION_TEXTURE1DARRAY:
        case D3D11_UAV_DIMENSION_TEXTURE2DARRAY:
          enc.emulated_cmd.ClearTexture2DArrayFloat(texture_handle, value);
          break;
        case D3D11_UAV_DIMENSION_TEXTURE3D:
          enc.emulated_cmd.ClearTexture3DFloat(texture_handle, value);
          break;
        }
      });
    InvalidateCurrentPass();
  }

  void
  STDMETHODCALLTYPE
  ClearDepthStencilView(ID3D11DepthStencilView *pDepthStencilView, UINT ClearFlags, FLOAT Depth, UINT8 Stencil)
      override {
    std::lock_guard<mutex_t> lock(mutex);

    ClearDepthStencilView(static_cast<D3D11DepthStencilView*>(pDepthStencilView), ClearFlags, Depth, Stencil);
  }

  void
  STDMETHODCALLTYPE
  ClearView(ID3D11View *pView, const FLOAT Color[4], const D3D11_RECT *pRect, UINT NumRects) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (NumRects && !pRect)
      return;
    if (!pView)
      return;

    auto color = std::array<float, 4>({Color[0], Color[1], Color[2], Color[3]});

    while (auto expected = com_cast<ID3D11RenderTargetView>(pView)) {
      auto rtv = static_cast<D3D11RenderTargetView *>(expected.ptr());
      // d3d11 spec: ClearView doesn’t support 3D textures.
      if (rtv->texture()->textureType(rtv->viewId()) == WMTTextureType3D)
        return;
      // check if rtv is fully cleared (which can be potentially optimized as a LoadActionClear)
      while (NumRects <= 1) {
        if (pRect) {
          if (pRect[0].top != 0 || pRect[0].left != 0)
            break;
          if (pRect[0].bottom < 0 || pRect[0].right < 0)
            break;
          if (uint32_t(pRect[0].right) != rtv->description().Width)
            break;
          if (uint32_t(pRect[0].bottom) != rtv->description().Height)
            break;
        }
        return ClearRenderTargetView(rtv, Color);
      }
      if (auto tex = rtv->texture())
        InvalidateDiscardedTexture(tex.ptr());
      InvalidateCurrentPass(true);
      EmitST([texture = rtv->texture(), view = rtv->viewId(), plane = rtv->description().DepthPlane](ArgumentEncodingContext &enc) {
        enc.clear_rt_cmd.begin(texture, view, plane);
      });
      for (unsigned i = 0; i < NumRects; i++) {
        auto rect = pRect[i];
        uint32_t rect_offset_x = std::max(rect.left, (LONG)0);
        uint32_t rect_offset_y = std::max(rect.top, (LONG)0);
        int32_t rect_width = rect.right - rect_offset_x;
        int32_t rect_height = rect.bottom - rect_offset_y;
        if (rect_height <= 0 || rect_width <= 0)
          continue;
        EmitOP([=, array_length = rtv->description().RenderTargetArrayLength](ArgumentEncodingContext &enc) {
          enc.clear_rt_cmd.clear(rect_offset_x, rect_offset_y, rect_width, rect_height, array_length, color);
        });
      }
      EmitST([](ArgumentEncodingContext &enc) { 
        enc.clear_rt_cmd.end();
      });
      return;
    }

    while (auto expected = com_cast<ID3D11DepthStencilView>(pView)) {
      auto dsv = static_cast<D3D11DepthStencilView *>(expected.ptr());
      // d3d11 spec: ClearView doesn’t support 3D textures.
      if (dsv->texture()->textureType(dsv->viewId()) == WMTTextureType3D)
        return;
      // check if rtv is fully cleared (which can be potentially optimized as a LoadActionClear)
      while (NumRects <= 1) {
        if (pRect) {
          if (pRect[0].top != 0 || pRect[0].left != 0)
            break;
          if (pRect[0].bottom < 0 || pRect[0].right < 0)
            break;
          if (uint32_t(pRect[0].right) != dsv->description().Width)
            break;
          if (uint32_t(pRect[0].bottom) != dsv->description().Height)
            break;
        }
        return ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, color[0], 0);
      }
      if (auto tex = dsv->texture())
        InvalidateDiscardedTexture(tex.ptr());
      InvalidateCurrentPass(true);
      EmitST([texture = dsv->texture(), view = dsv->viewId()](ArgumentEncodingContext &enc) {
        enc.clear_rt_cmd.begin(texture, view, 0, D3D11_CLEAR_DEPTH);
      });
      for (unsigned i = 0; i < NumRects; i++) {
        auto rect = pRect[i];
        uint32_t rect_offset_x = std::max(rect.left, (LONG)0);
        uint32_t rect_offset_y = std::max(rect.top, (LONG)0);
        int32_t rect_width = rect.right - rect_offset_x;
        int32_t rect_height = rect.bottom - rect_offset_y;
        if (rect_height <= 0 || rect_width <= 0)
          continue;
        EmitOP([=, depth = color[0]](ArgumentEncodingContext &enc) {
          enc.clear_rt_cmd.clear(rect_offset_x, rect_offset_y, rect_width, rect_height, depth, 0);
        });
      }
      EmitST([](ArgumentEncodingContext &enc) { 
        enc.clear_rt_cmd.end();
      });
      return;
    }

    if (auto expected = com_cast<ID3D11UnorderedAccessView>(pView)) {
      InvalidateCurrentPass(true);
      auto uav = static_cast<D3D11UnorderedAccessView *>(expected.ptr());
      D3D11_UNORDERED_ACCESS_VIEW_DESC1 desc;
      uav->GetDesc1(&desc);
      if (desc.ViewDimension != D3D11_UAV_DIMENSION_BUFFER) {
        EmitST([=, texture = uav->texture(),
                view = uav->viewId()](ArgumentEncodingContext &enc) {
          enc.clear_uav_cmd.begin(color, texture.ptr(), view);
        });
      } else if (desc.Buffer.Flags & D3D11_BUFFER_UAV_FLAG_RAW) {
        EmitST([=, buffer = uav->buffer(),
                view = uav->viewId()](ArgumentEncodingContext &enc) {
          enc.clear_uav_cmd.begin(color, buffer.ptr(), view);
        });
      } else {
        EmitST([=, buffer = uav->buffer()](ArgumentEncodingContext &enc) {
          enc.clear_uav_cmd.begin(color, buffer.ptr());
        });
      }
      for (unsigned i = 0; i < NumRects; i++) {
        auto rect = pRect[i];
        uint32_t rect_offset_x = std::max(rect.left, (LONG)0);
        uint32_t rect_offset_y = std::max(rect.top, (LONG)0);
        int32_t rect_width = rect.right - rect_offset_x;
        int32_t rect_height = rect.bottom - rect_offset_y;
        if (rect_height <= 0 || rect_width <= 0)
          continue;
        EmitOP([=](ArgumentEncodingContext &enc) {
          enc.clear_uav_cmd.clear(rect_offset_x, rect_offset_y, rect_width, rect_height);
        });
      }
      EmitST([](ArgumentEncodingContext &enc) { enc.clear_uav_cmd.end(); });
      return;
    }
  }

  void
  STDMETHODCALLTYPE
  GenerateMips(ID3D11ShaderResourceView *pShaderResourceView) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (auto srv = static_cast<D3D11ShaderResourceView *>(pShaderResourceView)) {
      D3D11_SHADER_RESOURCE_VIEW_DESC desc;
      pShaderResourceView->GetDesc(&desc);
      if (desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFER || desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX) {
        return;
      }
      if (auto tex = srv->texture())
        InvalidateDiscardedTexture(tex.ptr());
      SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
      EmitOP([tex = srv->texture(), viewId = srv->viewId()](ArgumentEncodingContext &enc) {
        // workaround: mipmap generation of a8unorm is borked, so use a r8unorm view
        auto fixedViewId = viewId;
        if (tex->pixelFormat(viewId) == WMTPixelFormatA8Unorm) {
          fixedViewId = tex->checkViewUseFormat(viewId, WMTPixelFormatR8Unorm);
        }
        WMT::Texture texture = enc.access(tex, fixedViewId, ResourceAccess::ReadWrite).texture;
        if (texture.mipmapLevelCount() > 1) {
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_generate_mipmaps>();
          cmd.type = WMTBlitCommandGenerateMipmaps;
          cmd.texture = texture;
        }
      });
    }
  }

  void
  STDMETHODCALLTYPE
  ResolveSubresource(
      ID3D11Resource *pDstResource, UINT DstSubresource, ID3D11Resource *pSrcResource, UINT SrcSubresource,
      DXGI_FORMAT Format
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!pDstResource || !pSrcResource)
      return;
    if (pDstResource == pSrcResource && DstSubresource == SrcSubresource)
      return;

    BlitObject Dst(device, pDstResource);
    if (Dst.Dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D)
      return;
    if (Dst.Texture2DDesc.SampleDesc.Count != 1)
      return;
    if (DstSubresource >= Dst.Texture2DDesc.MipLevels * Dst.Texture2DDesc.ArraySize)
      return;

    BlitObject Src(device, pSrcResource);
    if (Src.Dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D)
      return;
    if (SrcSubresource >= Src.Texture2DDesc.MipLevels * Src.Texture2DDesc.ArraySize)
      return;

    if (Src.Texture2DDesc.SampleDesc.Count == 1)
      return CopyTexture(TextureCopyCommand(Dst, DstSubresource, 0, 0, 0, Src, SrcSubresource, nullptr));


    MTL_DXGI_FORMAT_DESC format_desc;
    if (FAILED(MTLQueryDXGIFormat(device->GetMTLDevice(), Format, format_desc))) {
      ERR("ResolveSubresource: invalid format ", Format);
      return;
    }
    InvalidateCurrentPass();
    auto dst_tex = static_cast<D3D11ResourceCommon *>(pDstResource)->texture();
    if (dst_tex)
      InvalidateDiscardedTexture(dst_tex.ptr());
    EmitOP([src = static_cast<D3D11ResourceCommon *>(pSrcResource)->texture(),
            dst = std::move(dst_tex),
            dst_level = DstSubresource % Dst.Texture2DDesc.MipLevels,
            dst_slice = DstSubresource / Dst.Texture2DDesc.MipLevels, SrcSubresource,
            format = format_desc.PixelFormat](ArgumentEncodingContext &enc) mutable {
      TextureViewDescriptor src_desc;
      src_desc.format = format;
      src_desc.type = src->textureType();
      src_desc.arraySize = 1;
      src_desc.firstArraySlice = SrcSubresource; // src must be a MS(Array) texture which has exactly 1 mipmap level
      src_desc.miplevelCount = 1;
      src_desc.firstMiplevel = 0;

      TextureViewDescriptor dst_desc;
      dst_desc.format = format;
      dst_desc.type = WMTTextureType2D;
      dst_desc.arraySize = 1;
      dst_desc.firstArraySlice = dst_slice;
      dst_desc.miplevelCount = 1;
      dst_desc.firstMiplevel = dst_level;

      auto src_view = src->createView(src_desc);
      auto dst_view = dst->createView(dst_desc);

      enc.resolveTexture(forward_rc(src), src_view, forward_rc(dst), dst_view);
    });
  }

  void
  STDMETHODCALLTYPE
  CopyResource(ID3D11Resource *pDstResource, ID3D11Resource *pSrcResource) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!pDstResource || !pSrcResource || (pDstResource == pSrcResource))
      return;

    BlitObject Dst(device, pDstResource);
    BlitObject Src(device, pSrcResource);

    switch (Dst.Dimension) {
    case D3D11_RESOURCE_DIMENSION_UNKNOWN:
      break;
    case D3D11_RESOURCE_DIMENSION_BUFFER: {
      if (Src.Dimension != D3D11_RESOURCE_DIMENSION_BUFFER)
        return;
      CopyBuffer((ID3D11Buffer *)pDstResource, 0, 0, 0, 0, (ID3D11Buffer *)pSrcResource, 0, nullptr);
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE1D: {
      D3D11_TEXTURE1D_DESC desc;
      ((ID3D11Texture1D *)pSrcResource)->GetDesc(&desc);
      for (auto sub : EnumerateSubresources(desc)) {
        CopyTexture(TextureCopyCommand(Dst, sub.SubresourceId, 0, 0, 0, Src, sub.SubresourceId, nullptr));
      }
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE2D: {
      D3D11_TEXTURE2D_DESC1 desc;
      ((ID3D11Texture2D1 *)pSrcResource)->GetDesc1(&desc);
      for (auto sub : EnumerateSubresources(desc)) {
        CopyTexture(TextureCopyCommand(Dst, sub.SubresourceId, 0, 0, 0, Src, sub.SubresourceId, nullptr));
      }
      break;
    }
    case D3D11_RESOURCE_DIMENSION_TEXTURE3D: {
      D3D11_TEXTURE3D_DESC1 desc;
      ((ID3D11Texture3D1 *)pSrcResource)->GetDesc1(&desc);
      for (auto sub : EnumerateSubresources(desc)) {
        CopyTexture(TextureCopyCommand(Dst, sub.SubresourceId, 0, 0, 0, Src, sub.SubresourceId, nullptr));
      }
      break;
    }
    }
  }

  void
  STDMETHODCALLTYPE
  CopySubresourceRegion(
      ID3D11Resource *pDstResource, UINT DstSubresource, UINT DstX, UINT DstY, UINT DstZ, ID3D11Resource *pSrcResource,
      UINT SrcSubresource, const D3D11_BOX *pSrcBox
  ) override {
    CopySubresourceRegion1(pDstResource, DstSubresource, DstX, DstY, DstZ, pSrcResource, SrcSubresource, pSrcBox, 0);
  }

  void
  STDMETHODCALLTYPE
  CopySubresourceRegion1(
      ID3D11Resource *pDstResource, UINT DstSubresource, UINT DstX, UINT DstY, UINT DstZ, ID3D11Resource *pSrcResource,
      UINT SrcSubresource, const D3D11_BOX *pSrcBox, UINT CopyFlags
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!pDstResource)
      return;
    if (!pSrcResource)
      return;

    BlitObject Dst(device, pDstResource);
    BlitObject Src(device, pSrcResource);

    switch (Dst.Dimension) {
    case D3D11_RESOURCE_DIMENSION_UNKNOWN:
      break;
    case D3D11_RESOURCE_DIMENSION_BUFFER: {
      if (Src.Dimension != D3D11_RESOURCE_DIMENSION_BUFFER)
        return;
      CopyBuffer(
          (ID3D11Buffer *)pDstResource, DstSubresource, DstX, DstY, DstZ, (ID3D11Buffer *)pSrcResource, SrcSubresource,
          pSrcBox
      );
      break;
    }
    default:
      if (Src.Dimension == D3D11_RESOURCE_DIMENSION_BUFFER)
        return;
      CopyTexture(TextureCopyCommand(Dst, DstSubresource, DstX, DstY, DstZ, Src, SrcSubresource, pSrcBox));
      break;
    }
  }

  void
  STDMETHODCALLTYPE
  CopyStructureCount(ID3D11Buffer *pDstBuffer, UINT DstAlignedByteOffset, ID3D11UnorderedAccessView *pSrcView)
      override {
    std::lock_guard<mutex_t> lock(mutex);

    if (auto uav = static_cast<D3D11UnorderedAccessView *>(pSrcView)) {
      if (!uav->hasCounter())
        return;
      if (auto staging_dst = GetStagingResource(pDstBuffer, 0)) {
        SwitchToBlitEncoder(CommandBufferState::ReadbackBlitEncoderActive);
        UseCopyDestination(staging_dst);
        EmitOP([=, dst_ = std::move(staging_dst), counter = uav->counter(),
                uav_buffer = uav->buffer()](ArgumentEncodingContext &enc) {
          auto [dst_buffer, dst_offset] = enc.access(dst_->buffer(), DstAlignedByteOffset, 4, ResourceAccess::Write);
          auto [counter_buffer, counter_offset] = enc.access(counter, uav_buffer);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = 4;
          cmd.src = counter_buffer->buffer();
          cmd.src_offset = counter_offset;
          cmd.dst = dst_buffer->buffer();
          cmd.dst_offset = DstAlignedByteOffset + dst_offset;
        });
      } else if (auto dst_bind = GetResourceCommon(pDstBuffer)) {
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        EmitOP([=, dst = dst_bind->buffer(), counter = uav->counter(),
                uav_buffer = uav->buffer()](ArgumentEncodingContext &enc) {
          auto [dst_buffer, dst_offset] = enc.access(dst, DstAlignedByteOffset, 4, ResourceAccess::Write);
          auto [counter_buffer, counter_offset] = enc.access(counter, uav_buffer);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = 4;
          cmd.src = counter_buffer->buffer();
          cmd.src_offset = counter_offset;
          cmd.dst = dst_buffer->buffer();
          cmd.dst_offset = DstAlignedByteOffset + dst_offset;
        });
      }
    }
  }

  void
  STDMETHODCALLTYPE
  UpdateSubresource(
      ID3D11Resource *pDstResource, UINT DstSubresource, const D3D11_BOX *pDstBox, const void *pSrcData,
      UINT SrcRowPitch, UINT SrcDepthPitch
  ) override {
    UpdateSubresource1(pDstResource, DstSubresource, pDstBox, pSrcData, SrcRowPitch, SrcDepthPitch, 0);
  }

  void
  STDMETHODCALLTYPE
  UpdateSubresource1(
      ID3D11Resource *pDstResource, UINT DstSubresource, const D3D11_BOX *pDstBox, const void *pSrcData,
      UINT SrcRowPitch, UINT SrcDepthPitch, UINT CopyFlags
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!pDstResource)
      return;

    BlitObject Dst(device, pDstResource);

    if (Dst.Dimension == D3D11_RESOURCE_DIMENSION_BUFFER) {
      D3D11_BUFFER_DESC desc;
      ((ID3D11Buffer *)pDstResource)->GetDesc(&desc);
      uint32_t copy_offset = 0;
      uint32_t copy_len = desc.ByteWidth;
      if (pDstBox) {
        if (pDstBox->right <= pDstBox->left) {
          return;
        }
        copy_offset = pDstBox->left;
        copy_len = pDstBox->right - copy_offset;
      }
      UINT buffer_len = 0;
      UINT unused_bind_flag = 0;
      if (auto dynamic = GetDynamicBuffer(pDstResource, &buffer_len, &unused_bind_flag)) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        if ((CopyFlags & D3D11_COPY_DISCARD) || (copy_len == buffer_len && copy_offset == 0)) {
          Map(pDstResource, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
          auto [allocation, sub] = GetDynamicBufferAllocation(dynamic);
          allocation->updateContents(copy_offset, pSrcData, copy_len, sub);
          Unmap(pDstResource, 0);
          return;
        }
        if (CopyFlags & D3D11_COPY_NO_OVERWRITE) {
          Map(pDstResource, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &mapped);
          auto [allocation, sub] = GetDynamicBufferAllocation(dynamic);
          allocation->updateContents(copy_offset, pSrcData, copy_len, sub);
          Unmap(pDstResource, 0);
          return;
        }
      }
      if (auto staging = GetStagingResource(pDstResource, DstSubresource); unlikely(staging)) {
        // Per MSDN: The CPU copies data from memory to a subresource created in non-mappable memory.
        // Also MSDN: A resource cannot be used as a destination if: the resource is created with immutable or
        // dynamic usage.
        // So it's legal?
        UNIMPLEMENTED("update buffer: staging");
      } else if (auto bindable = GetResourceCommon(pDstResource)) {
        auto [staging_buffer, offset] = AllocateStagingBuffer(copy_len, 16);
        staging_buffer.updateContents(offset, pSrcData, copy_len);
        SwitchToBlitEncoder(CommandBufferState::UpdateBlitEncoderActive);
        EmitOP([staging_buffer, offset, dst = bindable->buffer(), copy_offset, copy_len](ArgumentEncodingContext &enc) {
          auto [dst_buffer, dst_offset] = enc.access(dst, copy_offset, copy_len, ResourceAccess::Write);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = copy_len;
          cmd.src = staging_buffer;
          cmd.src_offset = offset;
          cmd.dst = dst_buffer->buffer();
          cmd.dst_offset = copy_offset + dst_offset;
        });
      } else {
        UNREACHABLE
      }
      return;
    }

    UpdateTexture(TextureUpdateCommand(Dst, DstSubresource, pDstBox), pSrcData, SrcRowPitch, SrcDepthPitch, CopyFlags);
  }

  void
  STDMETHODCALLTYPE
  DiscardResource(ID3D11Resource *pResource) override {
    /*
    All the Discard* API is not implemented and that's probably fine (as it's
    more like a hint of optimization, and Metal manages resources on its own)
    FIXME: for render targets we can use this information: LoadActionDontCare
    FIXME: A Map with D3D11_MAP_WRITE type could become D3D11_MAP_WRITE_DISCARD?
    */
    ERR_ONCE("Not implemented");
  }

  void
  STDMETHODCALLTYPE
  DiscardView(ID3D11View *pResourceView) override {
    DiscardView1(pResourceView, 0, 0);
  }

  void
  STDMETHODCALLTYPE
  DiscardView1(ID3D11View *pResourceView, const D3D11_RECT *pRects, UINT NumRects) override {
    if (!pResourceView || (NumRects && !pRects) || NumRects)
      return;
    std::lock_guard<mutex_t> lock(mutex);

    if (auto rtv_com = com_cast<ID3D11RenderTargetView>(pResourceView)) {
      auto *rtv = static_cast<D3D11RenderTargetView *>(rtv_com.ptr());
      auto tex = rtv->texture();
      if (!tex)
        return;
      for (unsigned i = 0; i < state_.OutputMerger.NumRTVs; i++) {
        if (state_.OutputMerger.RTVs[i].ptr() == rtv) {
          InvalidateCurrentPass();
          break;
        }
      }
      MarkViewDiscarded(tex, rtv->viewId());
      EmitOP([tex = std::move(tex), view = rtv->viewId()](ArgumentEncodingContext &enc) {
        enc.discardLastRenderAttachment(tex, view, false, 0);
      });
      return;
    }

    if (auto dsv_com = com_cast<ID3D11DepthStencilView>(pResourceView)) {
      auto *dsv = static_cast<D3D11DepthStencilView *>(dsv_com.ptr());
      auto tex = dsv->texture();
      if (!tex)
        return;
      const uint8_t planar_flags = DepthStencilPlanarFlags(dsv->pixelFormat());
      const uint8_t writable_flags = planar_flags & ~uint8_t(dsv->readonlyFlags());
      if (!writable_flags)
        return;
      if (state_.OutputMerger.DSV.ptr() == dsv)
        InvalidateCurrentPass();
      MarkViewDiscarded(tex, dsv->viewId());
      EmitOP([tex = std::move(tex), view = dsv->viewId(), writable_flags](ArgumentEncodingContext &enc) {
        enc.discardLastRenderAttachment(tex, view, true, writable_flags);
      });
    }
  }
#pragma endregion

#pragma region DrawCall

  void
  STDMETHODCALLTYPE
  Draw(UINT VertexCount, UINT StartVertexLocation) override {
    if (unlikely(!VertexCount))
      return;
    std::lock_guard<mutex_t> lock(mutex);

    WMTPrimitiveType Primitive;
    uint32_t ControlPointCount;
    if(!to_metal_primitive_type(state_.InputAssembler.Topology, Primitive, ControlPointCount))
      return;
    DrawCallStatus status = PreDraw<false>();
    if (status == DrawCallStatus::Invalid)
      return;
    if (status == DrawCallStatus::Geometry) {
      return GeometryDraw(VertexCount, 1, StartVertexLocation, 0);
    }
    if (status == DrawCallStatus::Tessellation) {
      return TessellationDraw(ControlPointCount, VertexCount, 1, StartVertexLocation, 0);
    }
    EmitOP([Primitive, StartVertexLocation, VertexCount](ArgumentEncodingContext& enc) {
      enc.bumpVisibilityResultOffset();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_draw>();
      cmd.type = WMTRenderCommandDraw;
      cmd.primitive_type = Primitive;
      cmd.vertex_start = StartVertexLocation;
      cmd.vertex_count = VertexCount;
      cmd.base_instance = 0;
      cmd.instance_count = 1;
    });
  }

  void
  STDMETHODCALLTYPE
  DrawIndexed(UINT IndexCount, UINT StartIndexLocation, INT BaseVertexLocation) override {
    if (unlikely(!IndexCount))
      return;
    std::lock_guard<mutex_t> lock(mutex);

    WMTPrimitiveType Primitive;
    uint32_t ControlPointCount;
    if(!to_metal_primitive_type(state_.InputAssembler.Topology, Primitive, ControlPointCount))
      return;
    DrawCallStatus status = PreDraw<true>();
    if (status == DrawCallStatus::Invalid)
      return;
    if (status == DrawCallStatus::Geometry) {
      return GeometryDrawIndexed(IndexCount, StartIndexLocation, BaseVertexLocation, 1, 0);
    }
    if (status == DrawCallStatus::Tessellation) {
      return TessellationDrawIndexed(ControlPointCount, IndexCount, StartIndexLocation, BaseVertexLocation, 1, 0);
    };
    auto IndexType =
        state_.InputAssembler.IndexBufferFormat == DXGI_FORMAT_R32_UINT ? WMTIndexTypeUInt32 : WMTIndexTypeUInt16;
    auto IndexBufferOffset =
        state_.InputAssembler.IndexBufferOffset +
        StartIndexLocation * (state_.InputAssembler.IndexBufferFormat == DXGI_FORMAT_R32_UINT ? 4 : 2);
    EmitOP([IndexType, IndexBufferOffset, Primitive, IndexCount, BaseVertexLocation](ArgumentEncodingContext &enc) {
      enc.bumpVisibilityResultOffset();
      auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_draw_indexed>();
      cmd.type = WMTRenderCommandDrawIndexed;
      cmd.primitive_type = Primitive;
      cmd.index_count = IndexCount;
      cmd.index_type = IndexType;
      cmd.index_buffer = index_buffer;
      cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
      cmd.base_vertex = BaseVertexLocation;
      cmd.base_instance = 0;
      cmd.instance_count = 1;
    });
  }

  void
  STDMETHODCALLTYPE
  DrawInstanced(UINT VertexCountPerInstance, UINT InstanceCount, UINT StartVertexLocation, UINT StartInstanceLocation)
      override {
    if (unlikely(!VertexCountPerInstance || !InstanceCount))
      return;
    std::lock_guard<mutex_t> lock(mutex);

    WMTPrimitiveType Primitive;
    uint32_t ControlPointCount;
    if (!to_metal_primitive_type(state_.InputAssembler.Topology, Primitive, ControlPointCount))
      return;
    DrawCallStatus status = PreDraw<false>();
    if (status == DrawCallStatus::Invalid)
      return;
    if (status == DrawCallStatus::Geometry) {
      return GeometryDraw(VertexCountPerInstance, InstanceCount, StartVertexLocation, StartInstanceLocation);
    }
    if (status == DrawCallStatus::Tessellation) {
      return TessellationDraw(
          ControlPointCount, VertexCountPerInstance, InstanceCount, StartVertexLocation, StartInstanceLocation
      );
    }
    EmitOP([Primitive, StartVertexLocation, VertexCountPerInstance, InstanceCount,
          StartInstanceLocation](ArgumentEncodingContext &enc) {
      enc.bumpVisibilityResultOffset();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_draw>();
      cmd.type = WMTRenderCommandDraw;
      cmd.primitive_type = Primitive;
      cmd.vertex_start = StartVertexLocation;
      cmd.vertex_count = VertexCountPerInstance;
      cmd.instance_count = InstanceCount;
      cmd.base_instance = StartInstanceLocation;
    });
  }

  void
  STDMETHODCALLTYPE
  DrawIndexedInstanced(
      UINT IndexCountPerInstance, UINT InstanceCount, UINT StartIndexLocation, INT BaseVertexLocation,
      UINT StartInstanceLocation
  ) override {
    if (unlikely(!IndexCountPerInstance || !InstanceCount))
      return;
    std::lock_guard<mutex_t> lock(mutex);

    WMTPrimitiveType Primitive;
    uint32_t ControlPointCount;
    if(!to_metal_primitive_type(state_.InputAssembler.Topology, Primitive, ControlPointCount))
      return;
    DrawCallStatus status = PreDraw<true>();
    if (status == DrawCallStatus::Invalid)
      return;
    if (status == DrawCallStatus::Geometry) {
      return GeometryDrawIndexed(
          IndexCountPerInstance, StartIndexLocation, BaseVertexLocation, InstanceCount, StartInstanceLocation
      );
    }
    if (status == DrawCallStatus::Tessellation) {
      return TessellationDrawIndexed(
          ControlPointCount, IndexCountPerInstance, StartIndexLocation, BaseVertexLocation, InstanceCount,
          StartInstanceLocation
      );
    }
    auto IndexType =
        state_.InputAssembler.IndexBufferFormat == DXGI_FORMAT_R32_UINT ? WMTIndexTypeUInt32 : WMTIndexTypeUInt16;
    auto IndexBufferOffset =
        state_.InputAssembler.IndexBufferOffset +
        StartIndexLocation * (state_.InputAssembler.IndexBufferFormat == DXGI_FORMAT_R32_UINT ? 4 : 2);
    EmitOP([IndexType, IndexBufferOffset, Primitive, InstanceCount, BaseVertexLocation, StartInstanceLocation,
          IndexCountPerInstance](ArgumentEncodingContext &enc) {
      enc.bumpVisibilityResultOffset();
      auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_draw_indexed>();
      cmd.type = WMTRenderCommandDrawIndexed;
      cmd.primitive_type = Primitive;
      cmd.index_count = IndexCountPerInstance;
      cmd.index_type = IndexType;
      cmd.index_buffer = index_buffer;
      cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
      cmd.base_vertex = BaseVertexLocation;
      cmd.base_instance = StartInstanceLocation;
      cmd.instance_count = InstanceCount;
    });
  }

  void
  TessellationDraw(
      UINT NumControlPoint, UINT VertexCountPerInstance, UINT InstanceCount, UINT StartVertexLocation,
      UINT StartInstanceLocation
  ) {
    auto draw_arguments_offset = PreAllocateArgumentBuffer(sizeof(DXMT_DRAW_ARGUMENTS), 32);
    auto max_object_threadgroups = max_object_threadgroups_;
    EmitOP([=](ArgumentEncodingContext &enc) {
      DXMT_DRAW_ARGUMENTS *draw_argument = enc.getMappedArgumentBuffer<DXMT_DRAW_ARGUMENTS>(draw_arguments_offset);
      draw_argument->StartVertex = StartVertexLocation;
      draw_argument->VertexCount = VertexCountPerInstance;
      draw_argument->InstanceCount = InstanceCount;
      draw_argument->StartInstance = StartInstanceLocation;

      auto PatchCountPerInstance = VertexCountPerInstance / NumControlPoint;
      auto PatchPerGroup = 32 / enc.tess_threads_per_patch;
      auto ThreadsPerPatch = enc.tess_threads_per_patch;
      auto PatchPerObjectInstance = (PatchCountPerInstance - 1) / PatchPerGroup + 1;

      if (PatchPerObjectInstance * InstanceCount > max_object_threadgroups) {
        WARN(
            "Omitted mesh draw (TS) because of too many object threadgroups (", PatchPerObjectInstance, "x",
            InstanceCount, ")"
        );
        return;
      }

      enc.bumpVisibilityResultOffset();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_tessellation_mesh_draw>();
      cmd.type = WMTRenderCommandDXMTTessellationMeshDraw;
      cmd.draw_arguments_offset = enc.getFinalArgumentBufferOffset(draw_arguments_offset);
      cmd.instance_count = InstanceCount;
      cmd.threads_per_patch = ThreadsPerPatch;
      cmd.patch_per_group = PatchPerGroup;
      cmd.patch_per_mesh_instance = PatchPerObjectInstance;
    });
  }

  void
  TessellationDrawIndexed(
      UINT NumControlPoint, UINT IndexCountPerInstance, UINT StartIndexLocation, INT BaseVertexLocation,
      UINT InstanceCount, UINT BaseInstance
  ) {
    auto IndexBufferOffset = state_.InputAssembler.IndexBufferOffset;
    auto draw_arguments_offset = PreAllocateArgumentBuffer(sizeof(DXMT_DRAW_INDEXED_ARGUMENTS), 32);
    auto max_object_threadgroups = max_object_threadgroups_;
    EmitOP([=](ArgumentEncodingContext &enc) {
      DXMT_DRAW_INDEXED_ARGUMENTS *draw_argument = enc.getMappedArgumentBuffer<DXMT_DRAW_INDEXED_ARGUMENTS>(draw_arguments_offset);
      draw_argument->BaseVertex = BaseVertexLocation;
      draw_argument->IndexCount = IndexCountPerInstance;
      draw_argument->StartIndex = StartIndexLocation;
      draw_argument->InstanceCount = InstanceCount;
      draw_argument->StartInstance = BaseInstance;

      auto PatchCountPerInstance = IndexCountPerInstance / NumControlPoint;
      auto PatchPerGroup = 32 / enc.tess_threads_per_patch;
      auto ThreadsPerPatch = enc.tess_threads_per_patch;
      auto PatchPerObjectInstance = (PatchCountPerInstance - 1) / PatchPerGroup + 1;

      if (PatchPerObjectInstance * InstanceCount > max_object_threadgroups) {
        WARN(
            "Omitted mesh draw (TS) because of too many object threadgroups (", PatchPerObjectInstance, "x",
            InstanceCount, ")"
        );
        return;
      }

      auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
      enc.bumpVisibilityResultOffset();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_tessellation_mesh_draw_indexed>();
      cmd.type = WMTRenderCommandDXMTTessellationMeshDrawIndexed;
      cmd.draw_arguments_offset = enc.getFinalArgumentBufferOffset(draw_arguments_offset);
      cmd.instance_count = InstanceCount;
      cmd.threads_per_patch = ThreadsPerPatch;
      cmd.patch_per_group = PatchPerGroup;
      cmd.patch_per_mesh_instance = PatchPerObjectInstance;
      cmd.index_buffer = index_buffer;
      cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
    });
  }

  void
  GeometryDraw(
      UINT VertexCountPerInstance, UINT InstanceCount, UINT StartVertexLocation,
      UINT StartInstanceLocation
  ) {
    auto draw_arguments_offset = PreAllocateArgumentBuffer(sizeof(DXMT_DRAW_ARGUMENTS), 32);
    auto max_object_threadgroups = max_object_threadgroups_;
    EmitOP([=, topo = state_.InputAssembler.Topology](ArgumentEncodingContext &enc) {
      DXMT_DRAW_ARGUMENTS *draw_argument = enc.getMappedArgumentBuffer<DXMT_DRAW_ARGUMENTS>(draw_arguments_offset);
      draw_argument->StartVertex = StartVertexLocation;
      draw_argument->VertexCount = VertexCountPerInstance;
      draw_argument->InstanceCount = InstanceCount;
      draw_argument->StartInstance = StartInstanceLocation;

      auto [vertex_per_warp, vertex_increment_per_wrap] = get_gs_vertex_count(topo);
      auto warp_count = (VertexCountPerInstance - 1) / vertex_increment_per_wrap + 1;

      if (warp_count * InstanceCount > max_object_threadgroups) {
        WARN("Omitted mesh draw (GS) because of too many object threadgroups(", warp_count, "x", InstanceCount, ")");
        return;
      }

      enc.bumpVisibilityResultOffset();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_geometry_draw>();
      cmd.type = WMTRenderCommandDXMTGeometryDraw;
      cmd.draw_arguments_offset = enc.getFinalArgumentBufferOffset(draw_arguments_offset);
      cmd.instance_count = InstanceCount;
      cmd.warp_count = warp_count;
      cmd.vertex_per_warp = vertex_per_warp;
    });
  }

  void
  GeometryDrawIndexed(
      UINT IndexCountPerInstance, UINT StartIndexLocation, INT BaseVertexLocation,
      UINT InstanceCount, UINT BaseInstance
  ) {
    auto IndexBufferOffset = state_.InputAssembler.IndexBufferOffset;
    auto draw_arguments_offset = PreAllocateArgumentBuffer(sizeof(DXMT_DRAW_INDEXED_ARGUMENTS), 32);
    auto max_object_threadgroups = max_object_threadgroups_;
    EmitOP([=, topo = state_.InputAssembler.Topology](ArgumentEncodingContext &enc) {
      DXMT_DRAW_INDEXED_ARGUMENTS *draw_argument = enc.getMappedArgumentBuffer<DXMT_DRAW_INDEXED_ARGUMENTS>(draw_arguments_offset);
      draw_argument->BaseVertex = BaseVertexLocation;
      draw_argument->IndexCount = IndexCountPerInstance;
      draw_argument->StartIndex = StartIndexLocation;
      draw_argument->InstanceCount = InstanceCount;
      draw_argument->StartInstance = BaseInstance;

      auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
      auto [vertex_per_warp, vertex_increment_per_wrap] = get_gs_vertex_count(topo);
      auto warp_count = (IndexCountPerInstance - 1) / vertex_increment_per_wrap + 1;

      if (warp_count * InstanceCount > max_object_threadgroups) {
        WARN("Omitted mesh draw (GS) because of too many object threadgroups(", warp_count, "x", InstanceCount, ")");
        return;
      }

      enc.bumpVisibilityResultOffset();
      enc.resolveRenderPassBarrier();
      // Skip the draw when the pipeline failed to compile: the encoder would
      // otherwise execute it under the previously bound PSO.
      if (enc.renderPipelineInvalid())
        return;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_geometry_draw_indexed>();
      cmd.type = WMTRenderCommandDXMTGeometryDrawIndexed;
      cmd.draw_arguments_offset = enc.getFinalArgumentBufferOffset(draw_arguments_offset);
      cmd.instance_count = InstanceCount;
      cmd.warp_count = warp_count;
      cmd.vertex_per_warp = vertex_per_warp;
      cmd.index_buffer = index_buffer;
      cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
    });
  }

  void
  STDMETHODCALLTYPE
  DrawIndexedInstancedIndirect(ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs) override {
    std::lock_guard<mutex_t> lock(mutex);

    WMTPrimitiveType Primitive;
    uint32_t ControlPointCount;
    if(!to_metal_primitive_type(state_.InputAssembler.Topology, Primitive, ControlPointCount))
      return;
    DrawCallStatus status = PreDraw<true>();
    if (status == DrawCallStatus::Invalid)
      return;
    if (status == DrawCallStatus::Geometry) {
      return GeometryDrawIndexedIndirect(pBufferForArgs, AlignedByteOffsetForArgs);
    }
    if (status == DrawCallStatus::Tessellation) {
      return TessellationDrawIndexedIndirect(ControlPointCount ,pBufferForArgs, AlignedByteOffsetForArgs);
    }
    auto IndexType =
        state_.InputAssembler.IndexBufferFormat == DXGI_FORMAT_R32_UINT ? WMTIndexTypeUInt32 : WMTIndexTypeUInt16;
    auto IndexBufferOffset = state_.InputAssembler.IndexBufferOffset;
    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([IndexType, IndexBufferOffset, Primitive, ArgBuffer = bindable->buffer(),
              AlignedByteOffsetForArgs](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access<PipelineStage::Vertex>(
            ArgBuffer, AlignedByteOffsetForArgs, sizeof(DXMT_DRAW_INDEXED_ARGUMENTS), ResourceAccess::Read
        );
        enc.bumpVisibilityResultOffset();
        auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
        enc.resolveRenderPassBarrier();
        // Skip the draw when the pipeline failed to compile: the encoder would
        // otherwise execute it under the previously bound PSO.
        if (enc.renderPipelineInvalid())
          return;
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_draw_indexed_indirect>();
        cmd.type = WMTRenderCommandDrawIndexedIndirect;
        cmd.primitive_type = Primitive;
        cmd.index_type = IndexType;
        cmd.indirect_args_buffer = buffer->buffer();
        cmd.indirect_args_offset = AlignedByteOffsetForArgs + buffer_offset;
        cmd.index_buffer = index_buffer;
        cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
      });
    }
  }

  void
  STDMETHODCALLTYPE
  DrawInstancedIndirect(ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs) override {
    std::lock_guard<mutex_t> lock(mutex);

    WMTPrimitiveType Primitive;
    uint32_t ControlPointCount;
    if(!to_metal_primitive_type(state_.InputAssembler.Topology, Primitive, ControlPointCount))
      return;
    DrawCallStatus status = PreDraw<false>();
    if (status == DrawCallStatus::Invalid)
      return;
    if (status == DrawCallStatus::Geometry) {
      return GeometryDrawIndirect(pBufferForArgs, AlignedByteOffsetForArgs);
    }
    if (status == DrawCallStatus::Tessellation) {
      return TessellationDrawIndirect(ControlPointCount, pBufferForArgs, AlignedByteOffsetForArgs);
    }
    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([Primitive, ArgBuffer = bindable->buffer(), AlignedByteOffsetForArgs](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access<PipelineStage::Vertex>(
            ArgBuffer, AlignedByteOffsetForArgs, sizeof(DXMT_DRAW_ARGUMENTS), ResourceAccess::Read
        );
        enc.bumpVisibilityResultOffset();
        enc.resolveRenderPassBarrier();
        // Skip the draw when the pipeline failed to compile: the encoder would
        // otherwise execute it under the previously bound PSO.
        if (enc.renderPipelineInvalid())
          return;
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_draw_indirect>();
        cmd.type = WMTRenderCommandDrawIndirect;
        cmd.primitive_type = Primitive;
        cmd.indirect_args_buffer = buffer->buffer();
        cmd.indirect_args_offset = AlignedByteOffsetForArgs + buffer_offset;
      });
    }
  }

  void
  GeometryDrawIndirect(
    ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs
  ) {
    auto max_object_threadgroups = max_object_threadgroups_;
    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([=, topo = state_.InputAssembler.Topology, ArgBuffer = bindable->buffer()](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access<PipelineStage::Vertex>(
            ArgBuffer, AlignedByteOffsetForArgs, sizeof(DXMT_DRAW_ARGUMENTS), ResourceAccess::Read
        );
        auto dispatch_arg = enc.allocateTempBuffer1(sizeof(DXMT_DISPATCH_ARGUMENTS), 4);

        auto [vertex_per_warp, vertex_increment_per_wrap] = get_gs_vertex_count(topo);
  
        enc.bumpVisibilityResultOffset();
        enc.encodeGSDispatchArgumentsMarshal(
          buffer->buffer(), buffer->gpuAddress() + buffer_offset, AlignedByteOffsetForArgs, vertex_increment_per_wrap,
          dispatch_arg.gpu_buffer, dispatch_arg.gpu_address, dispatch_arg.offset, max_object_threadgroups
        );
        enc.resolveRenderPassBarrier();
        // Skip the draw when the pipeline failed to compile: the encoder would
        // otherwise execute it under the previously bound PSO.
        if (enc.renderPipelineInvalid())
          return;
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_geometry_draw_indirect>();
        cmd.type = WMTRenderCommandDXMTGeometryDrawIndirect;
        cmd.dispatch_args_buffer = dispatch_arg.gpu_buffer;
        cmd.dispatch_args_offset = dispatch_arg.offset;
        cmd.vertex_per_warp = vertex_per_warp;
        cmd.indirect_args_buffer = buffer->buffer();
        cmd.indirect_args_offset = buffer_offset + AlignedByteOffsetForArgs;
        cmd.imm_draw_arguments = enc.getFinalArgumentBuffer();
      });
    }
  }

  void
  GeometryDrawIndexedIndirect(
    ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs
  ) {
    auto IndexBufferOffset = state_.InputAssembler.IndexBufferOffset;
    auto max_object_threadgroups = max_object_threadgroups_;

    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([=, topo = state_.InputAssembler.Topology, ArgBuffer = bindable->buffer()](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access<PipelineStage::Vertex>(
            ArgBuffer, AlignedByteOffsetForArgs, sizeof(DXMT_DRAW_INDEXED_ARGUMENTS), ResourceAccess::Read
        );
        auto dispatch_arg = enc.allocateTempBuffer1(sizeof(DXMT_DISPATCH_ARGUMENTS), 4);

        auto [vertex_per_warp, vertex_increment_per_wrap] = get_gs_vertex_count(topo);
        auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
  
        enc.bumpVisibilityResultOffset();
        enc.encodeGSDispatchArgumentsMarshal(
          buffer->buffer(), buffer->gpuAddress() + buffer_offset, AlignedByteOffsetForArgs, vertex_increment_per_wrap,
          dispatch_arg.gpu_buffer, dispatch_arg.gpu_address, dispatch_arg.offset, max_object_threadgroups
        );
        enc.resolveRenderPassBarrier();
        // Skip the draw when the pipeline failed to compile: the encoder would
        // otherwise execute it under the previously bound PSO.
        if (enc.renderPipelineInvalid())
          return;
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_geometry_draw_indexed_indirect>();
        cmd.type = WMTRenderCommandDXMTGeometryDrawIndexedIndirect;
        cmd.dispatch_args_buffer = dispatch_arg.gpu_buffer;
        cmd.dispatch_args_offset = dispatch_arg.offset;
        cmd.vertex_per_warp = vertex_per_warp;
        cmd.indirect_args_buffer = buffer->buffer();
        cmd.indirect_args_offset = AlignedByteOffsetForArgs + buffer_offset;
        cmd.index_buffer = index_buffer;
        cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
        cmd.imm_draw_arguments = enc.getFinalArgumentBuffer();
      });
    }
  }

  void
  TessellationDrawIndirect(
    UINT NumControlPoint, ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs
  ) {
    auto max_object_threadgroups = max_object_threadgroups_;
    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([=, ArgBuffer = bindable->buffer()](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access<PipelineStage::Vertex>(
            ArgBuffer, AlignedByteOffsetForArgs, sizeof(DXMT_DRAW_ARGUMENTS), ResourceAccess::Read
        );
        auto dispatch_arg = enc.allocateTempBuffer1(sizeof(DXMT_DISPATCH_ARGUMENTS), 4);

        auto PatchPerGroup = 32 / enc.tess_threads_per_patch;
        auto ThreadsPerPatch = enc.tess_threads_per_patch;
  
        enc.bumpVisibilityResultOffset();
        enc.encodeTSDispatchArgumentsMarshal(
            buffer->buffer(), buffer->gpuAddress() + buffer_offset,
            AlignedByteOffsetForArgs, NumControlPoint, PatchPerGroup,
            dispatch_arg.gpu_buffer, dispatch_arg.gpu_address,
            dispatch_arg.offset, max_object_threadgroups);
        enc.resolveRenderPassBarrier();
        // Skip the draw when the pipeline failed to compile: the encoder would
        // otherwise execute it under the previously bound PSO.
        if (enc.renderPipelineInvalid())
          return;
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_tessellation_mesh_draw_indirect>();
        cmd.type = WMTRenderCommandDXMTTessellationMeshDrawIndirect;
        cmd.dispatch_args_buffer = dispatch_arg.gpu_buffer;
        cmd.dispatch_args_offset = dispatch_arg.offset;
        cmd.patch_per_group = PatchPerGroup;
        cmd.threads_per_patch = ThreadsPerPatch;
        cmd.indirect_args_buffer = buffer->buffer();
        cmd.indirect_args_offset = buffer_offset + AlignedByteOffsetForArgs;
        cmd.imm_draw_arguments = enc.getFinalArgumentBuffer();
      });
    }
  }

  void
  TessellationDrawIndexedIndirect(
    UINT NumControlPoint, ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs
  ) {
    auto IndexBufferOffset = state_.InputAssembler.IndexBufferOffset;
    auto max_object_threadgroups = max_object_threadgroups_;

    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([=, ArgBuffer = bindable->buffer()](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access<PipelineStage::Vertex>(
            ArgBuffer, AlignedByteOffsetForArgs, sizeof(DXMT_DRAW_INDEXED_ARGUMENTS), ResourceAccess::Read
        );
        auto dispatch_arg = enc.allocateTempBuffer1(sizeof(DXMT_DISPATCH_ARGUMENTS), 4);

        auto PatchPerGroup = 32 / enc.tess_threads_per_patch;
        auto ThreadsPerPatch = enc.tess_threads_per_patch;
        auto [index_buffer, index_sub_offset] = enc.currentIndexBuffer();
  
        enc.bumpVisibilityResultOffset();
        enc.encodeTSDispatchArgumentsMarshal(
            buffer->buffer(), buffer->gpuAddress() + buffer_offset,
            AlignedByteOffsetForArgs, NumControlPoint, PatchPerGroup,
            dispatch_arg.gpu_buffer, dispatch_arg.gpu_address,
            dispatch_arg.offset, max_object_threadgroups);
        enc.resolveRenderPassBarrier();
        // Skip the draw when the pipeline failed to compile: the encoder would
        // otherwise execute it under the previously bound PSO.
        if (enc.renderPipelineInvalid())
          return;
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_dxmt_tessellation_mesh_draw_indexed_indirect>();
        cmd.type = WMTRenderCommandDXMTTessellationMeshDrawIndexedIndirect;
        cmd.dispatch_args_buffer = dispatch_arg.gpu_buffer;
        cmd.dispatch_args_offset = dispatch_arg.offset;
        cmd.patch_per_group = PatchPerGroup;
        cmd.threads_per_patch = ThreadsPerPatch;
        cmd.indirect_args_buffer = buffer->buffer();
        cmd.indirect_args_offset = AlignedByteOffsetForArgs + buffer_offset;
        cmd.index_buffer = index_buffer;
        cmd.index_buffer_offset = IndexBufferOffset + index_sub_offset;
        cmd.imm_draw_arguments = enc.getFinalArgumentBuffer();
      });
    }
  }

  void
  STDMETHODCALLTYPE
  DrawAuto() override {
    std::lock_guard<mutex_t> lock(mutex);

    EmitST([](ArgumentEncodingContext &enc) { enc.setCompatibilityFlag(FeatureCompatibility::UnsupportedDrawAuto); });
  }

  void
  STDMETHODCALLTYPE
  Dispatch(UINT ThreadGroupCountX, UINT ThreadGroupCountY, UINT ThreadGroupCountZ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!PreDispatch())
      return;
    EmitOP([ThreadGroupCountX, ThreadGroupCountY, ThreadGroupCountZ](ArgumentEncodingContext &enc) {
      enc.resolveComputePassBarrier();
      auto &cmd = enc.encodeComputeCommand<wmtcmd_compute_dispatch>();
      cmd.type = WMTComputeCommandDispatch;
      cmd.size = {ThreadGroupCountX, ThreadGroupCountY, ThreadGroupCountZ};
    });
  }

  void
  STDMETHODCALLTYPE
  DispatchIndirect(ID3D11Buffer *pBufferForArgs, UINT AlignedByteOffsetForArgs) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!PreDispatch())
      return;
    if (auto bindable = GetResourceCommon(pBufferForArgs)) {
      EmitOP([AlignedByteOffsetForArgs, ArgBuffer = bindable->buffer()](ArgumentEncodingContext &enc) {
        auto [buffer, buffer_offset] = enc.access(ArgBuffer, AlignedByteOffsetForArgs, 12, ResourceAccess::Read);
        enc.resolveComputePassBarrier();
        auto &cmd = enc.encodeComputeCommand<wmtcmd_compute_dispatch_indirect>();
        cmd.type = WMTComputeCommandDispatchIndirect;
        cmd.indirect_args_buffer = buffer->buffer();;
        cmd.indirect_args_offset = AlignedByteOffsetForArgs + buffer_offset;
      });
    }
  }
#pragma endregion

#pragma region State API

  void
  STDMETHODCALLTYPE
  GetPredication(ID3D11Predicate **ppPredicate, BOOL *pPredicateValue) override {
    std::lock_guard<mutex_t> lock(mutex);


    if (ppPredicate) {
      *ppPredicate = state_.predicate.ref();
    }
    if (pPredicateValue) {
      *pPredicateValue = state_.predicate_value;
    }

  }

  void
  STDMETHODCALLTYPE
  SetPredication(ID3D11Predicate *pPredicate, BOOL PredicateValue) override {
    std::lock_guard<mutex_t> lock(mutex);


    state_.predicate = pPredicate;
    state_.predicate_value = PredicateValue;

    if (pPredicate)
      EmitST([](ArgumentEncodingContext &enc) { enc.setCompatibilityFlag(FeatureCompatibility::UnsupportedPredication); });
  }

  //-----------------------------------------------------------------------------
  // State Machine
  //-----------------------------------------------------------------------------

  void
  STDMETHODCALLTYPE
  SwapDeviceContextState(ID3DDeviceContextState *pState, ID3DDeviceContextState **ppPreviousState) override {
    UNIMPLEMENTED("SwapDeviceContextState");
  }

  void
  STDMETHODCALLTYPE
  ClearState() override {
    std::lock_guard<mutex_t> lock(mutex);

    ResetEncodingContextState();
    ResetD3D11ContextState();
  }

#pragma region InputAssembler

  void
  STDMETHODCALLTYPE
  IASetInputLayout(ID3D11InputLayout *pInputLayout) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (auto expected = com_cast<IMTLD3D11InputLayout>(pInputLayout)) {
      state_.InputAssembler.InputLayout = std::move(expected);
    } else {
      state_.InputAssembler.InputLayout = nullptr;
    }
    InvalidateRenderPipeline();
  }
  void
  STDMETHODCALLTYPE
  IAGetInputLayout(ID3D11InputLayout **ppInputLayout) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (ppInputLayout) {
      if (state_.InputAssembler.InputLayout) {
        state_.InputAssembler.InputLayout->QueryInterface(IID_PPV_ARGS(ppInputLayout));
      } else {
        *ppInputLayout = nullptr;
      }
    }
  }

  void
  STDMETHODCALLTYPE
  IASetVertexBuffers(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppVertexBuffers, const UINT *pStrides, const UINT *pOffsets
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    SetVertexBuffers(StartSlot, NumBuffers, ppVertexBuffers, pStrides, pOffsets);
  }

  void
  STDMETHODCALLTYPE
  IAGetVertexBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppVertexBuffers, UINT *pStrides, UINT *pOffsets)
      override {
    std::lock_guard<mutex_t> lock(mutex);

    GetVertexBuffers(StartSlot, NumBuffers, ppVertexBuffers, pStrides, pOffsets);
  }

  void
  STDMETHODCALLTYPE
  IASetIndexBuffer(ID3D11Buffer *pIndexBuffer, DXGI_FORMAT Format, UINT Offset) override {
    std::lock_guard<mutex_t> lock(mutex);

    auto pBuffer = GetResourceCommon(pIndexBuffer);
    if (pBuffer && (pBuffer->bindFlags() & D3D11_BIND_INDEX_BUFFER) && ValidateIAHazard(pBuffer)) {
      state_.InputAssembler.IndexBuffer = pBuffer;
      EmitST([buffer = state_.InputAssembler.IndexBuffer->buffer()](ArgumentEncodingContext &enc) mutable {
        enc.bindIndexBuffer(forward_rc(buffer));
      });
    } else {
      state_.InputAssembler.IndexBuffer = nullptr;
      EmitST([](ArgumentEncodingContext &enc) { enc.bindIndexBuffer({}); });
    }
    state_.InputAssembler.IndexBufferFormat = Format;
    state_.InputAssembler.IndexBufferOffset = Offset;
  }
  void
  STDMETHODCALLTYPE
  IAGetIndexBuffer(ID3D11Buffer **pIndexBuffer, DXGI_FORMAT *Format, UINT *Offset) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (pIndexBuffer) {
      if (state_.InputAssembler.IndexBuffer) {
        state_.InputAssembler.IndexBuffer->QueryInterface(IID_PPV_ARGS(pIndexBuffer));
      } else {
        *pIndexBuffer = nullptr;
      }
    }
    if (Format != NULL)
      *Format = state_.InputAssembler.IndexBufferFormat;
    if (Offset != NULL)
      *Offset = state_.InputAssembler.IndexBufferOffset;
  }
  void
  STDMETHODCALLTYPE
  IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY Topology) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (state_.InputAssembler.Topology != Topology) {
      state_.InputAssembler.Topology = Topology;
      InvalidateRenderPipeline();
    }
  }
  void
  STDMETHODCALLTYPE
  IAGetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY *pTopology) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (pTopology) {
      *pTopology = state_.InputAssembler.Topology;
    }
  }
#pragma endregion

#pragma region VertexShader

  void
  STDMETHODCALLTYPE
  VSSetShader(ID3D11VertexShader *pVertexShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances)
      override {
    SetShader<PipelineStage::Vertex, ID3D11VertexShader>(pVertexShader, ppClassInstances, NumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  VSGetShader(ID3D11VertexShader **ppVertexShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances)
      override {
    GetShader<PipelineStage::Vertex, ID3D11VertexShader>(ppVertexShader, ppClassInstances, pNumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  VSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override {
    SetShaderResource<PipelineStage::Vertex>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  VSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override {
    GetShaderResource<PipelineStage::Vertex>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  VSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override {
    SetSamplers<PipelineStage::Vertex>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  VSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override {
    GetSamplers<PipelineStage::Vertex>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  VSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override {
    VSSetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  VSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override {
    VSGetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  VSSetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) override {
    SetConstantBuffer<PipelineStage::Vertex>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  VSGetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) override {
    GetConstantBuffer<PipelineStage::Vertex>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

#pragma endregion

#pragma region PixelShader

  void
  STDMETHODCALLTYPE
  PSSetShader(ID3D11PixelShader *pPixelShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances)
      override {
    SetShader<PipelineStage::Pixel, ID3D11PixelShader>(pPixelShader, ppClassInstances, NumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  PSGetShader(ID3D11PixelShader **ppPixelShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances)
      override {
    GetShader<PipelineStage::Pixel, ID3D11PixelShader>(ppPixelShader, ppClassInstances, pNumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  PSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override {
    SetShaderResource<PipelineStage::Pixel>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  PSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override {
    GetShaderResource<PipelineStage::Pixel>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  PSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override {
    SetSamplers<PipelineStage::Pixel>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  PSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override {

    GetSamplers<PipelineStage::Pixel>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  PSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override {
    PSSetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, 0, 0);
  }

  void
  STDMETHODCALLTYPE
  PSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override {
    PSGetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, 0, 0);
  }

  void
  STDMETHODCALLTYPE
  PSSetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) override {
    SetConstantBuffer<PipelineStage::Pixel>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  PSGetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) override {
    GetConstantBuffer<PipelineStage::Pixel>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

#pragma endregion

#pragma region GeometryShader

  void
  STDMETHODCALLTYPE
  GSSetShader(ID3D11GeometryShader *pShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances)
      override {
    SetShader<PipelineStage::Geometry>(pShader, ppClassInstances, NumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  GSGetShader(ID3D11GeometryShader **ppGeometryShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances)
      override {
    GetShader<PipelineStage::Geometry>(ppGeometryShader, ppClassInstances, pNumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  GSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override {
    GSSetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  GSSetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) override {
    SetConstantBuffer<PipelineStage::Geometry>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  GSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override {
    GSGetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  GSGetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) override {
    GetConstantBuffer<PipelineStage::Geometry>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  GSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override {
    SetShaderResource<PipelineStage::Geometry>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  GSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override {
    GetShaderResource<PipelineStage::Geometry>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  GSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override {
    SetSamplers<PipelineStage::Geometry>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  GSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override {
    GetSamplers<PipelineStage::Geometry>(StartSlot, NumSamplers, ppSamplers);
  }

  bool
  ValidateMultiSOTargets(UINT NumBuffers, ID3D11Buffer *const *ppSOTargets) {
    for (unsigned i = 0; i < NumBuffers; i++) {
      if (auto buffer = ppSOTargets[i]) {
        for (unsigned j = 0; j < i; j++) {
          if (buffer == ppSOTargets[j])
            return false;
        }
      }
    }
    return true;
  }

  template <typename TView>
  void
  SOResolveSRVHazard(TView *pOutputView) {
    // well, they do the same thing
    OMResolveSRVHazard<TView>(pOutputView);
  }

  void
  STDMETHODCALLTYPE
  SOSetTargets(UINT NumBuffers, ID3D11Buffer *const *ppSOTargets, const UINT *pOffsets) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!ValidateMultiSOTargets(NumBuffers, ppSOTargets))
      return;

    for (unsigned slot = 0; slot < D3D11_SO_BUFFER_SLOT_COUNT; slot++) {
      auto pBuffer = slot < NumBuffers ? GetResourceCommon(ppSOTargets[slot]) : nullptr;
      if (pBuffer && (pBuffer->bindFlags() & D3D11_BIND_STREAM_OUTPUT)) {
        bool replaced = false;
        auto &entry = state_.StreamOutput.Targets.bind(slot, {pBuffer}, replaced);
        if (!replaced) {
          auto offset = pOffsets ? pOffsets[slot] : 0;
          if (offset != entry.Offset) {
            state_.StreamOutput.Targets.set_dirty(slot);
            entry.Offset = offset;
            EmitST([=, buffer = pBuffer->buffer()](ArgumentEncodingContext &enc) mutable {
              enc.bindStreamOutputBufferOffset(slot, offset);
            });
          }
          continue;
        }
        entry.Buffer = pBuffer;
        entry.Offset = pOffsets ? pOffsets[slot] : 0;
        SOResolveSRVHazard(pBuffer);
        ResolveIAHazard(pBuffer);
        /**
         * We should also unbind output of hazard, but
         * - `ValidateMultiSOTargets` checks all SO hazard-free
         * - UAV resource cannot be SO at the same time
         * - DSV can't even be a buffer
         * - RTV is questionable: we don't support buffer-backed RTV at the moment
         */
        EmitST([=, buffer = pBuffer->buffer()](ArgumentEncodingContext &enc) mutable {
          enc.bindStreamOutputBuffer(slot, entry.Offset, forward_rc(buffer), {});
        });
      } else {
        state_.StreamOutput.Targets.unbind(slot);
        EmitST([=](ArgumentEncodingContext &enc) mutable {
          enc.bindStreamOutputBuffer(slot, 0, {}, {});
        });
      }
    }
  }

  void
  STDMETHODCALLTYPE
  SOGetTargets(UINT NumBuffers, ID3D11Buffer **ppSOTargets) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!ppSOTargets)
      return;
    for (unsigned i = 0; i < std::min<uint32_t>(D3D11_SO_BUFFER_SLOT_COUNT, NumBuffers); i++) {
      if (state_.StreamOutput.Targets.test_bound(i)) {
        state_.StreamOutput.Targets[i].Buffer->QueryInterface(IID_PPV_ARGS(&ppSOTargets[i]));
      } else {
        ppSOTargets[i] = nullptr;
      }
    }
  }

  void SOGetTargetsWithOffsets(UINT NumBuffers, REFIID riid, void **ppSOTargets,
                               UINT *pOffsets) override {
    std::lock_guard<mutex_t> lock(mutex);

    for (unsigned i = 0; i < std::min<uint32_t>(D3D11_SO_BUFFER_SLOT_COUNT, NumBuffers); i++) {
      if (state_.StreamOutput.Targets.test_bound(i)) {
        if (ppSOTargets)
          state_.StreamOutput.Targets[i].Buffer->QueryInterface(riid, &ppSOTargets[i]);
        if (pOffsets)
          pOffsets[i] = state_.StreamOutput.Targets[i].Offset;
      } else {
        if (ppSOTargets)
          ppSOTargets[i] = nullptr;
        if (pOffsets)
          pOffsets[i] = 0;
      }
    }
  }

#pragma endregion

#pragma region HullShader

  void
  STDMETHODCALLTYPE
  HSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override {
    GetShaderResource<PipelineStage::Hull>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  HSGetShader(ID3D11HullShader **ppHullShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances)
      override {
    GetShader<PipelineStage::Hull>(ppHullShader, ppClassInstances, pNumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  HSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override {
    GetSamplers<PipelineStage::Hull>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  HSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override {
    HSGetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  HSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override {
    SetShaderResource<PipelineStage::Hull>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  HSSetShader(ID3D11HullShader *pHullShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances)
      override {
    SetShader<PipelineStage::Hull>(pHullShader, ppClassInstances, NumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  HSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override {
    SetSamplers<PipelineStage::Hull>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  HSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override {
    HSSetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  HSSetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) override {
    SetConstantBuffer<PipelineStage::Hull>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  HSGetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) override {
    GetConstantBuffer<PipelineStage::Hull>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

#pragma endregion

#pragma region DomainShader

  void
  STDMETHODCALLTYPE
  DSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override {
    SetShaderResource<PipelineStage::Domain>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  DSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override {
    GetShaderResource<PipelineStage::Domain>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  DSSetShader(ID3D11DomainShader *pDomainShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances)
      override {
    SetShader<PipelineStage::Domain, ID3D11DomainShader>(pDomainShader, ppClassInstances, NumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  DSGetShader(ID3D11DomainShader **ppDomainShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances)
      override {
    GetShader<PipelineStage::Domain, ID3D11DomainShader>(ppDomainShader, ppClassInstances, pNumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  DSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override {
    GetSamplers<PipelineStage::Domain>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  DSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override {
    SetSamplers<PipelineStage::Domain>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  DSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override {
    return DSSetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  DSSetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) override {
    SetConstantBuffer<PipelineStage::Domain>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  DSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override {
    UINT *pFirstConstant = 0, *pNumConstants = 0;
    return DSGetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  DSGetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) override {
    GetConstantBuffer<PipelineStage::Domain>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

#pragma endregion

#pragma region ComputeShader

  void
  STDMETHODCALLTYPE
  CSGetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) override {
    GetShaderResource<PipelineStage::Compute>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  CSSetShaderResources(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) override {
    SetShaderResource<PipelineStage::Compute>(StartSlot, NumViews, ppShaderResourceViews);
  }

  void
  STDMETHODCALLTYPE
  CSSetUnorderedAccessViews(
      UINT StartSlot, UINT NumUAVs, ID3D11UnorderedAccessView *const *ppUnorderedAccessViews,
      const UINT *pUAVInitialCounts
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (StartSlot + NumUAVs > D3D11_1_UAV_SLOT_COUNT)
      return;
    if (!ValidateMultiOutput(0, nullptr, NumUAVs, ppUnorderedAccessViews))
      return;

    auto &UAVs = state_.ComputeStageUAV.UAVs;

    for (const auto &[Slot, Bound] : UAVs) {
      if (Slot >= StartSlot && Slot < (StartSlot + NumUAVs))
        continue;
      for (uint32_t i = 0; i < NumUAVs; i++) {
        auto pUAV = static_cast<D3D11UnorderedAccessView *>(ppUnorderedAccessViews[i]);
        if (CheckOverlap(Bound.View.ptr(), pUAV) && UAVs.unbind(Slot)) {
          EmitST([=](ArgumentEncodingContext &enc) {
            enc.bindOutputBuffer<PipelineStage::Compute>(Slot, {}, 0, {}, {});
          });
        }
      }
    }

    for (unsigned Slot = StartSlot; Slot < StartSlot + NumUAVs; Slot++) {
      auto pUAV = static_cast<D3D11UnorderedAccessView *>(ppUnorderedAccessViews[Slot - StartSlot]);
      auto InitialCount = pUAVInitialCounts ? pUAVInitialCounts[Slot - StartSlot] : ~0u;
      if (pUAV) {
        bool replaced = false;
        auto &entry = UAVs.bind(Slot, {pUAV}, replaced);
        if (InitialCount != ~0u) {
          UpdateUAVCounter(pUAV, InitialCount);
        }
        if (!replaced)
          continue;
        entry.View = pUAV;
        if (auto buffer = pUAV->buffer()) {
          EmitST([=, buffer = std::move(buffer), viewId = pUAV->viewId(), counter = pUAV->counter(),
                  slice = pUAV->bufferSlice()](ArgumentEncodingContext &enc) mutable {
            enc.bindOutputBuffer<PipelineStage::Compute>(Slot, forward_rc(buffer), viewId, forward_rc(counter), slice);
          });
        } else {
          EmitST([=, texture = pUAV->texture(), viewId = pUAV->viewId()](ArgumentEncodingContext &enc) mutable {
            enc.bindOutputTexture<PipelineStage::Compute>(Slot, forward_rc(texture), viewId);
          });
        }
        ResolveSRVHazard<PipelineStage::Compute>(pUAV);
      } else {
        if (UAVs.unbind(Slot)) {
          EmitST([=](ArgumentEncodingContext &enc) {
            enc.bindOutputBuffer<PipelineStage::Compute>(Slot, {}, 0, {}, {});
          });
        }
      }
    }
  }

  void
  STDMETHODCALLTYPE
  CSGetUnorderedAccessViews(UINT StartSlot, UINT NumUAVs, ID3D11UnorderedAccessView **ppUnorderedAccessViews) override {
    std::lock_guard<mutex_t> lock(mutex);

    for (auto i = 0u; i < NumUAVs; i++) {
      if (state_.ComputeStageUAV.UAVs.test_bound(StartSlot + i)) {
        state_.ComputeStageUAV.UAVs[StartSlot + i].View->QueryInterface(
            IID_PPV_ARGS(&ppUnorderedAccessViews[i])
        );
      } else {
        ppUnorderedAccessViews[i] = nullptr;
      }
    }
  }

  void
  STDMETHODCALLTYPE
  CSSetShader(ID3D11ComputeShader *pComputeShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances)
      override {
    SetShader<PipelineStage::Compute>(pComputeShader, ppClassInstances, NumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  CSGetShader(ID3D11ComputeShader **ppComputeShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances)
      override {
    GetShader<PipelineStage::Compute>(ppComputeShader, ppClassInstances, pNumClassInstances);
  }

  void
  STDMETHODCALLTYPE
  CSSetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) override {
    SetSamplers<PipelineStage::Compute>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  CSGetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) override {
    GetSamplers<PipelineStage::Compute>(StartSlot, NumSamplers, ppSamplers);
  }

  void
  STDMETHODCALLTYPE
  CSSetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers) override {
    CSSetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  CSGetConstantBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers) override {
    CSGetConstantBuffers1(StartSlot, NumBuffers, ppConstantBuffers, NULL, NULL);
  }

  void
  STDMETHODCALLTYPE
  CSSetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) override {
    SetConstantBuffer<PipelineStage::Compute>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

  void
  STDMETHODCALLTYPE
  CSGetConstantBuffers1(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) override {
    GetConstantBuffer<PipelineStage::Compute>(StartSlot, NumBuffers, ppConstantBuffers, pFirstConstant, pNumConstants);
  }

#pragma endregion

#pragma region OutputMerger

  void
  STDMETHODCALLTYPE
  OMSetRenderTargets(
      UINT NumViews, ID3D11RenderTargetView *const *ppRenderTargetViews, ID3D11DepthStencilView *pDepthStencilView
  ) override {
    OMSetRenderTargetsAndUnorderedAccessViews(
        NumViews, ppRenderTargetViews, pDepthStencilView, NumViews, 0, NULL, NULL
    );
  }

  void
  STDMETHODCALLTYPE
  OMGetRenderTargets(
      UINT NumViews, ID3D11RenderTargetView **ppRenderTargetViews, ID3D11DepthStencilView **ppDepthStencilView
  ) override {
    OMGetRenderTargetsAndUnorderedAccessViews(NumViews, ppRenderTargetViews, ppDepthStencilView, 0, 0, NULL);
  }

  bool
  ValidateSetRenderTargets(
      UINT NumRTVs, ID3D11RenderTargetView *const *ppRenderTargetViews, ID3D11DepthStencilView *pDepthStencilView
  ) {
    const MTL_RENDER_PASS_ATTACHMENT_DESC *ref = nullptr;

    auto dsv = static_cast<D3D11DepthStencilView *>(pDepthStencilView);
    UINT render_target_array_length = 0, sample_count = 1, width = 0, height = 0;

    if (dsv) {
      ref = &dsv->description();
      render_target_array_length = ref->RenderTargetArrayLength;
      sample_count = ref->SampleCount;
      width = ref->Width;
      height = ref->Height;
    }

    for (unsigned i = 0; i < NumRTVs; i++) {
      auto rtv = static_cast<D3D11RenderTargetView *>(ppRenderTargetViews[i]);
      if (rtv) {
        // TODO: render target type should be checked as well
        if (ref) {
          auto &props = rtv->description();
          if (props.SampleCount != sample_count)
            return false;
          if (props.RenderTargetArrayLength != render_target_array_length) {
            // array length can be different only if either is 0 or 1
            if (std::max(props.RenderTargetArrayLength, render_target_array_length) != 1)
              return false;
          }
          // TODO: check all RTVs have the same size
          if (width < props.Width || height < props.Height)
            return false;
          // render_target_array_length will be 1 only if all render targets are array
          render_target_array_length = std::min(render_target_array_length, props.RenderTargetArrayLength);
          width = std::min(width, props.Width);
          height = std::min(height, props.Height);
        } else {
          ref = &rtv->description();
          render_target_array_length = ref->RenderTargetArrayLength;
          sample_count = ref->SampleCount;
          width = ref->Width;
          height = ref->Height;
        }
      }
    }

    state_.OutputMerger.SampleCount = sample_count;
    state_.OutputMerger.ArrayLength = render_target_array_length;
    state_.OutputMerger.RenderTargetWidth = width;
    state_.OutputMerger.RenderTargetHeight = height;

    return true;
  };

  bool
  ValidateMultiOutput(
      UINT NumRTVs, ID3D11RenderTargetView *const *ppRTVs, UINT NumUAVs, ID3D11UnorderedAccessView *const *ppUAVs
  ) {
    if (NumRTVs == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL)
      NumRTVs = 0;
    if (NumUAVs == D3D11_KEEP_UNORDERED_ACCESS_VIEWS)
      NumUAVs = 0;

    for (unsigned i = 0; i < NumRTVs; i++) {
      if (auto pRTV = static_cast<D3D11RenderTargetView *>(ppRTVs[i])) {
        for (unsigned j = 0; j < i; j++) {
          if (CheckOverlap(pRTV, static_cast<D3D11RenderTargetView *>(ppRTVs[j])))
            return false;
        }
        if (pRTV->bindFlags() & D3D11_BIND_UNORDERED_ACCESS) {
          for (uint32_t j = 0; j < NumUAVs; j++) {
            if (CheckOverlap(pRTV, static_cast<D3D11UnorderedAccessView *>(ppUAVs[j])))
              return false;
          }
        }
      }
    }

    for (unsigned i = 0; i < NumUAVs; i++) {
      if (auto pUAV = static_cast<D3D11UnorderedAccessView *>(ppUAVs[i])) {
        for (uint32_t j = 0; j < i; j++) {
          if (CheckOverlap(pUAV, static_cast<D3D11UnorderedAccessView *>(ppUAVs[j])))
            return false;
        }
      }
    }

    return true;
  }

  /**
  Resolve hazards when OM UAV is updated while RTV is kept
  Unbound RTV if a subresource conflict
  No DSV check as DSV^UAV = 1
  */
  bool
  OMResolveRTVHazard(D3D11UnorderedAccessView *pUAV) {
    if (!pUAV || (pUAV->bindFlags() & D3D11_BIND_RENDER_TARGET) == 0)
      return false;

    bool hazard = false;

    for (unsigned slot = 0; slot < state_.OutputMerger.NumRTVs; slot++) {
      if (CheckOverlap(state_.OutputMerger.RTVs[slot].ptr(), pUAV)) {
        state_.OutputMerger.RTVs[slot] = nullptr;
        hazard = true;
      }
    }

    return hazard;
  }

  template <PipelineStage Stage, typename TViewOrBuffer>
  bool
  ResolveSRVHazard(TViewOrBuffer *pViewOrBuffer) {
    if (!pViewOrBuffer || (pViewOrBuffer->bindFlags() & D3D11_BIND_SHADER_RESOURCE) == 0)
      return false;

    bool hazard = false;

    auto &SRVs = state_.ShaderStages[Stage].SRVs;

    for (auto it = SRVs.hazard_begin(); it != SRVs.hazard_end(); it++) {
      const auto & [Slot, Bound] = *it;
      if (CheckOverlap(Bound.SRV.ptr(), pViewOrBuffer)) {
        if (SRVs.unbind(Slot)) {
          EmitST([=](ArgumentEncodingContext& enc) {
            enc.bindBuffer<Stage>(Slot, {}, 0, {});
          });
        }
        hazard = true;
      }
    }

    return hazard;
  }

  template <typename TViewOrBuffer>
  bool
  ResolveIAHazard(TViewOrBuffer *pViewOrBuffer) {
    if (!pViewOrBuffer)
      return false;

    bool hazard = false;

    if (pViewOrBuffer->bindFlags() & D3D11_BIND_INDEX_BUFFER) {
      if (CheckOverlap(state_.InputAssembler.IndexBuffer.ptr(), pViewOrBuffer)) {
        state_.InputAssembler.IndexBuffer = nullptr;
        state_.InputAssembler.IndexBufferFormat = DXGI_FORMAT_UNKNOWN;
        state_.InputAssembler.IndexBufferOffset = 0;
        EmitST([](ArgumentEncodingContext &enc) { enc.bindIndexBuffer({}); });
        hazard = true;
      }
    }

    if (pViewOrBuffer->bindFlags() & D3D11_BIND_VERTEX_BUFFER) {
      for (auto it = state_.InputAssembler.VertexBuffers.hazard_begin();
           it != state_.InputAssembler.VertexBuffers.hazard_end(); it++) {
        const auto &[Slot, Bound] = *it;
        if (CheckOverlap(Bound.Buffer.ptr(), pViewOrBuffer)) {
          if (state_.InputAssembler.VertexBuffers.unbind(Slot)) {
            EmitST([=](ArgumentEncodingContext &enc) { enc.bindVertexBuffer(Slot, 0, 0, {}); });
          }
          hazard = true;
        }
      }
    }

    return hazard;
  }

  template <typename TView>
  void
  OMResolveSRVHazard(TView *pOutputView) {
    // FIXME: should compute stage be resolved?
    ResolveSRVHazard<PipelineStage::Vertex>(pOutputView);
    ResolveSRVHazard<PipelineStage::Domain>(pOutputView);
    ResolveSRVHazard<PipelineStage::Hull>(pOutputView);
    ResolveSRVHazard<PipelineStage::Geometry>(pOutputView);
    ResolveSRVHazard<PipelineStage::Pixel>(pOutputView);
  }

  void
  STDMETHODCALLTYPE
  OMSetRenderTargetsAndUnorderedAccessViews(
      UINT NumRTVs, ID3D11RenderTargetView *const *ppRenderTargetViews, ID3D11DepthStencilView *pDepthStencilView,
      UINT UAVStartSlot, UINT NumUAVs, ID3D11UnorderedAccessView *const *ppUnorderedAccessViews,
      const UINT *pUAVInitialCounts
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (!ValidateMultiOutput(NumRTVs, ppRenderTargetViews, NumUAVs, ppUnorderedAccessViews))
      return;

    bool should_invalidate_pass = false;

    if (NumRTVs != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) {
      if (!ValidateSetRenderTargets(NumRTVs, ppRenderTargetViews, pDepthStencilView)) {
        WARN("OMSetRenderTargets: invalid render targets");
        return;
      }
      auto &BoundRTVs = state_.OutputMerger.RTVs;
      constexpr unsigned RTVSlotCount = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;
      for (unsigned rtv_index = 0; rtv_index < RTVSlotCount; rtv_index++) {
        if (rtv_index < NumRTVs && ppRenderTargetViews[rtv_index]) {
          auto rtv = static_cast<D3D11RenderTargetView *>(ppRenderTargetViews[rtv_index]);
          if (BoundRTVs[rtv_index].ptr() == rtv)
            continue;
          BoundRTVs[rtv_index] = rtv;
          should_invalidate_pass = true;
          OMResolveSRVHazard(rtv);
        } else {
          if (BoundRTVs[rtv_index]) {
            should_invalidate_pass = true;
          }
          BoundRTVs[rtv_index] = nullptr;
        }
      }
      state_.OutputMerger.NumRTVs = NumRTVs;

      if (auto dsv = static_cast<D3D11DepthStencilView *>(pDepthStencilView)) {
        if (state_.OutputMerger.DSV.ptr() != dsv) {
          state_.OutputMerger.DSV = dsv;
          should_invalidate_pass = true;
          OMResolveSRVHazard(dsv);
        }
      } else {
        if (state_.OutputMerger.DSV) {
          should_invalidate_pass = true;
        }
        state_.OutputMerger.DSV = nullptr;
      }
    }

    if (NumUAVs != D3D11_KEEP_UNORDERED_ACCESS_VIEWS) {
      auto MinUAV = NumUAVs ? UAVStartSlot : D3D11_1_UAV_SLOT_COUNT;
      auto MaxUAV = NumUAVs ? UAVStartSlot + NumUAVs : 0u;
      auto OldMinUAV = std::exchange(state_.OutputMerger.MinUAVBinding, MinUAV);
      auto OldMaxUAV = std::exchange(state_.OutputMerger.MaxUAVBinding, MaxUAV);
      auto &UAVs = state_.OutputMerger.UAVs;
      for (unsigned Slot = std::min(MinUAV, OldMinUAV); Slot < std::max(MaxUAV, OldMaxUAV); Slot++) {
        D3D11UnorderedAccessView *pUAV = nullptr;
        UINT InitialCount = ~0u;
        if (Slot >= UAVStartSlot && Slot < UAVStartSlot + NumUAVs) {
          pUAV = static_cast<D3D11UnorderedAccessView *>(ppUnorderedAccessViews[Slot - UAVStartSlot]);
          InitialCount = pUAVInitialCounts ? pUAVInitialCounts[Slot - UAVStartSlot] : ~0u;
        }
        if (pUAV) {
          bool replaced = false;
          auto &entry = UAVs.bind(Slot, {pUAV}, replaced);
          if (InitialCount != ~0u) {
            UpdateUAVCounter(pUAV, InitialCount);
          }
          if (!replaced)
            continue;
          entry.View = pUAV;
          if (auto buffer = pUAV->buffer()) {
            EmitST([=, buffer = std::move(buffer), viewId = pUAV->viewId(), counter = pUAV->counter(),
                    slice = pUAV->bufferSlice()](ArgumentEncodingContext &enc) mutable {
              enc.bindOutputBuffer<PipelineStage::Pixel>(Slot, forward_rc(buffer), viewId, forward_rc(counter), slice);
            });
          } else {
            EmitST([=, texture = pUAV->texture(), viewId = pUAV->viewId()](ArgumentEncodingContext &enc) mutable {
              enc.bindOutputTexture<PipelineStage::Pixel>(Slot, forward_rc(texture), viewId);
            });
          }

          OMResolveSRVHazard(pUAV);
          ResolveIAHazard(pUAV);
        } else {
          if (UAVs.unbind(Slot)) {
            EmitST([=](ArgumentEncodingContext &enc) {
              enc.bindOutputBuffer<PipelineStage::Pixel>(Slot, {}, 0, {}, {});
            });
          }
        }

        // No check on SO as SO^UAV = 1

        if (NumRTVs != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL)
          should_invalidate_pass |= OMResolveRTVHazard(pUAV);
      }
    }

    if (should_invalidate_pass) {
      InvalidateCurrentPass();
    }
  }

  void
  STDMETHODCALLTYPE
  OMGetRenderTargetsAndUnorderedAccessViews(
      UINT NumRTVs, ID3D11RenderTargetView **ppRenderTargetViews, ID3D11DepthStencilView **ppDepthStencilView,
      UINT UAVStartSlot, UINT NumUAVs, ID3D11UnorderedAccessView **ppUnorderedAccessViews
  ) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (ppRenderTargetViews) {
      for (unsigned i = 0; i < NumRTVs; i++) {
        if (i < state_.OutputMerger.NumRTVs && state_.OutputMerger.RTVs[i]) {
          state_.OutputMerger.RTVs[i]->QueryInterface(IID_PPV_ARGS(&ppRenderTargetViews[i]));
        } else {
          ppRenderTargetViews[i] = nullptr;
        }
      }
    }
    if (ppDepthStencilView) {
      if (state_.OutputMerger.DSV) {
        state_.OutputMerger.DSV->QueryInterface(IID_PPV_ARGS(ppDepthStencilView));
      } else {
        *ppDepthStencilView = nullptr;
      }
    }
    if (ppUnorderedAccessViews) {
      for (unsigned i = 0; i < NumUAVs; i++) {
        if (state_.OutputMerger.UAVs.test_bound(i + UAVStartSlot)) {
          state_.OutputMerger.UAVs[i + UAVStartSlot].View->QueryInterface(IID_PPV_ARGS(&ppUnorderedAccessViews[i]));
        } else {
          ppUnorderedAccessViews[i] = nullptr;
        }
      }
    }
  }

  void
  STDMETHODCALLTYPE
  OMSetBlendState(ID3D11BlendState *pBlendState, const FLOAT BlendFactor[4], UINT SampleMask) override {
    std::lock_guard<mutex_t> lock(mutex);

    bool should_invalidate_pipeline = false;
    if (auto expected = com_cast<IMTLD3D11BlendState>(pBlendState)) {
      if (expected.ptr() != state_.OutputMerger.BlendState) {
        state_.OutputMerger.BlendState = expected.ptr();
        should_invalidate_pipeline = true;
      }
    } else {
      if (state_.OutputMerger.BlendState) {
        state_.OutputMerger.BlendState = nullptr;
        should_invalidate_pipeline = true;
      }
    }
    if (BlendFactor) {
      memcpy(state_.OutputMerger.BlendFactor, BlendFactor, sizeof(float[4]));
    } else {
      state_.OutputMerger.BlendFactor[0] = 1.0f;
      state_.OutputMerger.BlendFactor[1] = 1.0f;
      state_.OutputMerger.BlendFactor[2] = 1.0f;
      state_.OutputMerger.BlendFactor[3] = 1.0f;
    }
    if (state_.OutputMerger.SampleMask != SampleMask) {
      state_.OutputMerger.SampleMask = SampleMask;
      should_invalidate_pipeline = true;
    }
    if (should_invalidate_pipeline) {
      InvalidateRenderPipeline();
    }
    dirty_state.set(DirtyState::BlendFactorAndStencilRef);
  }
  void
  STDMETHODCALLTYPE
  OMGetBlendState(ID3D11BlendState **ppBlendState, FLOAT BlendFactor[4], UINT *pSampleMask) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (ppBlendState) {
      if (state_.OutputMerger.BlendState) {
        state_.OutputMerger.BlendState->QueryInterface(IID_PPV_ARGS(ppBlendState));
      } else {
        *ppBlendState = nullptr;
      }
    }
    if (BlendFactor) {
      memcpy(BlendFactor, state_.OutputMerger.BlendFactor, sizeof(float[4]));
    }
    if (pSampleMask) {
      *pSampleMask = state_.OutputMerger.SampleMask;
    }
  }

  void
  STDMETHODCALLTYPE
  OMSetDepthStencilState(ID3D11DepthStencilState *pDepthStencilState, UINT StencilRef) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (auto expected = com_cast<IMTLD3D11DepthStencilState>(pDepthStencilState)) {
      state_.OutputMerger.DepthStencilState = expected.ptr();
    } else {
      state_.OutputMerger.DepthStencilState = nullptr;
    }
    state_.OutputMerger.StencilRef = StencilRef;
    dirty_state.set(DirtyState::DepthStencilState);
  }

  void
  STDMETHODCALLTYPE
  OMGetDepthStencilState(ID3D11DepthStencilState **ppDepthStencilState, UINT *pStencilRef) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (ppDepthStencilState) {
      if (state_.OutputMerger.DepthStencilState) {
        state_.OutputMerger.DepthStencilState->QueryInterface(IID_PPV_ARGS(ppDepthStencilState));
      } else {
        *ppDepthStencilState = nullptr;
      }
    }
    if (pStencilRef) {
      *pStencilRef = state_.OutputMerger.StencilRef;
    }
  }

#pragma endregion

#pragma region Rasterizer

  void
  STDMETHODCALLTYPE
  RSSetState(ID3D11RasterizerState *pRasterizerState) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (pRasterizerState) {
      if (auto expected = com_cast<IMTLD3D11RasterizerState>(pRasterizerState)) {
        if (state_.Rasterizer.RasterizerState == expected.ptr())
          return;
        auto current_rs =
            state_.Rasterizer.RasterizerState ? state_.Rasterizer.RasterizerState : default_rasterizer_state;
        if (current_rs->IsScissorEnabled() != expected->IsScissorEnabled()) {
          dirty_state.set(DirtyState::Scissors);
        }
        state_.Rasterizer.RasterizerState = expected.ptr();
        dirty_state.set(DirtyState::RasterizerState);
      } else {
        ERR("RSSetState: invalid ID3D11RasterizerState object.");
      }
    } else {
      if (state_.Rasterizer.RasterizerState) {
        if (state_.Rasterizer.RasterizerState->IsScissorEnabled() != default_rasterizer_state->IsScissorEnabled()) {
          dirty_state.set(DirtyState::Scissors);
        }
      }
      state_.Rasterizer.RasterizerState = nullptr;
      dirty_state.set(DirtyState::RasterizerState);
    }
  }

  void
  STDMETHODCALLTYPE
  RSGetState(ID3D11RasterizerState **ppRasterizerState) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (ppRasterizerState) {
      if (state_.Rasterizer.RasterizerState) {
        state_.Rasterizer.RasterizerState->QueryInterface(IID_PPV_ARGS(ppRasterizerState));
      } else {
        *ppRasterizerState = NULL;
      }
    }
  }

  void
  STDMETHODCALLTYPE
  RSSetViewports(UINT NumViewports, const D3D11_VIEWPORT *pViewports) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (NumViewports > 16)
      return;
    if (state_.Rasterizer.NumViewports == NumViewports &&
        memcmp(state_.Rasterizer.viewports, pViewports, NumViewports * sizeof(D3D11_VIEWPORT)) == 0) {
      return;
    }
    state_.Rasterizer.NumViewports = NumViewports;
    for (auto i = 0u; i < NumViewports; i++) {
      state_.Rasterizer.viewports[i] = pViewports[i];
    }
    dirty_state.set(DirtyState::Viewport);
    IMTLD3D11RasterizerState *current_rs =
        state_.Rasterizer.RasterizerState ? state_.Rasterizer.RasterizerState : default_rasterizer_state;
    if (!current_rs->IsScissorEnabled()) {
      dirty_state.set(DirtyState::Scissors);
    }
  }

  void
  STDMETHODCALLTYPE
  RSGetViewports(UINT *pNumViewports, D3D11_VIEWPORT *pViewports) override {
    std::lock_guard<mutex_t> lock(mutex);

    uint32_t num_viewports_available = state_.Rasterizer.NumViewports;
    uint32_t num_viewports_requested = *pNumViewports;

    if (pViewports) {
      for (unsigned i = 0; i < num_viewports_requested; i++) {
        if (i < num_viewports_available)
          pViewports[i] = state_.Rasterizer.viewports[i];
        else
          pViewports[i] = {0, 0, 0, 0, 0, 0};
      };
      *pNumViewports = std::min(num_viewports_available, num_viewports_requested);
    } else {
      *pNumViewports = num_viewports_available;
    }
  }

  void
  STDMETHODCALLTYPE
  RSSetScissorRects(UINT NumRects, const D3D11_RECT *pRects) override {
    std::lock_guard<mutex_t> lock(mutex);

    if (NumRects > 16)
      return;
    if (state_.Rasterizer.NumScissorRects == NumRects &&
        memcmp(state_.Rasterizer.scissor_rects, pRects, NumRects * sizeof(D3D11_RECT)) == 0) {
      return;
    }
    state_.Rasterizer.NumScissorRects = NumRects;
    for (unsigned i = 0; i < NumRects; i++) {
      state_.Rasterizer.scissor_rects[i] = pRects[i];
    }
    IMTLD3D11RasterizerState *current_rs =
        state_.Rasterizer.RasterizerState ? state_.Rasterizer.RasterizerState : default_rasterizer_state;
    if (current_rs->IsScissorEnabled()) {
      dirty_state.set(DirtyState::Scissors);
      // otherwise no need to update scissor because it's either already dirty
      // or duplicates viewports
    }
  }

  void
  STDMETHODCALLTYPE
  RSGetScissorRects(UINT *pNumRects, D3D11_RECT *pRects) override {
    std::lock_guard<mutex_t> lock(mutex);

    uint32_t num_rects_available = state_.Rasterizer.NumScissorRects;
    uint32_t num_rects_requested = *pNumRects;

    if (pRects) {
      for (unsigned i = 0; i < num_rects_requested; i++) {
        if (i < num_rects_available)
          pRects[i] = state_.Rasterizer.scissor_rects[i];
        else
          pRects[i] = {0, 0, 0, 0};
      };
      *pNumRects = std::min(num_rects_available, num_rects_requested);
    } else {
      *pNumRects = num_rects_available;
    }
  }
#pragma endregion

#pragma region D3D11DeviceContext2

  HRESULT STDMETHODCALLTYPE UpdateTileMappings(
      ID3D11Resource *resource, UINT region_count, const D3D11_TILED_RESOURCE_COORDINATE *region_start_coordinates,
      const D3D11_TILE_REGION_SIZE *region_sizes, ID3D11Buffer *pool, UINT range_count, const UINT *range_flags,
      const UINT *pool_start_offsets, const UINT *range_tile_counts, UINT flags
  ) override {
    UNIMPLEMENTED("tiled resource: update mapping");
  };

  HRESULT STDMETHODCALLTYPE CopyTileMappings(
      ID3D11Resource *dst_resource, const D3D11_TILED_RESOURCE_COORDINATE *dst_start_coordinate,
      ID3D11Resource *src_resource, const D3D11_TILED_RESOURCE_COORDINATE *src_start_coordinate,
      const D3D11_TILE_REGION_SIZE *region_size, UINT flags
  ) override {
    UNIMPLEMENTED("tiled resource: copy mapping");
  };

  void STDMETHODCALLTYPE CopyTiles(
      ID3D11Resource *resource, const D3D11_TILED_RESOURCE_COORDINATE *start_coordinate,
      const D3D11_TILE_REGION_SIZE *size, ID3D11Buffer *buffer, UINT64 start_offset, UINT flags
  ) override {
    UNIMPLEMENTED("tiled resource: copy tiles");
  };

  void STDMETHODCALLTYPE UpdateTiles(
      ID3D11Resource *dst_resource, const D3D11_TILED_RESOURCE_COORDINATE *dst_start_coordinate,
      const D3D11_TILE_REGION_SIZE *dst_region_size, const void *src_data, UINT flags
  ) override {
    UNIMPLEMENTED("tiled resource: update tiles");
  };

  HRESULT STDMETHODCALLTYPE ResizeTilePool(ID3D11Buffer *pool, UINT64 size) override {
    UNIMPLEMENTED("tiled resource: resize");
  };

  void STDMETHODCALLTYPE
  TiledResourceBarrier(ID3D11DeviceChild *before_barrier, ID3D11DeviceChild *after_barrier) override {
    UNIMPLEMENTED("tiled resource: barrier");
  };

  WINBOOL STDMETHODCALLTYPE
  IsAnnotationEnabled() override {
    return annotation_.GetStatus();
  };

  void STDMETHODCALLTYPE SetMarkerInt(const WCHAR *label, int data) override {
    if (!CaptureState::enabled() || !label)
      return;
    EmitST([handle = DebugLabel(label)](ArgumentEncodingContext &enc) { enc.insertDebugSignpost(handle); });
  };

  void STDMETHODCALLTYPE BeginEventInt(const WCHAR *label, int data) override {
    if (!CaptureState::enabled())
      return;
    EmitST([handle = DebugLabel(label ? label : kEmptyDebugLabel)](ArgumentEncodingContext &enc) { enc.pushDebugGroup(handle); });
  };

  void STDMETHODCALLTYPE EndEvent() override {
    if (!CaptureState::enabled())
      return;
    EmitST([](ArgumentEncodingContext &enc) { enc.popDebugGroup(); });
  };

  /**
  Debug label strings are cached by pointer: callers pass string literals, so the
  NSString is created once and kept for the process lifetime.
  */
  static constexpr WCHAR kEmptyDebugLabel[] = {0};

  obj_handle_t
  DebugLabel(const WCHAR *label) {
    auto &handle = debug_labels_[label];
    if (!handle)
      handle = NSString_alloc_init(str::fromws(label).c_str(), WMTUTF8StringEncoding);
    return handle;
  }

#pragma endregion

#pragma region 11.3

  void STDMETHODCALLTYPE
  SetHardwareProtectionState(WINBOOL enable) override {
    WARN("SetHardwareProtectionState: stub");
  }

  void STDMETHODCALLTYPE
  GetHardwareProtectionState(WINBOOL *enable) override {
    *enable = false;
    WARN("GetHardwareProtectionState: stub");
  }

#pragma endregion

#pragma region Internal

  template <CommandWithContext<ArgumentEncodingContext> cmd> void EmitST(cmd &&fn);
  template <CommandWithContext<ArgumentEncodingContext> cmd> void EmitOP(cmd &&fn);

  template <typename T> moveonly_list<T> AllocateCommandData(size_t n = 1);

  std::tuple<WMT::Buffer, uint64_t> AllocateStagingBuffer(size_t size, size_t alignment);
  void UseCopyDestination(Rc<StagingResource> &);
  void UseCopySource(Rc<StagingResource> &);

  std::pair<BufferAllocation *, uint32_t>
  GetDynamicBufferAllocation(Rc<DynamicBuffer> &dynamic);

  uint64_t *allocated_encoder_argbuf_size_ = nullptr;

  uint64_t PreAllocateArgumentBuffer(size_t size, size_t alignment) {
    assert(allocated_encoder_argbuf_size_ && "otherwise invalid call");
    std::size_t adjustment = align_forward_adjustment((void *)*allocated_encoder_argbuf_size_, alignment);
    auto aligned = *allocated_encoder_argbuf_size_ + adjustment;
    *allocated_encoder_argbuf_size_ = aligned + size;
    return aligned;
  }

  template <PipelineStage stage, PipelineKind kind>
  void
  UploadShaderStageResourceBinding() {
    auto &ShaderStage = state_.ShaderStages[stage];
    if (!ShaderStage.Shader) {
      return;
    }
    auto &UAVBindingSet = stage == PipelineStage::Compute ? state_.ComputeStageUAV.UAVs : state_.OutputMerger.UAVs;

    auto managed_shader = ShaderStage.Shader->GetManagedShader();
    const MTL_SHADER_REFLECTION *reflection = &managed_shader->reflection();

    bool dirty_cbuffer = ShaderStage.ConstantBuffers.any_dirty_masked(reflection->ConstantBufferSlotMask);
    bool dirty_sampler = ShaderStage.Samplers.any_dirty_masked(reflection->SamplerSlotMask);
    bool dirty_srv = ShaderStage.SRVs.any_dirty_masked(reflection->SRVSlotMaskHi, reflection->SRVSlotMaskLo);
    bool uav_bound = UAVBindingSet.any_bound_masked(reflection->UAVSlotMask);
    if (!dirty_cbuffer && !dirty_sampler && !dirty_srv && !uav_bound)
      return;

    if (reflection->NumConstantBuffers && dirty_cbuffer) {
      auto ConstantBufferCount = reflection->NumConstantBuffers;
      auto offset = PreAllocateArgumentBuffer(ConstantBufferCount << 3, 32);
      EmitST([=, cb = managed_shader->constant_buffers_info()](ArgumentEncodingContext &enc) {
        enc.encodeConstantBuffers<stage, kind>(reflection, cb, offset);
      });
      ShaderStage.ConstantBuffers.clear_dirty();
    }

    if (reflection->NumArguments && (dirty_sampler || dirty_srv || uav_bound)) {
      auto ArgumentTableQwords = reflection->ArgumentTableQwords;
      auto offset = PreAllocateArgumentBuffer(ArgumentTableQwords << 3, 32);
      EmitST([=, arg = managed_shader->arguments_info()](ArgumentEncodingContext &enc) {
        enc.encodeShaderResources<stage, kind>(reflection, arg, offset);
      });
      ShaderStage.Samplers.clear_dirty();
      ShaderStage.SRVs.clear_dirty();
      if (stage == PipelineStage::Pixel || stage == PipelineStage::Compute) {
        UAVBindingSet.clear_dirty();
      }
    }
  }

  void
  UpdateVertexBuffer() {
    if (!state_.InputAssembler.InputLayout)
      return;

    uint32_t slot_mask = state_.InputAssembler.InputLayout->GetManagedInputLayout()->input_slot_mask();
    if (slot_mask == 0) // effectively empty input layout
      return;

    auto &VertexBuffers = state_.InputAssembler.VertexBuffers;
    if (!VertexBuffers.any_dirty_masked((uint64_t)slot_mask))
      return;

    uint32_t num_slots = __builtin_popcount(slot_mask);
    auto offset = PreAllocateArgumentBuffer(16 * num_slots, 32);

    if (cmdbuf_state == CommandBufferState::TessellationRenderPipelineReady) {
      EmitST([=](ArgumentEncodingContext &enc) { enc.encodeVertexBuffers<PipelineKind::Tessellation>(slot_mask, offset); });
    }
    if (cmdbuf_state == CommandBufferState::GeometryRenderPipelineReady) {
      EmitST([=](ArgumentEncodingContext &enc) { enc.encodeVertexBuffers<PipelineKind::Geometry>(slot_mask, offset); });
    }
    if (cmdbuf_state == CommandBufferState::RenderPipelineReady) {
      EmitST([=](ArgumentEncodingContext &enc) { enc.encodeVertexBuffers<PipelineKind::Ordinary>(slot_mask, offset); });
    }

    VertexBuffers.clear_dirty_mask(slot_mask);
  }

  /**
  Valid transition:
  * -> Idle
  Idle -> RenderEncoderActive
  Idle -> ComputeEncoderActive
  Idle -> (Upload|Readback)BlitEncoderActive
  RenderEncoderActive <-> RenderPipelineReady
  ComputeEncoderActive <-> ComputePipelineReady
  */
  enum class CommandBufferState {
    Idle,
    RenderEncoderActive,
    RenderPipelineReady,
    TessellationRenderPipelineReady,
    GeometryRenderPipelineReady,
    ComputeEncoderActive,
    ComputePipelineReady,
    BlitEncoderActive,
    UpdateBlitEncoderActive,
    ReadbackBlitEncoderActive
  };

#pragma region ShaderCommon

  template <PipelineStage stage, typename IShader>
  void
  SetShader(IShader *pShader, ID3D11ClassInstance *const *ppClassInstances, UINT NumClassInstances) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[stage];

    if (pShader) {
      if (auto expected = com_cast<IMTLD3D11Shader>(pShader)) {
        if (ShaderStage.Shader.ptr() == expected.ptr()) {
          return;
        }
        ShaderStage.Shader = std::move(expected);
        ShaderStage.ConstantBuffers.set_dirty();
        ShaderStage.SRVs.set_dirty();
        ShaderStage.Samplers.set_dirty();
        if constexpr (stage == PipelineStage::Vertex) {
          state_.InputAssembler.VertexBuffers.set_dirty();
        }
        if constexpr (stage == PipelineStage::Compute) {
          state_.ComputeStageUAV.UAVs.set_dirty();
        } else {
          state_.OutputMerger.UAVs.set_dirty();
        }
      } else {
        D3D11_ASSERT(0 && "unexpected shader object");
      }
    } else {
      ShaderStage.Shader = nullptr;
    }

    if (NumClassInstances)
      ERR("Class instances not supported");

    if constexpr (stage == PipelineStage::Compute) {
      InvalidateComputePipeline();
    } else {
      InvalidateRenderPipeline();
    }
  }

  template <PipelineStage Type, typename IShader>
  void
  GetShader(IShader **ppShader, ID3D11ClassInstance **ppClassInstances, UINT *pNumClassInstances) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[Type];

    if (ppShader) {
      if (ShaderStage.Shader) {
        ShaderStage.Shader->QueryInterface(IID_PPV_ARGS(ppShader));
      } else {
        *ppShader = NULL;
      }
    }
    if (ppClassInstances) {
      *ppClassInstances = NULL;
    }
    if (pNumClassInstances) {
      *pNumClassInstances = 0;
    }
  }

  template <PipelineStage Stage>
  void
  SetConstantBuffer(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppConstantBuffers, const UINT *pFirstConstant,
      const UINT *pNumConstants
  ) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[Stage];

    for (unsigned slot = StartSlot; slot < StartSlot + NumBuffers; slot++) {
      auto pConstantBuffer = ppConstantBuffers[slot - StartSlot];
      if (pConstantBuffer) {
        bool replaced = false;
        auto &entry = ShaderStage.ConstantBuffers.bind(slot, {pConstantBuffer}, replaced);
        if (!replaced) {
          if (pFirstConstant &&
              pFirstConstant[slot - StartSlot] != entry.FirstConstant) {
            ShaderStage.ConstantBuffers.set_dirty(slot);
            entry.FirstConstant = pFirstConstant[slot - StartSlot];
            EmitST([=, offset = entry.FirstConstant
                                << 4](ArgumentEncodingContext &enc) mutable {
              enc.bindConstantBufferOffset<Stage>(slot, offset);
            });
          }
          if (pNumConstants && pNumConstants[slot - StartSlot] != entry.NumConstants) {
            ShaderStage.ConstantBuffers.set_dirty(slot);
            entry.NumConstants = pNumConstants[slot - StartSlot];
          }
          continue;
        }
        entry.FirstConstant = pFirstConstant ? pFirstConstant[slot - StartSlot] : 0;
        if (pNumConstants) {
          entry.NumConstants = pNumConstants[slot - StartSlot];
        } else {
          D3D11_BUFFER_DESC desc;
          pConstantBuffer->GetDesc(&desc);
          entry.NumConstants = desc.ByteWidth >> 4;
        }
        entry.Buffer = GetResourceCommon(pConstantBuffer);
        EmitST([=, buffer = entry.Buffer->buffer(), offset = entry.FirstConstant << 4](ArgumentEncodingContext &enc
             ) mutable { enc.bindConstantBuffer<Stage>(slot, offset, forward_rc(buffer)); });
      } else {
        // BIND NULL
        if (ShaderStage.ConstantBuffers.unbind(slot)) {
          EmitST([=](ArgumentEncodingContext &enc) { enc.bindConstantBuffer<Stage>(slot, 0, {}); });
        }
      }
    }
  }

  template <PipelineStage Stage>
  void
  GetConstantBuffer(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppConstantBuffers, UINT *pFirstConstant, UINT *pNumConstants
  ) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[Stage];

    for (auto i = 0u; i < NumBuffers; i++) {
      if (ShaderStage.ConstantBuffers.test_bound(StartSlot + i)) {
        auto &cb = ShaderStage.ConstantBuffers.at(StartSlot + i);
        if (ppConstantBuffers) {
          cb.Buffer->QueryInterface(IID_PPV_ARGS(&ppConstantBuffers[i]));
        }
        if (pFirstConstant) {
          pFirstConstant[i] = cb.FirstConstant;
        }
        if (pNumConstants) {
          pNumConstants[i] = cb.NumConstants;
        }
      } else {
        if (ppConstantBuffers) {
          ppConstantBuffers[i] = nullptr;
        }
      }
    }
  }

  template <PipelineStage Stage>
  bool
  ValidateSRVHazard(D3D11ShaderResourceView *pView) {
    if (pView->hazardsFree())
      return true;

    /**
    At the moment, Graphics and Compute handles hazard tracking separately
    This might be not enough per D3D11 spec
    */

    if constexpr (Stage == PipelineStage::Compute) {
      for (const auto &[Slot, Bound] : state_.ComputeStageUAV.UAVs) {
        if (CheckOverlap(Bound.View.ptr(), pView))
          return false;
      }
      return true;
    } else {
      // RTV
      for (unsigned Slot = 0; Slot < state_.OutputMerger.NumRTVs; Slot++) {
        if (state_.OutputMerger.RTVs[Slot] && CheckOverlap(state_.OutputMerger.RTVs[Slot].ptr(), pView))
          return false;
      }

      // DSV
      if (state_.OutputMerger.DSV && CheckOverlap(state_.OutputMerger.DSV.ptr(), pView))
        return false;

      if (pView->bindFlags() & D3D11_BIND_UNORDERED_ACCESS) {
        // UAV
        for (unsigned Slot = state_.OutputMerger.NumRTVs; Slot < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; Slot++) {
          if (state_.OutputMerger.UAVs.test_bound(Slot) &&
              CheckOverlap(state_.OutputMerger.UAVs[Slot].View.ptr(), pView)) {
            return false;
          }
        }
      } else if (pView->bindFlags() & D3D11_BIND_STREAM_OUTPUT) {
        // SO
        for (unsigned Slot = 0; Slot < 4; Slot++) {
          if (state_.StreamOutput.Targets.test_bound(Slot) &&
              CheckOverlap(state_.StreamOutput.Targets[Slot].Buffer.ptr(), pView))
            return false;
        }
      }

      return true;
    }
  }

  template <PipelineStage Stage>
  void
  SetShaderResource(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView *const *ppShaderResourceViews) {
    std::lock_guard<mutex_t> lock(mutex);


    auto &ShaderStage = state_.ShaderStages[Stage];
    for (unsigned slot = StartSlot; slot < StartSlot + NumViews; slot++) {
      auto pView = static_cast<D3D11ShaderResourceView *>(ppShaderResourceViews[slot - StartSlot]);
      if (pView && ValidateSRVHazard<Stage>(pView)) {
        bool replaced = false;
        auto &entry = ShaderStage.SRVs.bind(slot, {pView}, replaced, !pView->hazardsFree());
        if (!replaced)
          continue;
        entry.SRV = pView;
        if (auto buffer = entry.SRV->buffer()) {
          EmitST([=, buffer = std::move(buffer), viewId = pView->viewId(),
                slice = pView->bufferSlice()](ArgumentEncodingContext &enc) mutable {
            enc.bindBuffer<Stage>(slot, forward_rc(buffer), viewId, slice);
          });
        } else {
          EmitST([=, texture = pView->texture(), viewId = pView->viewId()](ArgumentEncodingContext &enc) mutable {
            enc.bindTexture<Stage>(slot, forward_rc(texture), viewId);
          });
        }
      } else {
        // BIND NULL
        if (ShaderStage.SRVs.unbind(slot)) {
          EmitST([=](ArgumentEncodingContext& enc) {
            enc.bindBuffer<Stage>(slot, {}, 0, {});
          });
        }
      }
    }
  }

  template <PipelineStage Stage>
  void
  GetShaderResource(UINT StartSlot, UINT NumViews, ID3D11ShaderResourceView **ppShaderResourceViews) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[Stage];

    if (!ppShaderResourceViews)
      return;
    for (auto i = 0u; i < NumViews; i++) {
      if (ShaderStage.SRVs.test_bound(StartSlot + i)) {
        ShaderStage.SRVs[StartSlot + i].SRV->QueryInterface(IID_PPV_ARGS(&ppShaderResourceViews[i]));
      } else {
        ppShaderResourceViews[i] = nullptr;
      }
    }
  }

  template <PipelineStage Stage>
  void
  SetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState *const *ppSamplers) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[Stage];
    for (unsigned Slot = StartSlot; Slot < StartSlot + NumSamplers; Slot++) {
      auto pSampler = static_cast<D3D11SamplerState *>(ppSamplers[Slot - StartSlot]);
      if (pSampler) {
        bool replaced = false;
        auto &entry = ShaderStage.Samplers.bind(Slot, {pSampler}, replaced);
        if (!replaced)
          continue;
        entry.Sampler = pSampler;
        EmitST([=, sampler = pSampler->sampler()](ArgumentEncodingContext &enc) mutable {
          enc.bindSampler<Stage>(Slot, forward_rc(sampler));
        });
      } else {
        // BIND NULL
        if (ShaderStage.Samplers.unbind(Slot)) {
          EmitST([=](ArgumentEncodingContext& enc) {
            enc.bindSampler<Stage>(Slot, {});
          });
        }
      }
    }
  }

  template <PipelineStage Stage>
  void
  GetSamplers(UINT StartSlot, UINT NumSamplers, ID3D11SamplerState **ppSamplers) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &ShaderStage = state_.ShaderStages[Stage];
    if (ppSamplers) {
      for (unsigned Slot = StartSlot; Slot < StartSlot + NumSamplers; Slot++) {
        if (ShaderStage.Samplers.test_bound(Slot)) {
          ShaderStage.Samplers[Slot].Sampler->QueryInterface(IID_PPV_ARGS(&ppSamplers[Slot - StartSlot]));
        } else {
          ppSamplers[Slot - StartSlot] = nullptr;
        }
      }
    }
  }

  void
  UpdateUAVCounter(D3D11UnorderedAccessView *uav, uint32_t value) {
    if (!uav->hasCounter())
      return;
    EmitST([counter = uav->counter(), value](ArgumentEncodingContext &enc) {
      if (!counter.ptr())
        return;
      enc.queue().counter_pool.updateCounter(counter, value);
    });
  }

#pragma endregion

#pragma region InputAssembler

  bool
  ValidateIAHazard(D3D11ResourceCommon *pBuffer) {
    if (pBuffer->hazardsFree())
      return true;

    /**
    At the moment, Graphics and Compute handles hazard tracking separately
    This might be not enough per D3D11 spec

    RTV and DSV unchecked because they can't be buffer
    */

    if (pBuffer->bindFlags() & D3D11_BIND_UNORDERED_ACCESS) {
      // UAV
      for (unsigned Slot = state_.OutputMerger.MinUAVBinding; Slot < state_.OutputMerger.MaxUAVBinding; Slot++) {
        if (state_.OutputMerger.UAVs.test_bound(Slot) &&
            CheckOverlap(state_.OutputMerger.UAVs[Slot].View.ptr(), pBuffer)) {
          return false;
        }
      }
    } else if (pBuffer->bindFlags() & D3D11_BIND_STREAM_OUTPUT) {
      // SO
      for (unsigned Slot = 0; Slot < 4; Slot++) {
        if (state_.StreamOutput.Targets.test_bound(Slot) &&
            CheckOverlap(state_.StreamOutput.Targets[Slot].Buffer.ptr(), pBuffer))
          return false;
      }
    }

    return true;
  }

  void
  SetVertexBuffers(
      UINT StartSlot, UINT NumBuffers, ID3D11Buffer *const *ppVertexBuffers, const UINT *pStrides, const UINT *pOffsets
  ) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &VertexBuffers = state_.InputAssembler.VertexBuffers;
    for (unsigned slot = StartSlot; slot < StartSlot + NumBuffers; slot++) {
      auto pVertexBuffer = GetResourceCommon(ppVertexBuffers[slot - StartSlot]);
      if (pVertexBuffer && (pVertexBuffer->bindFlags() & D3D11_BIND_VERTEX_BUFFER) && ValidateIAHazard(pVertexBuffer)) {
        bool replaced = false;
        auto &entry = VertexBuffers.bind(slot, {pVertexBuffer}, replaced, !pVertexBuffer->hazardsFree());
        if (!replaced) {
          if (pStrides && pStrides[slot - StartSlot] != entry.Stride) {
            VertexBuffers.set_dirty(slot);
            entry.Stride = pStrides[slot - StartSlot];
          }
          if (pOffsets && pOffsets[slot - StartSlot] != entry.Offset) {
            VertexBuffers.set_dirty(slot);
            entry.Offset = pOffsets[slot - StartSlot];
          }
          EmitST([=, offset = entry.Offset,
                stride = entry.Stride](ArgumentEncodingContext &enc) mutable {
            enc.bindVertexBufferOffset(slot, offset, stride);
          });
          continue;
        }
        if (pStrides) {
          entry.Stride = pStrides[slot - StartSlot];
        } else {
          ERR("SetVertexBuffers: stride is null");
          entry.Stride = 0;
        }
        if (pOffsets) {
          entry.Offset = pOffsets[slot - StartSlot];
        } else {
          ERR("SetVertexBuffers: offset is null");
          entry.Offset = 0;
        }
        entry.Buffer = pVertexBuffer;
          EmitST([=, buffer = entry.Buffer->buffer(), offset = entry.Offset,
                stride = entry.Stride](ArgumentEncodingContext &enc) mutable {
            enc.bindVertexBuffer(slot, offset, stride, forward_rc(buffer));
        });
      } else {
        if (VertexBuffers.unbind(slot)) {
          EmitST([=](ArgumentEncodingContext& enc) {
            enc.bindVertexBuffer(slot, 0, 0, {});
          });
        }
      }
    }
  }

  void
  GetVertexBuffers(UINT StartSlot, UINT NumBuffers, ID3D11Buffer **ppVertexBuffers, UINT *pStrides, UINT *pOffsets) {
    std::lock_guard<mutex_t> lock(mutex);

    auto &VertexBuffers = state_.InputAssembler.VertexBuffers;
    for (unsigned i = 0; i < NumBuffers; i++) {
      if (!VertexBuffers.test_bound(i + StartSlot)) {
        if (ppVertexBuffers != NULL)
          ppVertexBuffers[i] = nullptr;
        if (pStrides != NULL)
          pStrides[i] = 0;
        if (pOffsets != NULL)
          pOffsets[i] = 0;
        continue;
      }
      auto &VertexBuffer = state_.InputAssembler.VertexBuffers[i + StartSlot];
      if (ppVertexBuffers != NULL) {
        VertexBuffer.Buffer->QueryInterface(IID_PPV_ARGS(&ppVertexBuffers[i]));
      }
      if (pStrides != NULL)
        pStrides[i] = VertexBuffer.Stride;
      if (pOffsets != NULL)
        pOffsets[i] = VertexBuffer.Offset;
    }
  }
#pragma endregion

#pragma region CopyResource

  void
  CopyBuffer(
      ID3D11Buffer *pDstResource, uint32_t DstSubresource, uint32_t DstX, uint32_t DstY, uint32_t DstZ,
      ID3D11Buffer *pSrcResource, uint32_t SrcSubresource, const D3D11_BOX *pSrcBox
  ) {
    D3D11_BUFFER_DESC dst_desc;
    D3D11_BUFFER_DESC src_desc;
    pDstResource->GetDesc(&dst_desc);
    pSrcResource->GetDesc(&src_desc);
    D3D11_ASSERT(SrcSubresource == 0);
    D3D11_ASSERT(DstSubresource == 0);
    D3D11_BOX SrcBox;
    if (pSrcBox) {
      SrcBox = *pSrcBox;
    } else {
      SrcBox.left = 0;
      SrcBox.right = src_desc.ByteWidth;
    }
    if (SrcBox.right <= SrcBox.left)
      return;
    if (auto staging_dst = GetStagingResource(pDstResource, DstSubresource)) {
      if (auto staging_src = GetStagingResource(pSrcResource, SrcSubresource)) {
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        UseCopyDestination(staging_dst);
        UseCopySource(staging_src);
        EmitOP([dst_ = std::move(staging_dst), src_ = std::move(staging_src), DstX,
                SrcX = SrcBox.left, Size = SrcBox.right - SrcBox.left](ArgumentEncodingContext& enc) {
          auto [src, src_offset] = enc.access(src_->buffer(), SrcX, Size, ResourceAccess::Read);
          auto [dst, dst_offset] = enc.access(dst_->buffer(), DstX, Size, ResourceAccess::Write);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = Size;
          cmd.src = src->buffer();
          cmd.src_offset = SrcX + src_offset;
          cmd.dst = dst->buffer();
          cmd.dst_offset = DstX + dst_offset;
        });
        promote_flush = true;
      } else if (auto src = GetResourceCommon(pSrcResource)) {
        // copy from device to staging
        SwitchToBlitEncoder(CommandBufferState::ReadbackBlitEncoderActive);
        UseCopyDestination(staging_dst);
        EmitOP([src_ = src->buffer(), dst_ = std::move(staging_dst), DstX, SrcBox](ArgumentEncodingContext &enc) {
          auto [src, src_offset] = enc.access(src_, SrcBox.left, SrcBox.right - SrcBox.left, ResourceAccess::Read);
          auto [dst, dst_offset] = enc.access(dst_->buffer(), DstX, SrcBox.right - SrcBox.left, ResourceAccess::Write);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = SrcBox.right - SrcBox.left;
          cmd.src = src->buffer();;
          cmd.src_offset = SrcBox.left + src_offset;
          cmd.dst = dst->buffer();
          cmd.dst_offset = DstX + dst_offset;
        });
        promote_flush = true;
      } else {
        UNREACHABLE
      }
    } else if (auto dst = GetResourceCommon(pDstResource)) {
      if (auto staging_src = GetStagingResource(pSrcResource, SrcSubresource)) {
        SwitchToBlitEncoder(CommandBufferState::UpdateBlitEncoderActive);
        UseCopySource(staging_src);
        EmitOP([dst_ = dst->buffer(), src_ = std::move(staging_src), DstX, SrcBox](ArgumentEncodingContext &enc) {
          auto [src, src_offset] = enc.access(src_->buffer(), SrcBox.left, SrcBox.right - SrcBox.left, ResourceAccess::Read);
          auto [dst, dst_offset] = enc.access(dst_, DstX, SrcBox.right - SrcBox.left, ResourceAccess::Write);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = SrcBox.right - SrcBox.left;
          cmd.src = src->buffer();
          cmd.src_offset = SrcBox.left + src_offset;
          cmd.dst = dst->buffer();;
          cmd.dst_offset = DstX + dst_offset;
        });
      } else if (auto src = GetResourceCommon(pSrcResource)) {
        // on-device copy
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        EmitOP([dst_ = dst->buffer(), src_ = src->buffer(), DstX,
                               SrcBox](ArgumentEncodingContext& enc) {
          auto [src, src_offset] = enc.access(src_, SrcBox.left, SrcBox.right - SrcBox.left, ResourceAccess::Read);
          auto [dst, dst_offset] = enc.access(dst_, DstX, SrcBox.right - SrcBox.left, ResourceAccess::Write);
          auto &cmd = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
          cmd.type = WMTBlitCommandCopyFromBufferToBuffer;
          cmd.copy_length = SrcBox.right - SrcBox.left;
          cmd.src = src->buffer();;
          cmd.src_offset = SrcBox.left + src_offset;
          cmd.dst = dst->buffer();;
          cmd.dst_offset = DstX + dst_offset;
        });
      } else {
        UNREACHABLE
      }
    } else {
      UNREACHABLE
    }
  }

  void
  CopyTexture(TextureCopyCommand &&cmd) {
    if (cmd.Invalid)
      return;
    if (auto dst_tex = GetTexture(cmd.pDst))
      InvalidateDiscardedTexture(dst_tex.ptr());
    if ((cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_BC) != (cmd.DstFormat.Flag & MTL_DXGI_FORMAT_BC)) {
      if (cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_BC) {
        return CopyTextureFromCompressed(std::move(cmd));
      } else {
        return CopyTextureToCompressed(std::move(cmd));
      }
    }
    return CopyTextureBitcast(std::move(cmd));
  }

  void
  CopyTextureBitcast(TextureCopyCommand &&cmd) {
    if (auto staging_dst = GetStagingResource(cmd.pDst, cmd.DstSubresource)) {
      if (auto staging_src = GetStagingResource(cmd.pSrc, cmd.SrcSubresource)) {
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        UseCopyDestination(staging_dst);
        UseCopySource(staging_src);
        EmitOP([dst_ = std::move(staging_dst), src_ = std::move(staging_src),
                cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
          auto [src, src_sub_offset] = enc.access(src_->buffer(), 0, src_->length, ResourceAccess::Read);
          auto [dst, dst_sub_offset] = enc.access(dst_->buffer(), 0, dst_->length, ResourceAccess::Write);
          if (cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_BC) {
            ERR("copy between staging BC texture");
            return;
          }
          for (unsigned offset_z = 0; offset_z < cmd.SrcSize.depth; offset_z++) {
            for (unsigned offset_y = 0; offset_y < cmd.SrcSize.height; offset_y++) {
              auto src_offset = (cmd.SrcOrigin.z + offset_z) * src_->bytesPerImage +
                                (cmd.SrcOrigin.y + offset_y) * src_->bytesPerRow +
                                cmd.SrcOrigin.x * cmd.SrcFormat.BytesPerTexel;
              auto dst_offset = (cmd.DstOrigin.z + offset_z) * dst_->bytesPerImage +
                                (cmd.DstOrigin.y + offset_y) * dst_->bytesPerRow +
                                cmd.DstOrigin.x * cmd.DstFormat.BytesPerTexel;
              auto &cmdcp = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_buffer>();
              cmdcp.type = WMTBlitCommandCopyFromBufferToBuffer;
              cmdcp.copy_length = cmd.SrcSize.width * cmd.DstFormat.BytesPerTexel;
              cmdcp.src = src->buffer();
              cmdcp.src_offset = src_sub_offset + src_offset;
              cmdcp.dst = dst->buffer();
              cmdcp.dst_offset = dst_sub_offset + dst_offset;
            }
          }
        });
        promote_flush = true;
      } else if (auto src = GetTexture(cmd.pSrc)) {
        if (cmd.DstFormat.Flag & MTL_DXGI_FORMAT_EMULATED_LINEAR_DEPTH_STENCIL) {
          InvalidateCurrentPass(true);
          UseCopyDestination(staging_dst);
          EmitOP([src_ = std::move(src), dst_ = std::move(staging_dst),
                  cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
            enc.blit_depth_stencil_cmd.copyFromTexture(
                src_, cmd.Src.MipLevel, cmd.Src.ArraySlice, dst_->buffer(), 0, dst_->length, dst_->bytesPerRow,
                dst_->bytesPerImage, cmd.DstFormat.Flag & MTL_DXGI_FORMAT_EMULATED_D24
            );
          });
          promote_flush = true;
          return;
        }
        SwitchToBlitEncoder(CommandBufferState::ReadbackBlitEncoderActive);
        UseCopyDestination(staging_dst);
        EmitOP([src_ = std::move(src), dst_ = std::move(staging_dst),
              cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
          auto src = enc.access(src_, cmd.Src.MipLevel, cmd.Src.ArraySlice, ResourceAccess::Read);
          auto [dst, dst_offset] = enc.access(dst_->buffer(), 0, dst_->length, ResourceAccess::Write);
          auto offset = cmd.DstOrigin.z * dst_->bytesPerImage + cmd.DstOrigin.y * dst_->bytesPerRow +
                        cmd.DstOrigin.x * cmd.DstFormat.BytesPerTexel;
          auto &cmd_cpbuf = enc.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_buffer>();
          cmd_cpbuf.type = WMTBlitCommandCopyFromTextureToBuffer;
          cmd_cpbuf.src = src;
          cmd_cpbuf.slice = cmd.Src.ArraySlice;
          cmd_cpbuf.level = cmd.Src.MipLevel;
          cmd_cpbuf.origin = cmd.SrcOrigin;
          cmd_cpbuf.size = cmd.SrcSize;
          cmd_cpbuf.dst = dst->buffer();
          cmd_cpbuf.offset = offset + dst_offset;
          cmd_cpbuf.bytes_per_row = dst_->bytesPerRow;
          cmd_cpbuf.bytes_per_image = dst_->bytesPerImage;
        });
        promote_flush = true;
      } else {
        UNREACHABLE
      }
    } else if (auto dst = GetTexture(cmd.pDst)) {
      if (auto staging_src = GetStagingResource(cmd.pSrc, cmd.SrcSubresource)) {
        if (cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_EMULATED_LINEAR_DEPTH_STENCIL) {
          InvalidateCurrentPass(true);
          UseCopySource(staging_src);
          EmitOP([dst_ = std::move(dst), src_ = std::move(staging_src),
                  cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
            enc.blit_depth_stencil_cmd.copyFromBuffer(
                src_->buffer(), 0, src_->length, src_->bytesPerRow, src_->bytesPerImage, dst_, cmd.Dst.MipLevel,
                cmd.Dst.ArraySlice, cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_EMULATED_D24
            );
          });
          return;
        }
        // copy from staging to default
        SwitchToBlitEncoder(CommandBufferState::UpdateBlitEncoderActive);
        UseCopySource(staging_src);
        EmitOP([dst_ = std::move(dst), src_ =std::move(staging_src),
              cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
          auto [src, src_offset] = enc.access(src_->buffer(), 0, src_->length, ResourceAccess::Read);
          auto dst = enc.access(dst_, cmd.Dst.MipLevel, cmd.Dst.ArraySlice, ResourceAccess::Write);
          uint32_t offset;
          if (cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_BC) {
            offset = cmd.SrcOrigin.z * src_->bytesPerImage + (cmd.SrcOrigin.y >> 2) * src_->bytesPerRow +
                     (cmd.SrcOrigin.x >> 2) * cmd.SrcFormat.BytesPerTexel;
          } else {
            offset = cmd.SrcOrigin.z * src_->bytesPerImage + cmd.SrcOrigin.y * src_->bytesPerRow +
                     cmd.SrcOrigin.x * cmd.SrcFormat.BytesPerTexel;
          }
          auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
          cmd_cptex.type = WMTBlitCommandCopyFromBufferToTexture;
          cmd_cptex.src = src->buffer();
          cmd_cptex.src_offset = offset + src_offset;
          cmd_cptex.bytes_per_row =  src_->bytesPerRow;
          cmd_cptex.bytes_per_image = src_->bytesPerImage;
          cmd_cptex.size = cmd.SrcSize;
          cmd_cptex.dst = dst;
          cmd_cptex.slice = cmd.Dst.ArraySlice;
          cmd_cptex.level = cmd.Dst.MipLevel;
          cmd_cptex.origin = cmd.DstOrigin;
        });
      } else if (auto src = GetTexture(cmd.pSrc)) {
        // on-device copy
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        EmitOP([dst_ = std::move(dst), src_ = std::move(src), cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
          auto src_format = src_->pixelFormat();
          auto dst_format = dst_->pixelFormat();
          auto src = enc.access(src_, cmd.Src.MipLevel, cmd.Src.ArraySlice, ResourceAccess::Read);
          auto dst = enc.access(dst_, cmd.Dst.MipLevel, cmd.Dst.ArraySlice, ResourceAccess::Write);
          if (Forget_sRGB(dst_format) != Forget_sRGB(src_format) || cmd.DimensionIncompatible) {

            // bitcast, using a temporary buffer
            size_t bytes_per_row, bytes_per_image, bytes_total;
            if (cmd.SrcFormat.Flag & MTL_DXGI_FORMAT_BC) {
              bytes_per_row = (align(cmd.SrcSize.width, 4u) >> 2) * cmd.SrcFormat.BytesPerTexel;
              bytes_per_image = bytes_per_row * (align(cmd.SrcSize.height, 4u) >> 2);
            } else {
              bytes_per_row = cmd.SrcSize.width * cmd.SrcFormat.BytesPerTexel;
              bytes_per_image = bytes_per_row * cmd.SrcSize.height;
            }
            bytes_total = bytes_per_image * cmd.SrcSize.depth;

            auto [buffer, offset] = enc.allocateTempBuffer(bytes_total, 256);
            auto &cmd_cpbuf = enc.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_buffer>();
            cmd_cpbuf.type = WMTBlitCommandCopyFromTextureToBuffer;
            cmd_cpbuf.src = src;
            cmd_cpbuf.slice = cmd.Src.ArraySlice;
            cmd_cpbuf.level = cmd.Src.MipLevel;
            cmd_cpbuf.origin = cmd.SrcOrigin;
            cmd_cpbuf.size = cmd.SrcSize;
            cmd_cpbuf.dst = buffer;
            cmd_cpbuf.offset = offset;
            cmd_cpbuf.bytes_per_row = bytes_per_row;
            cmd_cpbuf.bytes_per_image = bytes_per_image;
  
            auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
            cmd_cptex.type = WMTBlitCommandCopyFromBufferToTexture;
            cmd_cptex.src = buffer;
            cmd_cptex.src_offset = offset;
            cmd_cptex.bytes_per_row = bytes_per_row;
            cmd_cptex.bytes_per_image = bytes_per_image;
            cmd_cptex.size = cmd.SrcSize;
            cmd_cptex.dst = dst;
            cmd_cptex.slice = cmd.Dst.ArraySlice;
            cmd_cptex.level = cmd.Dst.MipLevel;
            cmd_cptex.origin = cmd.DstOrigin;
            return;
          }
          auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_texture>();
          cmd_cptex.type = WMTBlitCommandCopyFromTextureToTexture;
          cmd_cptex.src = src;
          cmd_cptex.src_slice = cmd.Src.ArraySlice;
          cmd_cptex.src_level = cmd.Src.MipLevel;
          cmd_cptex.src_origin = cmd.SrcOrigin;
          cmd_cptex.src_size = cmd.SrcSize;
          cmd_cptex.dst = dst;
          cmd_cptex.dst_slice = cmd.Dst.ArraySlice;
          cmd_cptex.dst_level = cmd.Dst.MipLevel;
          cmd_cptex.dst_origin = cmd.DstOrigin;
        });
      } else {
        UNREACHABLE
      }
    } else {
      UNREACHABLE
    }
  }

  void
  CopyTextureFromCompressed(TextureCopyCommand &&cmd) {
    if (auto staging_dst = GetStagingResource(cmd.pDst, cmd.DstSubresource)) {
      UNIMPLEMENTED("copy texture: from compressed to staging");
    } else if (auto dst = GetTexture(cmd.pDst)) {
      if (auto staging_src = GetStagingResource(cmd.pSrc, cmd.SrcSubresource)) {
        // copy from staging to default
        UNIMPLEMENTED("copy texture: from compressed staging to default");
      } else if (auto src = GetTexture(cmd.pSrc)) {
        // on-device copy
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        EmitOP([dst_ = std::move(dst), src_ = std::move(src), cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
          auto src = enc.access(src_, cmd.Src.MipLevel, cmd.Src.ArraySlice, ResourceAccess::Read);
          auto dst = enc.access(dst_, cmd.Dst.MipLevel, cmd.Dst.ArraySlice, ResourceAccess::Write);
          auto block_w = (align(cmd.SrcSize.width, 4u) >> 2);
          auto block_h = (align(cmd.SrcSize.height, 4u) >> 2);
          auto bytes_per_row = block_w * cmd.SrcFormat.BytesPerTexel;
          auto bytes_per_image = bytes_per_row * block_h;
          auto [buffer, offset] = enc.allocateTempBuffer(bytes_per_image * cmd.SrcSize.depth, 256);
          auto &cmd_cpbuf = enc.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_buffer>();
          cmd_cpbuf.type = WMTBlitCommandCopyFromTextureToBuffer;
          cmd_cpbuf.src = src;
          cmd_cpbuf.slice = cmd.Src.ArraySlice;
          cmd_cpbuf.level = cmd.Src.MipLevel;
          cmd_cpbuf.origin = cmd.SrcOrigin;
          cmd_cpbuf.size = cmd.SrcSize;
          cmd_cpbuf.dst = buffer;
          cmd_cpbuf.offset = offset;
          cmd_cpbuf.bytes_per_row = bytes_per_row;
          cmd_cpbuf.bytes_per_image = bytes_per_image;

          auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
          cmd_cptex.type = WMTBlitCommandCopyFromBufferToTexture;
          cmd_cptex.src = buffer;
          cmd_cptex.src_offset = offset;
          cmd_cptex.bytes_per_row = bytes_per_row;
          cmd_cptex.bytes_per_image = bytes_per_image;
          cmd_cptex.size = {block_w, block_h, cmd.SrcSize.depth};
          cmd_cptex.dst = dst;
          cmd_cptex.slice = cmd.Dst.ArraySlice;
          cmd_cptex.level = cmd.Dst.MipLevel;
          cmd_cptex.origin = cmd.DstOrigin;
        });
      } else {
        UNREACHABLE
      }
    } else {
      UNREACHABLE
    }
  }

  void
  CopyTextureToCompressed(TextureCopyCommand &&cmd) {
    if (auto staging_dst = GetStagingResource(cmd.pDst, cmd.DstSubresource)) {
      UNIMPLEMENTED("copy texture: copy to compressed staging");
    } else if (auto dst = GetTexture(cmd.pDst)) {
      if (auto staging_src = GetStagingResource(cmd.pSrc, cmd.SrcSubresource)) {
        // copy from staging to default
        UNIMPLEMENTED("copy texture: from staging to compressed default");
      } else if (auto src = GetTexture(cmd.pSrc)) {
        // on-device copy
        SwitchToBlitEncoder(CommandBufferState::BlitEncoderActive);
        EmitOP([dst_ = std::move(dst), src_ = std::move(src), cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
          auto src = enc.access(src_, cmd.Src.MipLevel, cmd.Src.ArraySlice, ResourceAccess::Read);
          auto dst = enc.access(dst_, cmd.Dst.MipLevel, cmd.Dst.ArraySlice, ResourceAccess::Write);
          auto bytes_per_row = cmd.SrcSize.width * cmd.SrcFormat.BytesPerTexel;
          auto bytes_per_image = cmd.SrcSize.height * bytes_per_row;
          auto [buffer, offset] = enc.allocateTempBuffer(bytes_per_image * cmd.SrcSize.depth, 256);
          auto clamped_src_width = std::min(
              cmd.SrcSize.width << 2, std::max<uint32_t>(dst.width() >> cmd.Dst.MipLevel, 1u) - cmd.DstOrigin.x
          );
          auto clamped_src_height = std::min(
              cmd.SrcSize.height << 2, std::max<uint32_t>(dst.height() >> cmd.Dst.MipLevel, 1u) - cmd.DstOrigin.y
          );
          auto &cmd_cpbuf = enc.encodeBlitCommand<wmtcmd_blit_copy_from_texture_to_buffer>();
          cmd_cpbuf.type = WMTBlitCommandCopyFromTextureToBuffer;
          cmd_cpbuf.src = src;
          cmd_cpbuf.slice = cmd.Src.ArraySlice;
          cmd_cpbuf.level = cmd.Src.MipLevel;
          cmd_cpbuf.origin = cmd.SrcOrigin;
          cmd_cpbuf.size = cmd.SrcSize;
          cmd_cpbuf.dst = buffer;
          cmd_cpbuf.offset = offset;
          cmd_cpbuf.bytes_per_row = bytes_per_row;
          cmd_cpbuf.bytes_per_image = bytes_per_image;

          auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
          cmd_cptex.type = WMTBlitCommandCopyFromBufferToTexture;
          cmd_cptex.src = buffer;
          cmd_cptex.src_offset = offset;
          cmd_cptex.bytes_per_row = bytes_per_row;
          cmd_cptex.bytes_per_image = bytes_per_image;
          cmd_cptex.size = {clamped_src_width, clamped_src_height, cmd.SrcSize.depth};
          cmd_cptex.dst = dst;
          cmd_cptex.slice = cmd.Dst.ArraySlice;
          cmd_cptex.level = cmd.Dst.MipLevel;
          cmd_cptex.origin = cmd.DstOrigin;
        });
      } else {
        UNREACHABLE
      }
    } else {
      UNREACHABLE
    }
  }

  void
  UpdateTexture(
      TextureUpdateCommand &&cmd, const void *pSrcData, UINT SrcRowPitch, UINT SrcDepthPitch, UINT CopyFlags
  ) {
    if (cmd.Invalid)
      return;

    std::lock_guard<mutex_t> lock(mutex);

    if (auto dst = GetTexture(cmd.pDst)) {
      InvalidateDiscardedTexture(dst.ptr());
      auto bytes_per_depth_slice = cmd.EffectiveRows * cmd.EffectiveBytesPerRow;
      auto [staging_buffer, offset] = AllocateStagingBuffer(bytes_per_depth_slice * cmd.DstSize.depth, 16);
      if (cmd.EffectiveBytesPerRow == SrcRowPitch) {
        for (unsigned depthSlice = 0; depthSlice < cmd.DstSize.depth; depthSlice++) {
          auto dst_offset = offset + depthSlice * bytes_per_depth_slice;
          const char *src = ((const char *)pSrcData) + depthSlice * SrcDepthPitch;
          staging_buffer.updateContents(dst_offset, src, bytes_per_depth_slice);
        }
      } else {
        for (unsigned depthSlice = 0; depthSlice < cmd.DstSize.depth; depthSlice++) {
          for (unsigned row = 0; row < cmd.EffectiveRows; row++) {
            auto dst_offset = offset + row * cmd.EffectiveBytesPerRow + depthSlice * bytes_per_depth_slice;
            const char *src = ((const char *)pSrcData) + row * SrcRowPitch + depthSlice * SrcDepthPitch;
            staging_buffer.updateContents(dst_offset, src,  cmd.EffectiveBytesPerRow);
          }
        }
      }
      SwitchToBlitEncoder(CommandBufferState::UpdateBlitEncoderActive);
      EmitOP([staging_buffer, offset, dst = std::move(dst), cmd = std::move(cmd),
            bytes_per_depth_slice](ArgumentEncodingContext &enc) {
        auto texture = enc.access(dst, cmd.Dst.MipLevel, cmd.Dst.ArraySlice, ResourceAccess::Write);
        auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
        cmd_cptex.type = WMTBlitCommandCopyFromBufferToTexture;
        cmd_cptex.src = staging_buffer;
        cmd_cptex.src_offset = offset;
        cmd_cptex.bytes_per_row = cmd.EffectiveBytesPerRow;
        cmd_cptex.bytes_per_image = bytes_per_depth_slice;
        cmd_cptex.size = cmd.DstSize;
        cmd_cptex.dst = texture;
        cmd_cptex.slice = cmd.Dst.ArraySlice;
        cmd_cptex.level = cmd.Dst.MipLevel;
        cmd_cptex.origin = cmd.DstOrigin;
      });
    } else if (auto staging_dst = GetStagingResource(cmd.pDst, cmd.DstSubresource)) {
      // staging: ...
      UNIMPLEMENTED("update texture: staging");
    } else {
      UNREACHABLE
    }
  }

  void
  UpdateTexture(
      TextureUpdateCommand &&cmd, Rc<Buffer> &&src, UINT SrcRowPitch, UINT SrcDepthPitch
  ) {
    if (cmd.Invalid)
      return;

    std::lock_guard<mutex_t> lock(mutex);

    if (auto dst = GetTexture(cmd.pDst)) {

      SwitchToBlitEncoder(CommandBufferState::UpdateBlitEncoderActive);
      EmitOP([=, src = std::move(src), dst = std::move(dst), cmd = std::move(cmd)](ArgumentEncodingContext &enc) {
        auto [src_buffer, src_offset] = enc.access(src, 0, src->length(), ResourceAccess::Read);
        auto texture = enc.access(dst, cmd.Dst.MipLevel, cmd.Dst.ArraySlice, ResourceAccess::Write);
        auto &cmd_cptex = enc.encodeBlitCommand<wmtcmd_blit_copy_from_buffer_to_texture>();
        cmd_cptex.type = WMTBlitCommandCopyFromBufferToTexture;
        cmd_cptex.src = src_buffer->buffer();
        cmd_cptex.src_offset = src_offset;
        cmd_cptex.bytes_per_row = SrcRowPitch;
        cmd_cptex.bytes_per_image = SrcDepthPitch;
        cmd_cptex.size = cmd.DstSize;
        cmd_cptex.dst = texture;
        cmd_cptex.slice = cmd.Dst.ArraySlice;
        cmd_cptex.level = cmd.Dst.MipLevel;
        cmd_cptex.origin = cmd.DstOrigin;
      });
    }
  }

#pragma endregion

#pragma region CommandEncoder Maintain State

  bool promote_flush = false;

  /**
  Render pass can be invalidated by reasons:
  - render target changes (including depth stencil)
  All pass can be invalidated by reasons:
  - a encoder type switch
  - flush/present
  Return value indicates if a commit happens
  */
  bool
  InvalidateCurrentPass(bool defer_commit = false) {
    switch (cmdbuf_state) {
    case CommandBufferState::Idle:
      break;
    case CommandBufferState::RenderEncoderActive:
    case CommandBufferState::RenderPipelineReady:
    case CommandBufferState::TessellationRenderPipelineReady:
    case CommandBufferState::GeometryRenderPipelineReady: {
      // EmitCommand([](CommandChunk::context &ctx) {
      //   ctx.render_encoder->endEncoding();
      //   ctx.render_encoder = nullptr;
      //   ctx.dsv_planar_flags = 0;
      // });
      // vro_state.endEncoder();
      EmitST([](ArgumentEncodingContext& enc) {
        enc.endPass();
      });
      allocated_encoder_argbuf_size_ = nullptr;
      break;
    }
    case CommandBufferState::ComputeEncoderActive:
    case CommandBufferState::ComputePipelineReady:
      EmitST([](ArgumentEncodingContext& enc) {
        enc.endPass();
      });
      allocated_encoder_argbuf_size_ = nullptr;
      break;
    case CommandBufferState::UpdateBlitEncoderActive:
    case CommandBufferState::ReadbackBlitEncoderActive:
    case CommandBufferState::BlitEncoderActive:
      EmitST([](ArgumentEncodingContext& enc) {
        enc.endPass();
      });
      break;
    }

    cmdbuf_state = CommandBufferState::Idle;
    if (promote_flush && !defer_commit) {
      Commit();
      return true;
    }

    return false;
  }

  /**
  Render pipeline can be invalidate by reasons:
  - shader program changes
  - input layout changes (if using metal vertex descriptor)
  - blend state changes
  - tessellation state changes (not implemented yet)
  - (when layered rendering) input primitive topology changes
  -
  */
  void
  InvalidateRenderPipeline() {
    if (cmdbuf_state != CommandBufferState::RenderPipelineReady &&
        cmdbuf_state != CommandBufferState::TessellationRenderPipelineReady&&
        cmdbuf_state != CommandBufferState::GeometryRenderPipelineReady)
      return;
    previous_render_pipeline_state = cmdbuf_state;
    cmdbuf_state = CommandBufferState::RenderEncoderActive;
  }

  /**
  Compute pipeline can be invalidate by reasons:
  - shader program changes
  TODO: maybe we don't need this, since compute shader can be pre-compiled
  */
  void
  InvalidateComputePipeline() {
    if (cmdbuf_state != CommandBufferState::ComputePipelineReady)
      return;
    cmdbuf_state = CommandBufferState::ComputeEncoderActive;
  }

  void
  ClearRenderTargetView(D3D11RenderTargetView *pRenderTargetView, const FLOAT ColorRGBA[4]) {
    InvalidateCurrentPass();
    auto tex = pRenderTargetView->texture();
    if (tex)
      InvalidateDiscardedTexture(tex.ptr());
    auto clear_color = WMTClearColor{ColorRGBA[0], ColorRGBA[1], ColorRGBA[2], ColorRGBA[3]};
    auto &props = pRenderTargetView->description();

    EmitOP([texture = std::move(tex), view = pRenderTargetView->viewId(),
          clear_color = std::move(clear_color), array_length = props.RenderTargetArrayLength](ArgumentEncodingContext &enc) mutable {
      enc.clearColor(forward_rc(texture), view, array_length, clear_color);
    });
  }

  void
  ClearDepthStencilView(D3D11DepthStencilView *pDepthStencilView, UINT ClearFlags, FLOAT Depth, UINT8 Stencil) {
    if (ClearFlags == 0)
      return;
    InvalidateCurrentPass();
    auto tex = pDepthStencilView->texture();
    if (tex)
      InvalidateDiscardedTexture(tex.ptr());
    auto &props = pDepthStencilView->description();

    EmitOP([texture = std::move(tex), view = pDepthStencilView->viewId(),
          renamable = pDepthStencilView->renamable(), array_length = props.RenderTargetArrayLength,
          ClearFlags = ClearFlags & 0b11, Depth, Stencil](ArgumentEncodingContext &enc) mutable {
      if (renamable.ptr() && ClearFlags == DepthStencilPlanarFlags(texture->pixelFormat())) {
        texture->rename(renamable->getNext(enc.currentSeqId()));
      }
      enc.clearDepthStencil(forward_rc(texture), view, array_length, ClearFlags, Depth, Stencil);
    });
  }

  /**
  Switch to render encoder and set all states (expect for pipeline state)
  */
  bool
  SwitchToRenderEncoder() {
    if (cmdbuf_state == CommandBufferState::RenderPipelineReady)
      return true;
    if (cmdbuf_state == CommandBufferState::TessellationRenderPipelineReady)
      return true;
    if (cmdbuf_state == CommandBufferState::GeometryRenderPipelineReady)
      return true;
    if (cmdbuf_state == CommandBufferState::RenderEncoderActive)
      return true;
    InvalidateCurrentPass();

    // set dirty state
    state_.ShaderStages[PipelineStage::Vertex].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Vertex].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Vertex].SRVs.set_dirty();
    state_.ShaderStages[PipelineStage::Pixel].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Pixel].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Pixel].SRVs.set_dirty();
    state_.ShaderStages[PipelineStage::Hull].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Hull].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Hull].SRVs.set_dirty();
    state_.ShaderStages[PipelineStage::Domain].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Domain].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Domain].SRVs.set_dirty();
    state_.ShaderStages[PipelineStage::Geometry].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Geometry].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Geometry].SRVs.set_dirty();
    state_.InputAssembler.VertexBuffers.set_dirty();
    {
      if (state_.StreamOutput.Targets.any_bound())
        state_.StreamOutput.Targets.set_dirty();
    }
    state_.OutputMerger.UAVs.set_dirty();
    dirty_state.set(
        DirtyState::BlendFactorAndStencilRef, DirtyState::RasterizerState, DirtyState::DepthStencilState,
        DirtyState::Viewport, DirtyState::Scissors
    );

    // should assume: render target is properly set
    {
      /* Setup RenderCommandEncoder */
      struct RENDER_TARGET_STATE {
        Rc<Texture> Texture;
        uint64_t viewId;
        UINT RenderTargetIndex;
        UINT DepthPlane;
        WMTPixelFormat PixelFormat = WMTPixelFormatInvalid;
        bool Discard = false;
      };

      uint32_t effective_render_target = 0;
      // FIXME: is this value always valid?
      uint32_t render_target_array = state_.OutputMerger.ArrayLength;
      auto rtvs = AllocateCommandData<RENDER_TARGET_STATE>(state_.OutputMerger.NumRTVs);
      for (unsigned i = 0; i < state_.OutputMerger.NumRTVs; i++) {
        auto &rtv = state_.OutputMerger.RTVs[i];
        if (rtv) {
          auto props = rtv->description();
          auto tex = rtv->texture();
          const bool discard = tex && ConsumeDiscardedView(tex.ptr(), rtv->viewId());
          if (tex)
            InvalidateDiscardedTexture(tex.ptr());
          rtvs[i] = {std::move(tex), rtv->viewId(), i, props.DepthPlane, rtv->pixelFormat(), discard};
          D3D11_ASSERT(rtv->pixelFormat() != WMTPixelFormatInvalid);
          effective_render_target++;
        } else {
          rtvs[i].RenderTargetIndex = i;
        }
      }
      struct DEPTH_STENCIL_STATE {
        Rc<Texture> Texture{};
        uint64_t viewId{};
        WMTPixelFormat PixelFormat = WMTPixelFormatInvalid;
        unsigned ReadOnlyFlags{};
        bool Discard = false;
      };
      // auto &dsv = state_.OutputMerger.DSV;
      DEPTH_STENCIL_STATE dsv_info;
      uint32_t render_target_width = state_.OutputMerger.RenderTargetWidth;
      uint32_t render_target_height = state_.OutputMerger.RenderTargetHeight;
      bool uav_only = false;
      uint32_t sample_count = state_.OutputMerger.SampleCount;
      if (state_.OutputMerger.DSV) {
        dsv_info.Texture = state_.OutputMerger.DSV->texture();
        dsv_info.viewId = state_.OutputMerger.DSV->viewId();
        dsv_info.PixelFormat = state_.OutputMerger.DSV->pixelFormat();
        dsv_info.ReadOnlyFlags =  state_.OutputMerger.DSV->readonlyFlags();
        if (dsv_info.Texture) {
          dsv_info.Discard = ConsumeDiscardedView(dsv_info.Texture.ptr(), dsv_info.viewId);
          InvalidateDiscardedTexture(dsv_info.Texture.ptr());
        }
      } else if (effective_render_target == 0) {
        if (!state_.OutputMerger.UAVs.any_bound()) {
          DEBUG("No rendering attachment or uav is bounded");
          return false;
        }
        D3D11_ASSERT(state_.Rasterizer.NumViewports);
        IMTLD3D11RasterizerState *state =
            state_.Rasterizer.RasterizerState ? state_.Rasterizer.RasterizerState : default_rasterizer_state;
        auto &viewport = state_.Rasterizer.viewports[0];
        render_target_width = viewport.Width;
        render_target_height = viewport.Height;
        sample_count = state->UAVOnlySampleCount();
        if (!(render_target_width && render_target_height)) {
          ERR("uav only rendering is enabled but viewport is empty");
          return false;
        }
        uav_only = true;
      }

      auto allocated_encoder_argbuf_size = std::make_unique<uint64_t>(0);
      allocated_encoder_argbuf_size_ = allocated_encoder_argbuf_size.get();

      EmitST([rtvs = std::move(rtvs), dsv = std::move(dsv_info), effective_render_target, uav_only,
            render_target_height, render_target_width, sample_count,
            render_target_array, encoder_argbuf_size = std::move(allocated_encoder_argbuf_size)](ArgumentEncodingContext &ctx) {
        auto pool = WMT::MakeAutoreleasePool();
        uint32_t dsv_planar_flags = DepthStencilPlanarFlags(dsv.PixelFormat);
        auto& info = *ctx.startRenderPass(dsv_planar_flags, dsv.ReadOnlyFlags, rtvs.size(), *encoder_argbuf_size.get());

        for (auto &rtv : rtvs.span()) {
          if (rtv.PixelFormat == WMTPixelFormatInvalid) {
            continue;
          }
          auto &color = info.colors[rtv.RenderTargetIndex];
          color.attachment = ctx.access<PipelineStage::Pixel>(rtv.Texture, rtv.viewId, ResourceAccess::ReadWrite);
          color.depth_plane = rtv.DepthPlane;
          color.load_action = rtv.Discard ? WMTLoadActionDontCare : WMTLoadActionLoad;
          color.store_action = WMTStoreActionStore;
          info.tile_barrier_pso_key.color_formats[rtv.RenderTargetIndex] = rtv.PixelFormat;
        };

        if (dsv.Texture.ptr()) {
          auto access_flag = ResourceAccess::Read;
          // TODO: ...should know more about store behavior (e.g. DiscardView)
          if (dsv_planar_flags & 1) {
            auto &depth = info.depth;
            depth.attachment = ctx.access<PipelineStage::Pixel>(dsv.Texture, dsv.viewId, access_flag);
            depth.load_action = (dsv.Discard && !(dsv.ReadOnlyFlags & 1)) ? WMTLoadActionDontCare : WMTLoadActionLoad;
            depth.store_action = WMTStoreActionStore;
          }

          if (dsv_planar_flags & 2) {
            auto &stencil = info.stencil;
            stencil.attachment = ctx.access<PipelineStage::Pixel>(dsv.Texture, dsv.viewId, access_flag);
            stencil.load_action = (dsv.Discard && !(dsv.ReadOnlyFlags & 2)) ? WMTLoadActionDontCare : WMTLoadActionLoad;
            stencil.store_action = WMTStoreActionStore;
          }
        }
        if (effective_render_target == 0) {
          if (uav_only) {
            info.default_raster_sample_count = sample_count;
          }
        }

        info.render_target_height = render_target_height;
        info.render_target_width = render_target_width;
        info.render_target_array_length = render_target_array;
        info.tile_barrier_pso_key.raster_sample_count = sample_count;
      });
    }

    cmdbuf_state = CommandBufferState::RenderEncoderActive;
    previous_render_pipeline_state = cmdbuf_state;
    return true;
  }

  // Join the open ordinary render pass. An object or mesh pass cannot take
  // this draw; attachment changes already end the pass in OMSetRenderTargets.
  bool
  OpenMSCRenderPass() {
    if (cmdbuf_state == CommandBufferState::TessellationRenderPipelineReady ||
        cmdbuf_state == CommandBufferState::GeometryRenderPipelineReady)
      InvalidateCurrentPass();
    return SwitchToRenderEncoder();
  }

  // The draw bound its own pipeline and buffer slots. The next translated
  // draw has to bind them again.
  void
  MSCDrawOverwrotePipeline() {
    cmdbuf_state = CommandBufferState::RenderEncoderActive;
    state_.InputAssembler.VertexBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Vertex].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Vertex].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Vertex].SRVs.set_dirty();
    state_.ShaderStages[PipelineStage::Pixel].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Pixel].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Pixel].SRVs.set_dirty();
    dirty_state.set(
        DirtyState::BlendFactorAndStencilRef, DirtyState::RasterizerState, DirtyState::DepthStencilState,
        DirtyState::Viewport, DirtyState::Scissors
    );
  }

  /**
  Switch to blit encoder
  */
  void
  SwitchToBlitEncoder(CommandBufferState BlitKind) {
    if (cmdbuf_state == BlitKind)
      return;

    /**
    Don't flush if it's a readback/upload blit pass
     */
    InvalidateCurrentPass(BlitKind != CommandBufferState::BlitEncoderActive);

    EmitST([](ArgumentEncodingContext &enc) { enc.startBlitPass(); });

    cmdbuf_state = BlitKind;
  }

  /**
  Switch to compute encoder and set all states (expect for pipeline state)
  */
  void
  SwitchToComputeEncoder() {
    if (cmdbuf_state == CommandBufferState::ComputePipelineReady)
      return;
    if (cmdbuf_state == CommandBufferState::ComputeEncoderActive)
      return;
    InvalidateCurrentPass();

    // set dirty state
    state_.ShaderStages[PipelineStage::Compute].ConstantBuffers.set_dirty();
    state_.ShaderStages[PipelineStage::Compute].Samplers.set_dirty();
    state_.ShaderStages[PipelineStage::Compute].SRVs.set_dirty();
    state_.ComputeStageUAV.UAVs.set_dirty();

    auto allocated_encoder_argbuf_size = std::make_unique<uint64_t>(0);
    allocated_encoder_argbuf_size_ = allocated_encoder_argbuf_size.get();

    EmitST([encoder_argbuf_size = std::move(allocated_encoder_argbuf_size)](
               ArgumentEncodingContext &enc) {
      enc.startComputePass(*encoder_argbuf_size.get());
    });

    cmdbuf_state = CommandBufferState::ComputeEncoderActive;
  }

  template <PipelineStage Type>
  ManagedShader
  GetManagedShader() {
    auto ptr = state_.ShaderStages[Type].Shader.ptr();
    return ptr ? ptr->GetManagedShader() : nullptr;
  };

  template <bool IndexedDraw>
  void
  InitializeGraphicsPipelineDesc(MTL_GRAPHICS_PIPELINE_DESC &Desc) {
    // TODO: reduce branching
    auto PS = GetManagedShader<PipelineStage::Pixel>();
    auto GS = GetManagedShader<PipelineStage::Geometry>();
    Desc.VertexShader = GetManagedShader<PipelineStage::Vertex>();
    Desc.PixelShader = PS;
    // FIXME: ensure valid state: hull and domain shader none or both are bound
    Desc.HullShader = GetManagedShader<PipelineStage::Hull>();
    Desc.DomainShader = GetManagedShader<PipelineStage::Domain>();
    Desc.GeometryShader = GetManagedShader<PipelineStage::Geometry>();
    if (state_.InputAssembler.InputLayout) {
      Desc.InputLayout = state_.InputAssembler.InputLayout->GetManagedInputLayout();
    } else {
      Desc.InputLayout = nullptr;
    }
    auto so_layout = com_cast<IMTLD3D11StreamOutputLayout>(state_.ShaderStages[PipelineStage::Geometry].Shader.ptr());
    if (unlikely(so_layout)) {
      Desc.SOLayout = so_layout.ptr();
    } else {
      Desc.SOLayout = nullptr;
    }
    Desc.NumColorAttachments = state_.OutputMerger.NumRTVs;
    for (unsigned i = 0; i < ARRAYSIZE(state_.OutputMerger.RTVs); i++) {
      auto &rtv = state_.OutputMerger.RTVs[i];
      if (rtv && i < Desc.NumColorAttachments) {
        Desc.ColorAttachmentFormats[i] = state_.OutputMerger.RTVs[i]->pixelFormat();
      } else {
        Desc.ColorAttachmentFormats[i] = WMTPixelFormatInvalid;
      }
    }
    Desc.BlendState = state_.OutputMerger.BlendState ? state_.OutputMerger.BlendState : default_blend_state;
    Desc.DepthStencilFormat =
        state_.OutputMerger.DSV ? state_.OutputMerger.DSV->pixelFormat() : WMTPixelFormatInvalid;
    Desc.TopologyClass = to_metal_primitive_topology(state_.InputAssembler.Topology);
    bool ds_enabled =
        (state_.OutputMerger.DepthStencilState ? state_.OutputMerger.DepthStencilState : default_depth_stencil_state)
            ->IsEnabled();
    // FIXME: corner case: DSV is not bound or missing planar
    Desc.RasterizationEnabled =
        (PS || ds_enabled) && (!Desc.SOLayout || Desc.SOLayout->RasterizedStream() != D3D11_SO_NO_RASTERIZED_STREAM);
    if (!Desc.RasterizationEnabled)
      Desc.PixelShader = nullptr; // Even rasterization is disabled, Metal still checks if VS-PS signatures match.
    Desc.SampleMask = state_.OutputMerger.SampleMask;
    Desc.GSPassthrough = GS ? GS->reflection().GeometryShader.GSPassThrough : ~0u;
    if (unlikely(Desc.GSPassthrough == ~0u && Desc.GeometryShader != nullptr)) {
      Desc.GSStripTopology = is_strip_topology(state_.InputAssembler.Topology);
    } else {
      Desc.GSStripTopology = false;
    }
    if constexpr (IndexedDraw) {
      Desc.IndexBufferFormat = state_.InputAssembler.IndexBufferFormat == DXGI_FORMAT_R32_UINT
                                   ? SM50_INDEX_BUFFER_FORMAT_UINT32
                                   : SM50_INDEX_BUFFER_FORMAT_UINT16;
    } else {
      Desc.IndexBufferFormat = SM50_INDEX_BUFFER_FORMAT_NONE;
    }
    Desc.SampleCount = state_.OutputMerger.SampleCount;
  }

  template <bool IndexedDraw>
  DrawCallStatus
  FinalizeTessellationRenderPipeline() {
    if (cmdbuf_state == CommandBufferState::TessellationRenderPipelineReady)
      return DrawCallStatus::Tessellation;
    auto HS = GetManagedShader<PipelineStage::Hull>();
    if (!HS) {
      return DrawCallStatus::Invalid;
    }
    switch (HS->reflection().Tessellator.OutputPrimitive) {
    case MTL_TESSELLATOR_OUTPUT_LINE:
      EmitST([](ArgumentEncodingContext &enc) {
        enc.setCompatibilityFlag(FeatureCompatibility::UnsupportedTessellationOutputPrimitive);
      });
      return DrawCallStatus::Invalid;
    case MTL_TESSELLATOR_OUTPUT_POINT:
      EmitST([](ArgumentEncodingContext &enc) {
        enc.setCompatibilityFlag(FeatureCompatibility::UnsupportedTessellationOutputPrimitive);
      });
      return DrawCallStatus::Invalid;
    default:
      break;
    }
    if (!state_.ShaderStages[PipelineStage::Domain].Shader) {
      return DrawCallStatus::Invalid;
    }
    auto GS = GetManagedShader<PipelineStage::Geometry>();
    if (GS && GS->reflection().GeometryShader.GSPassThrough == ~0u) {
      EmitST([](ArgumentEncodingContext &enc) {
        enc.setCompatibilityFlag(FeatureCompatibility::UnsupportedGeometryTessellationDraw);
      });
      return DrawCallStatus::Invalid;
    }

    if (!SwitchToRenderEncoder()) {
      return DrawCallStatus::Invalid;
    }

    MTLCompiledTessellationMeshPipeline *pipeline;

    MTL_GRAPHICS_PIPELINE_DESC pipelineDesc;
    InitializeGraphicsPipelineDesc<IndexedDraw>(pipelineDesc);

    if (FAILED(device->CreateTessellationMeshPipeline(&pipelineDesc, &pipeline))) {
      return DrawCallStatus::Invalid;
    }

    EmitST([pso = std::move(pipeline)](ArgumentEncodingContext &enc) {
      auto render_encoder = enc.currentRenderEncoder();
      render_encoder->use_tessellation = 1;
      MTL_COMPILED_TESSELLATION_MESH_PIPELINE GraphicsPipeline{};
      pso->GetPipeline(&GraphicsPipeline); // may block
      enc.tess_num_output_control_point_element = GraphicsPipeline.NumControlPointOutputElement;
      enc.tess_threads_per_patch = GraphicsPipeline.ThreadsPerPatch;
      if (!GraphicsPipeline.PipelineState) {
        render_encoder->pso_invalid = true;
        return;
      }
      render_encoder->pso_invalid = false;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setpso>();
      cmd.type = WMTRenderCommandSetPSO;
      cmd.pso = GraphicsPipeline.PipelineState;
      render_encoder->last_pso = GraphicsPipeline.PipelineState;
    });

    cmdbuf_state = CommandBufferState::TessellationRenderPipelineReady;

    if (previous_render_pipeline_state != CommandBufferState::TessellationRenderPipelineReady) {
      state_.InputAssembler.VertexBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].ConstantBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].SRVs.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].Samplers.set_dirty();
      state_.ShaderStages[PipelineStage::Hull].ConstantBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Hull].SRVs.set_dirty();
      state_.ShaderStages[PipelineStage::Hull].Samplers.set_dirty();
      state_.ShaderStages[PipelineStage::Domain].ConstantBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Domain].SRVs.set_dirty();
      state_.ShaderStages[PipelineStage::Domain].Samplers.set_dirty();
      previous_render_pipeline_state = CommandBufferState::TessellationRenderPipelineReady;
    }

    return DrawCallStatus::Tessellation;
  }

  template <bool IndexedDraw>
  DrawCallStatus
  FinalizeGeometryRenderPipeline() {
    if (cmdbuf_state == CommandBufferState::GeometryRenderPipelineReady)
      return DrawCallStatus::Geometry;
    if (!SwitchToRenderEncoder()) {
      return DrawCallStatus::Invalid;
    }

    MTLCompiledGeometryPipeline *pipeline;

    MTL_GRAPHICS_PIPELINE_DESC pipelineDesc;
    InitializeGraphicsPipelineDesc<IndexedDraw>(pipelineDesc);
    device->CreateGeometryPipeline(&pipelineDesc, &pipeline);
    EmitST([pso = std::move(pipeline)](ArgumentEncodingContext& enc) {
      auto render_encoder = enc.currentRenderEncoder();
      render_encoder->use_geometry = 1;
      MTL_COMPILED_GRAPHICS_PIPELINE GraphicsPipeline{};
      pso->GetPipeline(&GraphicsPipeline); // may block
      if (!GraphicsPipeline.PipelineState) {
        render_encoder->pso_invalid = true;
        return;
      }
      render_encoder->pso_invalid = false;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setpso>();
      cmd.type = WMTRenderCommandSetPSO;
      cmd.pso = GraphicsPipeline.PipelineState;
      render_encoder->last_pso = GraphicsPipeline.PipelineState;
    });

    cmdbuf_state = CommandBufferState::GeometryRenderPipelineReady;

    if (previous_render_pipeline_state != CommandBufferState::GeometryRenderPipelineReady) {
      state_.InputAssembler.VertexBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].ConstantBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].SRVs.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].Samplers.set_dirty();
      state_.ShaderStages[PipelineStage::Geometry].ConstantBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Geometry].SRVs.set_dirty();
      state_.ShaderStages[PipelineStage::Geometry].Samplers.set_dirty();
      previous_render_pipeline_state = CommandBufferState::GeometryRenderPipelineReady;
    }

    return DrawCallStatus::Geometry;
  }

  /**
  Assume we have all things needed to build PSO
  If the current encoder is not a render encoder, switch to it.
  */
  template <bool IndexedDraw>
  DrawCallStatus
  FinalizeCurrentRenderPipeline() {
    if (state_.ShaderStages[PipelineStage::Hull].Shader) {
      return FinalizeTessellationRenderPipeline<IndexedDraw>();
    }
    if (cmdbuf_state == CommandBufferState::RenderPipelineReady)
      return DrawCallStatus::Ordinary;
    auto GS = GetManagedShader<PipelineStage::Geometry>();
    if (GS) {
      if (GS->reflection().GeometryShader.GSPassThrough == ~0u) {
        return FinalizeGeometryRenderPipeline<IndexedDraw>();
      }
    }

    if (!SwitchToRenderEncoder()) {
      return DrawCallStatus::Invalid;
    }

    MTLCompiledGraphicsPipeline *pipeline;

    MTL_GRAPHICS_PIPELINE_DESC pipelineDesc;
    InitializeGraphicsPipelineDesc<IndexedDraw>(pipelineDesc);

    device->CreateGraphicsPipeline(&pipelineDesc, &pipeline);
    EmitST([pso = std::move(pipeline)](ArgumentEncodingContext& enc) {
      MTL_COMPILED_GRAPHICS_PIPELINE GraphicsPipeline{};
      pso->GetPipeline(&GraphicsPipeline); // may block
      if (!GraphicsPipeline.PipelineState) {
        enc.currentRenderEncoder()->pso_invalid = true;
        return;
      }
      enc.currentRenderEncoder()->pso_invalid = false;
      auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setpso>();
      cmd.type = WMTRenderCommandSetPSO;
      cmd.pso = GraphicsPipeline.PipelineState;
      enc.currentRenderEncoder()->last_pso = GraphicsPipeline.PipelineState;
    });

    cmdbuf_state = CommandBufferState::RenderPipelineReady;

    if (previous_render_pipeline_state != CommandBufferState::RenderPipelineReady) {
      state_.InputAssembler.VertexBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].ConstantBuffers.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].SRVs.set_dirty();
      state_.ShaderStages[PipelineStage::Vertex].Samplers.set_dirty();
      previous_render_pipeline_state = CommandBufferState::RenderPipelineReady;
    }

    return DrawCallStatus::Ordinary;
  }

  template <bool IndexedDraw>
  DrawCallStatus
  PreDraw() {
    DrawCallStatus status;
    if constexpr (IndexedDraw) {
      if (!state_.InputAssembler.IndexBuffer)
        return DrawCallStatus::Invalid;
    }
    if (status = FinalizeCurrentRenderPipeline<IndexedDraw>(); status == DrawCallStatus::Invalid) {
      return status;
    }
    UpdateVertexBuffer();
    UpdateSOTargets();
    if (dirty_state.any(DirtyState::DepthStencilState)) {
      IMTLD3D11DepthStencilState *state =
          state_.OutputMerger.DepthStencilState ? state_.OutputMerger.DepthStencilState : default_depth_stencil_state;
      EmitST([state, stencil_ref = state_.OutputMerger.StencilRef](ArgumentEncodingContext& enc) {
        auto encoder = enc.currentRenderEncoder();
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setdsso>();
        cmd.type = WMTRenderCommandSetDSSO;
        cmd.dsso = state->GetDepthStencilState(encoder->dsv_planar_flags);
        cmd.stencil_ref = stencil_ref;
      });
    }
    if (dirty_state.any(DirtyState::RasterizerState)) {
      IMTLD3D11RasterizerState *state =
          state_.Rasterizer.RasterizerState ? state_.Rasterizer.RasterizerState : default_rasterizer_state;
      EmitST([state](ArgumentEncodingContext& enc) {
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setrasterizerstate>();
        cmd.type = WMTRenderCommandSetRasterizerState;
        state->SetupRasterizerState(cmd);
      });
    }
    if (dirty_state.any(DirtyState::BlendFactorAndStencilRef)) {
      EmitST([r = state_.OutputMerger.BlendFactor[0], g = state_.OutputMerger.BlendFactor[1],
            b = state_.OutputMerger.BlendFactor[2], a = state_.OutputMerger.BlendFactor[3],
            stencil_ref = state_.OutputMerger.StencilRef](ArgumentEncodingContext &enc) {
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setblendcolor>();
        cmd.type = WMTRenderCommandSetBlendFactorAndStencilRef;
        cmd.red = r;
        cmd.green = g;
        cmd.blue = b;
        cmd.alpha = a;
        cmd.stencil_ref = stencil_ref;
      });
    }
    IMTLD3D11RasterizerState *current_rs =
        state_.Rasterizer.RasterizerState ? state_.Rasterizer.RasterizerState : default_rasterizer_state;
    bool allow_scissor = current_rs->IsScissorEnabled();
    if (dirty_state.any(DirtyState::Viewport)) {
      auto viewports = AllocateCommandData<WMTViewport>(state_.Rasterizer.NumViewports);
      for (unsigned i = 0; i < state_.Rasterizer.NumViewports; i++) {
        auto &d3dViewport = state_.Rasterizer.viewports[i];
        viewports[i] = {d3dViewport.TopLeftX, d3dViewport.TopLeftY, d3dViewport.Width,
                        d3dViewport.Height,   d3dViewport.MinDepth, d3dViewport.MaxDepth};
      }
      EmitST([viewports = std::move(viewports)](ArgumentEncodingContext& enc) {
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setviewports>();
        cmd.type = WMTRenderCommandSetViewports;
        cmd.viewports.set(viewports.data());
        cmd.viewport_count = viewports.size();
      });
    }
    if (dirty_state.any(DirtyState::Scissors)) {
      auto render_target_width = state_.OutputMerger.RenderTargetWidth == 0
                                     ? (UINT)state_.Rasterizer.viewports[0].Width
                                     : state_.OutputMerger.RenderTargetWidth;
      auto render_target_height = state_.OutputMerger.RenderTargetHeight == 0
                                      ? (UINT)state_.Rasterizer.viewports[0].Height
                                      : state_.OutputMerger.RenderTargetHeight;
      auto scissors = AllocateCommandData<WMTScissorRect>(state_.Rasterizer.NumViewports);
      for (unsigned i = 0; i < state_.Rasterizer.NumViewports; i++) {
        if (allow_scissor) {
          if (i < state_.Rasterizer.NumScissorRects) {
            auto &d3d_rect = state_.Rasterizer.scissor_rects[i];
            LONG left = std::clamp(d3d_rect.left, (LONG)0, (LONG)render_target_width);
            LONG top = std::clamp(d3d_rect.top, (LONG)0, (LONG)render_target_height);
            LONG right = std::clamp(d3d_rect.right, left, (LONG)render_target_width);
            LONG bottom = std::clamp(d3d_rect.bottom, top, (LONG)render_target_height);
            scissors[i] = {uint32_t(left), uint32_t(top), uint32_t(right - left), uint32_t(bottom - top)};
          } else {
            scissors[i] = {0, 0, 0, 0};
          }
        } else {
          scissors[i] = {0, 0, render_target_width, render_target_height};
        }
      }
      EmitST([scissors = std::move(scissors)](ArgumentEncodingContext& enc) {
        auto &cmd = enc.encodeRenderCommand<wmtcmd_render_setscissorrects>();
        cmd.type = WMTRenderCommandSetScissorRects;
        cmd.scissor_rects.set(scissors.data());
        cmd.rect_count = scissors.size();
      });
    }
    dirty_state.clrAll();
    InvalidateBoundUAVs(state_.OutputMerger.UAVs);
    if (cmdbuf_state == CommandBufferState::TessellationRenderPipelineReady) {
      UploadShaderStageResourceBinding<PipelineStage::Vertex, PipelineKind::Tessellation>();
      UploadShaderStageResourceBinding<PipelineStage::Pixel, PipelineKind::Tessellation>();
      UploadShaderStageResourceBinding<PipelineStage::Hull, PipelineKind::Tessellation>();
      UploadShaderStageResourceBinding<PipelineStage::Domain, PipelineKind::Tessellation>();
    } else if (cmdbuf_state == CommandBufferState::GeometryRenderPipelineReady) {
      UploadShaderStageResourceBinding<PipelineStage::Vertex, PipelineKind::Geometry>();
      UploadShaderStageResourceBinding<PipelineStage::Pixel, PipelineKind::Geometry>();
      UploadShaderStageResourceBinding<PipelineStage::Geometry, PipelineKind::Geometry>();
    } else {
      UploadShaderStageResourceBinding<PipelineStage::Vertex, PipelineKind::Ordinary>();
      UploadShaderStageResourceBinding<PipelineStage::Pixel, PipelineKind::Ordinary>();
    }
    return status;
  }

  /**
  Assume we have all things needed to build PSO
  If the current encoder is not a compute encoder, switch to it.
  */
  bool
  FinalizeCurrentComputePipeline() {
    if (cmdbuf_state == CommandBufferState::ComputePipelineReady)
      return true;

    SwitchToComputeEncoder();

    auto CS = GetManagedShader<PipelineStage::Compute>();

    if (!CS) {
      ERR("Shader not found?");
      return false;
    }
    MTLCompiledComputePipeline *pipeline;
    MTL_COMPUTE_PIPELINE_DESC desc{CS};
    device->CreateComputePipeline(&desc, &pipeline);

    EmitST([pso = std::move(pipeline),
            tg_size = WMTSize{CS->reflection().ThreadgroupSize[0],
                              CS->reflection().ThreadgroupSize[1],
                              CS->reflection().ThreadgroupSize[2]}](
               ArgumentEncodingContext &enc) {
      MTL_COMPILED_COMPUTE_PIPELINE ComputePipeline;
      pso->GetPipeline(&ComputePipeline); // may block
      if (!ComputePipeline.PipelineState)
        return;
      auto &cmd = enc.encodeComputeCommand<wmtcmd_compute_setpso>();
      cmd.type = WMTComputeCommandSetPSO;
      cmd.pso = ComputePipeline.PipelineState;
      cmd.threadgroup_size = tg_size;
    });

    cmdbuf_state = CommandBufferState::ComputePipelineReady;
    return true;
  }

  bool
  PreDispatch() {
    if (!FinalizeCurrentComputePipeline()) {
      return false;
    }
    InvalidateBoundUAVs(state_.ComputeStageUAV.UAVs);
    UploadShaderStageResourceBinding<PipelineStage::Compute, PipelineKind::Ordinary>();
    return true;
  }

  void
  UpdateSOTargets() {
    if (!state_.ShaderStages[PipelineStage::Geometry].Shader)
      return;
    if (!state_.StreamOutput.Targets.any_dirty())
      return;

    auto offset = PreAllocateArgumentBuffer(16 /* size of two pointer */ * kStreamOutputSlots, 32);

    if (cmdbuf_state == CommandBufferState::RenderPipelineReady)
      EmitST([=](ArgumentEncodingContext &enc) { enc.encodeStreamOutputBuffers<PipelineKind::Ordinary>(offset); });
    else if (cmdbuf_state == CommandBufferState::TessellationRenderPipelineReady)
      EmitST([=](ArgumentEncodingContext &enc) { enc.encodeStreamOutputBuffers<PipelineKind::Tessellation>(offset); });
    else if (cmdbuf_state == CommandBufferState::GeometryRenderPipelineReady)
      EmitST([=](ArgumentEncodingContext &enc) { enc.encodeStreamOutputBuffers<PipelineKind::Geometry>(offset); });

    state_.StreamOutput.Targets.clear_dirty();
  }

  template <PipelineStage Stage>
  void RestoreEncodingContextStageState() {
      auto &ShaderStage = state_.ShaderStages[Stage];
      for (const auto &[slot, entry] : ShaderStage.ConstantBuffers) {
        EmitST([=, buffer = entry.Buffer->buffer(), offset = entry.FirstConstant << 4](ArgumentEncodingContext &enc
             ) mutable { enc.bindConstantBuffer<Stage>(slot, offset, forward_rc(buffer)); });
      }
      for (const auto &[slot, entry] : ShaderStage.Samplers) {
        EmitST([=, sampler = entry.Sampler->sampler()](ArgumentEncodingContext &enc) mutable {
          enc.bindSampler<Stage>(slot, forward_rc(sampler));
        });
      }
      for (const auto &[slot, entry] : ShaderStage.SRVs) {
        auto pView = entry.SRV.ptr();
        if (auto buffer = pView->buffer()) {
          EmitST([=, buffer = std::move(buffer), viewId = pView->viewId(),
                slice = pView->bufferSlice()](ArgumentEncodingContext &enc) mutable {
            enc.bindBuffer<Stage>(slot, forward_rc(buffer), viewId, slice);
          });
        } else {
          EmitST([=, texture = pView->texture(), viewId = pView->viewId()](ArgumentEncodingContext &enc) mutable {
            enc.bindTexture<Stage>(slot, forward_rc(texture), viewId);
          });
        }
      }
  }

  void
  RestoreEncodingContextState() {
    for (const auto &[slot, element] : state_.InputAssembler.VertexBuffers) {
      EmitST([=, buffer = element.Buffer->buffer(), offset = element.Offset,
            stride = element.Stride](ArgumentEncodingContext &enc) mutable {
        enc.bindVertexBuffer(slot, offset, stride, forward_rc(buffer));
      });
    }

    if (state_.InputAssembler.IndexBuffer) {
      EmitST([buffer = state_.InputAssembler.IndexBuffer->buffer()](ArgumentEncodingContext &enc) mutable {
        enc.bindIndexBuffer(forward_rc(buffer));
      });
    }

    {
      RestoreEncodingContextStageState<PipelineStage::Vertex>();
      RestoreEncodingContextStageState<PipelineStage::Pixel>();
      RestoreEncodingContextStageState<PipelineStage::Geometry>();
      RestoreEncodingContextStageState<PipelineStage::Hull>();
      RestoreEncodingContextStageState<PipelineStage::Domain>();
      RestoreEncodingContextStageState<PipelineStage::Compute>();
    }

    for (const auto &[slot, entry] : state_.OutputMerger.UAVs) {
      auto pUAV = entry.View.ptr();
      if (auto buffer = pUAV->buffer()) {
        EmitST([=, buffer = std::move(buffer), viewId = pUAV->viewId(), counter = pUAV->counter(),
              slice = pUAV->bufferSlice()](ArgumentEncodingContext &enc) mutable {
          enc.bindOutputBuffer<PipelineStage::Pixel>(slot, forward_rc(buffer), viewId, forward_rc(counter), slice);
        });
      } else {
        EmitST([=, texture = pUAV->texture(), viewId = pUAV->viewId()](ArgumentEncodingContext &enc) mutable {
          enc.bindOutputTexture<PipelineStage::Pixel>(slot, forward_rc(texture), viewId);
        });
      }
    }
    for (const auto &[slot, entry] : state_.ComputeStageUAV.UAVs) {
      auto pUAV = entry.View.ptr();
      if (auto buffer = pUAV->buffer()) {
        EmitST([=, buffer = std::move(buffer), viewId = pUAV->viewId(), counter = pUAV->counter(),
              slice = pUAV->bufferSlice()](ArgumentEncodingContext &enc) mutable {
          enc.bindOutputBuffer<PipelineStage::Compute>(slot, forward_rc(buffer), viewId, forward_rc(counter), slice);
        });
      } else {
        EmitST([=, texture = pUAV->texture(), viewId = pUAV->viewId()](ArgumentEncodingContext &enc) mutable {
          enc.bindOutputTexture<PipelineStage::Compute>(slot, forward_rc(texture), viewId);
        });
      }
    }
  }

  void ResetEncodingContextState() {
    InvalidateCurrentPass(true);
    discarded_views_.clear();
    // TODO: optimize by clearing only bound resource
    EmitST([](ArgumentEncodingContext& enc) {
      enc.clearState();
    });
  }

  void ResetD3D11ContextState() {
    state_ = {};
  }

protected:
  MTLD3D11Device *device;
  CommandBufferState cmdbuf_state = CommandBufferState::Idle;
  CommandBufferState previous_render_pipeline_state = CommandBufferState::Idle;
  ContextInternalState &ctx_state;
  ContextInternalState::device_mutex_t &mutex;

  IMTLD3D11RasterizerState *default_rasterizer_state;
  IMTLD3D11DepthStencilState *default_depth_stencil_state;
  IMTLD3D11BlendState *default_blend_state;

public:
  enum class DirtyState {
    DepthStencilState,
    RasterizerState,
    BlendFactorAndStencilRef,
    Viewport,
    Scissors,
  };

  Flags<DirtyState> dirty_state = 0;

#pragma endregion

protected:
  struct DiscardedViewEntry {
    Rc<Texture> texture;
    uint64_t view_id;
  };

  void MarkViewDiscarded(const Rc<Texture> &texture, uint64_t view_id) {
    for (const auto &entry : discarded_views_) {
      if (entry.texture.ptr() == texture.ptr() && entry.view_id == view_id)
        return;
    }
    discarded_views_.push_back({texture, view_id});
  }

  bool ConsumeDiscardedView(const Texture *texture, uint64_t view_id) {
    for (size_t i = 0; i < discarded_views_.size(); i++) {
      if (discarded_views_[i].texture.ptr() == texture && discarded_views_[i].view_id == view_id) {
        discarded_views_[i] = std::move(discarded_views_.back());
        discarded_views_.pop_back();
        return true;
      }
    }
    return false;
  }

  void InvalidateDiscardedTexture(const Texture *texture) {
    for (size_t i = 0; i < discarded_views_.size();) {
      if (discarded_views_[i].texture.ptr() == texture) {
        discarded_views_[i] = std::move(discarded_views_.back());
        discarded_views_.pop_back();
      } else {
        i++;
      }
    }
  }

  void InvalidateBoundUAVs(UAVBindingSet &uavs) {
    if (discarded_views_.empty() || !uavs.any_bound())
      return;
    for (unsigned i = 0; i < 64; i++) {
      if (uavs.test_bound(i)) {
        if (auto tex = uavs[i].View->texture())
          InvalidateDiscardedTexture(tex.ptr());
      }
    }
  }

  D3D11ContextState state_;
  std::vector<DiscardedViewEntry> discarded_views_;
  D3D11UserDefinedAnnotation annotation_;
  std::unordered_map<const WCHAR *, obj_handle_t> debug_labels_;
  MTLD3D11ContextExt<ContextInternalState> ext_;
  uint64_t max_object_threadgroups_;

public:
  MTLD3D11DeviceContextImplBase(MTLD3D11Device *pDevice, ContextInternalState &ctx_state, ContextInternalState::device_mutex_t &mutex) :
      MTLD3D11DeviceChild(pDevice),
      device(pDevice),
      ctx_state(ctx_state),
      mutex(mutex),
      state_(),
      annotation_(this),
      ext_(this) {
    pDevice->CreateRasterizerState2(&kDefaultRasterizerDesc, (ID3D11RasterizerState2 **)&default_rasterizer_state);
    pDevice->CreateBlendState1(&kDefaultBlendDesc, (ID3D11BlendState1 **)&default_blend_state);
    pDevice->CreateDepthStencilState(
        &kDefaultDepthStencilDesc, (ID3D11DepthStencilState **)&default_depth_stencil_state
    );
    /* we don't need the extra reference as they are always valid */
    default_rasterizer_state->Release();
    default_blend_state->Release();
    default_depth_stencil_state->Release();

    max_object_threadgroups_ = m_parent->GetDXMTDevice().maxObjectThreadgroups();
  }
};

template <typename ContextInternalState>
class MTLD3D11ContextExt : public IMTLD3D11ContextExt5 {
  class CachedTemporalScaler {
  public:
    WMTPixelFormat color_pixel_format;
    WMTPixelFormat output_pixel_format;
    WMTPixelFormat depth_pixel_format;
    WMTPixelFormat motion_vector_pixel_format;
    WMTPixelFormat reactive_mask_pixel_format;
    bool auto_exposure;
    uint32_t input_width;
    uint32_t input_height;
    uint32_t output_width;
    uint32_t output_height;
    uint32_t depth_width;
    uint32_t depth_height;
    bool mv_display_res;
    bool depth_crop;
    // MetalFX refused this configuration: skip it instead of retrying every frame
    bool failed = false;
    uint64_t last_used = 0;
    Rc<TemporalScaler> scaler;
    Rc<Texture> mv_downscaled;
    Rc<Texture> depth_cropped;
  };
  // Scalers are bounded: creation is synchronous and each owns textures. The
  // oldest entry is dropped on insertion; submitted work and the active link hold
  // their own references, so GPU consumers retire it safely.
  static constexpr size_t kMaxCachedScalers = 6;
  template <typename Cache> static void EvictLeastRecentlyUsed(Cache &cache) {
    while (cache.size() >= kMaxCachedScalers) {
      auto oldest = std::min_element(cache.begin(), cache.end(),
        [](const auto &a, const auto &b) { return a.last_used < b.last_used; });
      cache.erase(oldest);
    }
  }
public:
  MTLD3D11ContextExt(MTLD3D11DeviceContextImplBase<ContextInternalState> *context) : ctx_(context){};

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                           void **ppvObject) final {
    return ctx_->QueryInterface(riid, ppvObject);
  }

  ULONG STDMETHODCALLTYPE AddRef() final { return ctx_->AddRef(); }

  ULONG STDMETHODCALLTYPE Release() final { return ctx_->Release(); }

  WMTPixelFormat GetCorrectMotionVectorFormat(WMTPixelFormat format) {
    switch (format) {
    case WMTPixelFormatRG16Uint:
    case WMTPixelFormatRG16Float:
    case WMTPixelFormatRG16Sint:
    case WMTPixelFormatRG16Snorm:
    case WMTPixelFormatRG16Unorm:
      return WMTPixelFormatRG16Float;
    case WMTPixelFormatRG32Uint:
    case WMTPixelFormatRG32Float:
    case WMTPixelFormatRG32Sint:
      return WMTPixelFormatRG32Float;
    case WMTPixelFormatRGBA16Sint:
    case WMTPixelFormatRGBA16Snorm:
    case WMTPixelFormatRGBA16Uint:
    case WMTPixelFormatRGBA16Unorm:
    case WMTPixelFormatRGBA16Float:
      return WMTPixelFormatRGBA16Float;
    default:
      break;
    }
    return WMTPixelFormatInvalid;
  }

  HRESULT STDMETHODCALLTYPE CaptureNextTemporalUpscale() final {
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    if (ctx_->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
      return E_INVALIDARG;
    if (!CaptureState::enabled())
      return E_FAIL;
    capture_next_temporal_ = true;
    WARN("Temporal capture armed: waiting for a valid TemporalUpscale submission");
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE InterpolateFrame(const MTL_FRAME_INTERPOLATION_D3D11_DESC *desc) final {
#ifdef __APPLE__
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    if (!desc) return E_POINTER;
    if (desc->Size != sizeof(*desc) || desc->Version != 1 ||
        ctx_->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !desc->Generation || !desc->FrameId)
      return E_INVALIDARG;
    if (!WMTFrameInterpolationSupported(ctx_->device->GetMTLDevice())) return E_NOTIMPL;
    const float values[] = {desc->MotionScaleX, desc->MotionScaleY, desc->JitterX, desc->JitterY,
      desc->DeltaTime, desc->NearPlane, desc->FarPlane, desc->FieldOfView, desc->AspectRatio};
    for (float value : values) if (!std::isfinite(value)) return E_INVALIDARG;
    if (desc->DeltaTime <= 0 || desc->NearPlane <= 0 || desc->FarPlane <= desc->NearPlane ||
        desc->FieldOfView <= 0 || desc->FieldOfView >= 180 || desc->AspectRatio <= 0)
      return E_INVALIDARG;
    ID3D11Resource *resources[] = {desc->Color, desc->PreviousColor, desc->Depth,
      desc->Motion, desc->UI, desc->Output};
    std::array<Rc<Texture>, 6> textures;
    for (size_t i = 0; i < textures.size(); ++i) {
      if (!resources[i]) {
        if (i == 4 && !desc->UIComposited) continue;
        return E_INVALIDARG;
      }
      ID3D11Device *owner = nullptr;
      resources[i]->GetDevice(&owner);
      const bool same_device = owner == static_cast<ID3D11Device *>(ctx_->device);
      if (owner) owner->Release();
      if (!same_device) return E_INVALIDARG;
      textures[i] = static_cast<D3D11ResourceCommon *>(resources[i])->texture();
      if (!textures[i] || textures[i]->sampleCount() != 1 || textures[i]->arrayLength() != 1)
        return E_INVALIDARG;
    }
    auto &color = textures[0], &previous = textures[1], &depth = textures[2];
    auto &motion = textures[3], &ui = textures[4], &output = textures[5];
    if ((!desc->Reset && color == previous) || color->pixelFormat() != previous->pixelFormat() ||
        color->pixelFormat() != output->pixelFormat() || color->width() != previous->width() ||
        color->height() != previous->height() || color->width() != output->width() ||
        color->height() != output->height() || depth->width() != motion->width() ||
        depth->height() != motion->height() || depth->pixelFormat() != WMTPixelFormatDepth32Float ||
        (ui && (ui->width() != output->width() || ui->height() != output->height() ||
                ui->pixelFormat() != color->pixelFormat())))
      return E_INVALIDARG;
    for (size_t i = 0; i < 5; ++i) if (textures[i] && textures[i] == output) return E_INVALIDARG;
    if (color->pixelFormat() != WMTPixelFormatRGBA8Unorm &&
        color->pixelFormat() != WMTPixelFormatBGRA8Unorm &&
        color->pixelFormat() != WMTPixelFormatRGBA16Float)
      return E_INVALIDARG;
    if (motion->pixelFormat() != WMTPixelFormatRG16Float &&
        motion->pixelFormat() != WMTPixelFormatRG32Float &&
        motion->pixelFormat() != WMTPixelFormatRGBA16Float)
      return E_INVALIDARG;
    // A cached scaler is not necessarily part of this frame (fixed/native and
    // secondary-view frames can bypass TemporalUpscale entirely).
    const bool link_scaler = active_temporal_scaler_ &&
      active_temporal_scaler_frame_ == ctx_->ctx_state.cmd_queue.CurrentFrameSeq() &&
      active_temporal_scaler_size_ == std::array<uint32_t, 4>{
        depth->width(), depth->height(), output->width(), output->height()};
    const WMTFrameInterpolationInfo info = {color->pixelFormat(), output->pixelFormat(),
      depth->pixelFormat(), motion->pixelFormat(), ui ? ui->pixelFormat() : color->pixelFormat(),
      depth->width(), depth->height(), output->width(), output->height(),
      link_scaler ? active_temporal_scaler_->scaler().handle : 0};
    {
      std::lock_guard status_lock(frame_interpolation_state_->mutex);
      const auto &s = frame_interpolation_state_->status;
      if (s.failed_generation >= desc->Generation) return E_FAIL;
      if (desc->Generation < s.generation ||
          (desc->Generation == s.generation && desc->FrameId <= s.queued_frame) ||
          (!desc->Reset && (desc->Generation != s.generation || desc->PreviousFrameId != s.queued_frame)))
        return E_INVALIDARG;
      if (s.pending >= 3) return DXGI_ERROR_WAS_STILL_DRAWING;
    }
    // A fresh native instance also retires the prior generation's internal
    // optical-flow state. Resetting only its flag left a wrong first ready
    // midpoint when the same instance was reused across generations.
    const bool changed = desc->Reset || !frame_interpolator_ || !frame_interpolator_->matches(info);
    Rc<FrameInterpolator> candidate = frame_interpolator_;
    if (changed) {
      if (!desc->Reset) return E_INVALIDARG;
      Rc<FrameInterpolator> created = new FrameInterpolator(ctx_->device->GetMTLDevice(), info);
      if (!created->interpolator()) return E_FAIL;
      Logger::info(str::format(
          "FrameInterpolation: ", info.input_width, "x", info.input_height, " -> ", info.output_width, "x",
          info.output_height, " scaler=",
          info.scaler ? (created->usage().scaler_linked ? "linked" : "fallback-unlinked") : "none"
      ));
      candidate = std::move(created);
    }
    const auto &usage = candidate->usage();
    const uint64_t required[] = {usage.color, usage.color, usage.depth, usage.motion, usage.ui, usage.output};
    for (size_t i = 0; i < textures.size(); ++i)
      if (textures[i] && (textures[i]->usage() & required[i]) != required[i]) return E_INVALIDARG;

    auto ticket = std::make_shared<FrameInterpolationTicket>();
    ticket->state = frame_interpolation_state_;
    ticket->interpolator = candidate;
    ticket->generation = desc->Generation;
    ticket->frame = desc->FrameId;
    bool ready = false;
    {
      std::lock_guard status_lock(frame_interpolation_state_->mutex);
      auto &s = frame_interpolation_state_->status;
      if (s.failed_generation >= desc->Generation) {
        ticket->finished = true;
        return E_FAIL;
      }
      if (desc->Generation < s.generation ||
          (desc->Generation == s.generation && desc->FrameId <= s.queued_frame) ||
          (!desc->Reset && (desc->Generation != s.generation || desc->PreviousFrameId != s.queued_frame))) {
        ticket->finished = true;
        return E_INVALIDARG;
      }
      if (s.pending >= 3) {
        ticket->finished = true;
        return DXGI_ERROR_WAS_STILL_DRAWING;
      }
      frame_interpolation_state_->consecutive = desc->Reset ? 1 : frame_interpolation_state_->consecutive + 1;
      ready = frame_interpolation_state_->consecutive >= 3;
      s.generation = desc->Generation;
      s.queued_frame = desc->FrameId;
      ++s.pending;
      s.ready = ready;
      s.phase = ready ? FrameInterpolationPhase::Queued : FrameInterpolationPhase::Warming;
    }
    frame_interpolator_ = std::move(candidate);
    const WMTFrameInterpolationProps props = {desc->MotionScaleX, desc->MotionScaleY,
      desc->JitterX, desc->JitterY, desc->DeltaTime, desc->NearPlane, desc->FarPlane,
      desc->FieldOfView, desc->AspectRatio, bool(desc->Reset), bool(desc->DepthReversed), bool(desc->UIComposited)};
    ctx_->InvalidateCurrentPass();
    ctx_->EmitOP([textures = std::move(textures), ticket = std::move(ticket), props]
        (ArgumentEncodingContext &enc) { enc.interpolateFrame(textures, ticket, props); });
    return ready ? S_OK : S_FALSE;
#else
    return E_NOTIMPL;
#endif
  }

#ifdef __APPLE__
  std::shared_ptr<FrameInterpolationState> presentationState() { return frame_interpolation_state_; }
#endif

  HRESULT STDMETHODCALLTYPE GetFrameInterpolationStatus(MTL_FRAME_INTERPOLATION_D3D11_STATUS *status) final {
#ifdef __APPLE__
    if (!status) return E_POINTER;
    if (status->Size != sizeof(*status) || status->Version != 1 ||
        ctx_->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return E_INVALIDARG;
    std::lock_guard lock(frame_interpolation_state_->mutex);
    const auto &s = frame_interpolation_state_->status;
    *status = {sizeof(*status), 1, static_cast<UINT>(s.phase), s.pending, BOOL(s.ready),
      s.generation, s.queued_frame, s.completed_generation, s.completed_frame,
      s.failed_generation, s.failed_frame, s.error};
    return S_OK;
#else
    return E_NOTIMPL;
#endif
  }

  HRESULT STDMETHODCALLTYPE TemporalUpscale(const MTL_TEMPORAL_UPSCALE_D3D11_DESC *pDesc) final {
    if (!pDesc || !pDesc->Color || !pDesc->Output || !pDesc->Depth || !pDesc->MotionVector)
      return E_INVALIDARG;
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    Rc<Texture> input, output, depth, motion_vector, exposure, reactive_mask;
    if (!(input = static_cast<D3D11ResourceCommon *>(pDesc->Color)->texture()))
      return E_INVALIDARG;
    if (!(output = static_cast<D3D11ResourceCommon *>(pDesc->Output)->texture()))
      return E_INVALIDARG;
    if (!(depth = static_cast<D3D11ResourceCommon *>(pDesc->Depth)->texture()))
      return E_INVALIDARG;
    if (!(motion_vector = static_cast<D3D11ResourceCommon *>(pDesc->MotionVector)->texture()))
      return E_INVALIDARG;
    if (pDesc->ExposureTexture && !(exposure = static_cast<D3D11ResourceCommon *>(pDesc->ExposureTexture)->texture()))
      return E_INVALIDARG;
    if (pDesc->ReactiveMask && !(reactive_mask = static_cast<D3D11ResourceCommon *>(pDesc->ReactiveMask)->texture()))
      return E_INVALIDARG;
    if (reactive_mask && (reactive_mask->width() != input->width() || reactive_mask->height() != input->height() ||
                          reactive_mask->sampleCount() != 1)) {
      ERR("TemporalUpscale: reactive mask ", reactive_mask->width(), "x", reactive_mask->height(),
          " does not match color ", input->width(), "x", input->height());
      return E_INVALIDARG;
    }
    const WMTPixelFormat reactive_mask_format = reactive_mask ? reactive_mask->pixelFormat() : WMTPixelFormatInvalid;

    const uint32_t content_width = pDesc->InputContentWidth ? pDesc->InputContentWidth : input->width();
    const uint32_t content_height = pDesc->InputContentHeight ? pDesc->InputContentHeight : input->height();

    const bool depth_crop_enabled = env::getEnvVar("DXMT_DLSS_DEPTH_CROP") != "0";
    const bool depth_requires_crop = depth->width() != input->width() || depth->height() != input->height() ||
                                     pDesc->DepthSubrectBaseX != 0 || pDesc->DepthSubrectBaseY != 0;
    const bool crop_depth = depth_crop_enabled && depth_requires_crop;

    if (!content_width || !content_height ||
        uint64_t(pDesc->DepthSubrectBaseX) + input->width() > depth->width() ||
        uint64_t(pDesc->DepthSubrectBaseY) + input->height() > depth->height()) {
      ERR("TemporalUpscale: invalid depth subrect ", pDesc->DepthSubrectBaseX, ",", pDesc->DepthSubrectBaseY,
          " + ", input->width(), "x", input->height(), " in ", depth->width(), "x", depth->height());
      return E_INVALIDARG;
    }
    if (crop_depth && depth->sampleCount() != 1) {
      ERR("TemporalUpscale: cannot crop multisampled depth texture with ", depth->sampleCount(), " samples");
      return E_INVALIDARG;
    }

    WMTPixelFormat motion_vector_format = GetCorrectMotionVectorFormat(motion_vector->pixelFormat());
    if (motion_vector_format == WMTPixelFormatInvalid) {
      ERR("TemporalUpscale: invalid motion vector format ", motion_vector->pixelFormat());
      return E_INVALIDARG;
    }

    Rc<TemporalScaler> scaler;
    Rc<Texture> mv_downscaled;
    Rc<Texture> depth_cropped;

    for(CachedTemporalScaler& entry: scaler_cache_) {
      if(pDesc->AutoExposure != entry.auto_exposure) continue;
      if(input->width() != entry.input_width) continue;
      if(input->height() != entry.input_height) continue;
      if(output->width() != entry.output_width) continue;
      if(output->height() != entry.output_height) continue;
      if(depth->width() != entry.depth_width) continue;
      if(depth->height() != entry.depth_height) continue;
      if(crop_depth != entry.depth_crop) continue;
      if(input->pixelFormat() != entry.color_pixel_format) continue;
      if(output->pixelFormat() != entry.output_pixel_format) continue;
      if(depth->pixelFormat() != entry.depth_pixel_format) continue;
      if(motion_vector_format != entry.motion_vector_pixel_format) continue;
      if(reactive_mask_format != entry.reactive_mask_pixel_format) continue;
      if(bool(pDesc->MotionVectorInDisplayRes) != entry.mv_display_res) continue;
      entry.last_used = ctx_->ctx_state.cmd_queue.CurrentFrameSeq();
      if(entry.failed) return E_FAIL;

      scaler = entry.scaler;
      mv_downscaled = entry.mv_downscaled;
      depth_cropped = entry.depth_cropped;
      break;
    }

    if (!scaler) {
      EvictLeastRecentlyUsed(scaler_cache_);
      CachedTemporalScaler scaler_entry;
      scaler_entry.color_pixel_format = input->pixelFormat();
      scaler_entry.output_pixel_format = output->pixelFormat();
      scaler_entry.depth_pixel_format = depth->pixelFormat();
      scaler_entry.motion_vector_pixel_format = motion_vector_format;
      scaler_entry.reactive_mask_pixel_format = reactive_mask_format;
      WMTFXTemporalScalerInfo info = {};
      info.color_format = scaler_entry.color_pixel_format;
      info.output_format = scaler_entry.output_pixel_format;
      info.depth_format = scaler_entry.depth_pixel_format;
      info.motion_format = motion_vector_format;
      info.reactive_mask_format = reactive_mask_format;
      scaler_entry.auto_exposure = pDesc->AutoExposure;
      scaler_entry.input_width = input->width();
      scaler_entry.input_height = input->height();
      scaler_entry.output_width = output->width();
      scaler_entry.output_height = output->height();
      scaler_entry.depth_width = depth->width();
      scaler_entry.depth_height = depth->height();
      scaler_entry.mv_display_res = pDesc->MotionVectorInDisplayRes;
      scaler_entry.depth_crop = crop_depth;
      info.auto_exposure = scaler_entry.auto_exposure;
      info.input_width = scaler_entry.input_width;
      info.input_height = scaler_entry.input_height;
      info.output_width = scaler_entry.output_width;
      info.output_height = scaler_entry.output_height;
      info.input_content_properties_enabled = true;
      info.input_content_min_scale = 1.0f;
      info.input_content_max_scale =  3.0f;
      info.requires_synchronous_initialization = true;

      Logger::info(str::format(
          "TemporalUpscale layout: color=", input->width(), "x", input->height(), " fmt=", input->pixelFormat(),
          ", depth=", depth->width(), "x", depth->height(), " fmt=", depth->pixelFormat(),
          ", motion=", motion_vector->width(), "x", motion_vector->height(), " fmt=", motion_vector->pixelFormat(),
          ", output=", output->width(), "x", output->height(), " fmt=", output->pixelFormat(),
          ", content=", content_width, "x", content_height,
          ", bases color=", pDesc->ColorSubrectBaseX, ",", pDesc->ColorSubrectBaseY,
          " depth=", pDesc->DepthSubrectBaseX, ",", pDesc->DepthSubrectBaseY,
          " motion=", pDesc->MotionVectorSubrectBaseX, ",", pDesc->MotionVectorSubrectBaseY,
          " output=", pDesc->OutputSubrectBaseX, ",", pDesc->OutputSubrectBaseY,
          ", samples depth=", depth->sampleCount(), " motion=", motion_vector->sampleCount(),
          ", usage color=", input->usage(), " depth=", depth->usage(),
          " motion=", motion_vector->usage(), " output=", output->usage(),
          ", depthCropEnabled=", depth_crop_enabled,
          " depthCropRequired=", depth_requires_crop,
          " depthCropApplied=", crop_depth,
          ", reactiveMask fmt=", reactive_mask_format,
          ", autoExposure=", pDesc->AutoExposure, " reset=", pDesc->InReset));

      if (!depth_crop_enabled && depth_requires_crop) {
        WARN("TemporalUpscale: depth cropping disabled by DXMT_DLSS_DEPTH_CROP=0");
      }

      if (pDesc->ColorSubrectBaseX || pDesc->ColorSubrectBaseY ||
          pDesc->MotionVectorSubrectBaseX || pDesc->MotionVectorSubrectBaseY ||
          pDesc->OutputSubrectBaseX || pDesc->OutputSubrectBaseY) {
        WARN("TemporalUpscale: nonzero color, motion, or output subrect bases remain unsupported");
      }

      if (crop_depth) {
        WMTTextureInfo tex_info = {};
        tex_info.width = input->width();
        tex_info.height = input->height();
        tex_info.depth = 1;
        tex_info.array_length = 1;
        tex_info.mipmap_level_count = 1;
        tex_info.pixel_format = depth->pixelFormat();
        tex_info.sample_count = 1;
        tex_info.type = WMTTextureType2D;
        tex_info.usage = WMTTextureUsageShaderRead;
        tex_info.options = WMTResourceStorageModePrivate;
        scaler_entry.depth_cropped = new Texture(tex_info, this->ctx_->device->GetMTLDevice());
        depth_cropped = scaler_entry.depth_cropped;
        Flags<TextureAllocationFlag> flags;
        flags.set(TextureAllocationFlag::GpuPrivate);
        depth_cropped->rename(depth_cropped->allocate(flags));
        Logger::info(str::format(
            "TemporalUpscale: cropping depth subrect ", pDesc->DepthSubrectBaseX, ",", pDesc->DepthSubrectBaseY,
            " + ", input->width(), "x", input->height(), " from ", depth->width(), "x", depth->height()));
      }

      scaler_entry.scaler = new TemporalScaler(ctx_->device->GetMTLDevice(), info);
      if (!scaler_entry.scaler->scaler()) {
        ERR("TemporalUpscale: MetalFX temporal scaler creation failed; not retrying this configuration");
        scaler_entry.scaler = {};
        scaler_entry.depth_cropped = {};
        scaler_entry.failed = true;
        scaler_entry.last_used = ctx_->ctx_state.cmd_queue.CurrentFrameSeq();
        scaler_cache_.push_back(std::move(scaler_entry));
        return E_FAIL;
      }
      if (pDesc->MotionVectorInDisplayRes) {
        WMTTextureInfo tex_info;
        tex_info.width = scaler_entry.input_width;
        tex_info.height = scaler_entry.input_height;
        tex_info.depth = 1;
        tex_info.array_length = 1;
        tex_info.mipmap_level_count = 1;
        tex_info.pixel_format = motion_vector_format;
        tex_info.sample_count = 1;
        tex_info.type = WMTTextureType2D;
        tex_info.usage = WMTTextureUsageShaderRead | WMTTextureUsageShaderWrite;
        tex_info.options = WMTResourceStorageModePrivate;
        scaler_entry.mv_downscaled = new Texture(tex_info, this->ctx_->device->GetMTLDevice());
        mv_downscaled = scaler_entry.mv_downscaled;
        Flags<TextureAllocationFlag> flags;
        flags.set(TextureAllocationFlag::GpuPrivate);
        mv_downscaled->rename(mv_downscaled->allocate(flags));
      }
      scaler_entry.last_used = ctx_->ctx_state.cmd_queue.CurrentFrameSeq();
      scaler = scaler_entry.scaler;
      const auto &req = scaler->requiredUsage();
      Logger::info(str::format(
          "TemporalUpscale required usage: color=", req.color, " depth=", req.depth,
          " motion=", req.motion, " output=", req.output, " reactive=", req.reactive_mask));
      auto check_usage = [](const char *name, const Rc<Texture> &tex, uint32_t required) {
        if (!tex || !required) return;
        const uint32_t actual = uint32_t(tex->usage());
        if ((actual & required) != required) {
          WARN("TemporalUpscale: ", name, " texture usage ", actual,
               " is missing required MetalFX usage bits ", (required & ~actual),
               " (required=", required, ")");
        }
      };
      check_usage("color", input, req.color);
      check_usage("depth", depth_cropped ? depth_cropped : depth, req.depth);
      check_usage("motion", mv_downscaled ? mv_downscaled : motion_vector, req.motion);
      check_usage("output", output, req.output);
      check_usage("reactiveMask", reactive_mask, req.reactive_mask);
      scaler_cache_.push_back(std::move(scaler_entry));
    }

    ctx_->InvalidateCurrentPass();
    if (capture_next_temporal_) {
      // Producer-owned chunk payload: published by CommitCurrentChunk's release
      // and read only after the encoding thread's acquire. CaptureState stays
      // entirely on that thread. EmitOP below cannot split the current chunk.
      ctx_->ctx_state.cmd_queue.CurrentChunk()->capture_temporal = true;
      capture_next_temporal_ = false;
    }
    active_temporal_scaler_ = scaler;
    active_temporal_scaler_frame_ = ctx_->ctx_state.cmd_queue.CurrentFrameSeq();
    active_temporal_scaler_size_ = {input->width(), input->height(), output->width(), output->height()};
    ctx_->EmitOP([input = std::move(input), output = std::move(output),
                  depth = std::move(depth),
                  depth_cropped = std::move(depth_cropped),
                  motion_vector = std::move(motion_vector),
                  exposure = std::move(exposure), reactive_mask = std::move(reactive_mask),
                  scaler = std::move(scaler),
                  props =
                      WMTFXTemporalScalerProps{
                          content_width,
                          content_height,
                          (bool)pDesc->InReset,
                          (bool)pDesc->DepthReversed,
                          pDesc->MotionVectorScaleX,
                          pDesc->MotionVectorScaleY,
                          pDesc->JitterOffsetX,
                          pDesc->JitterOffsetY,
                          pDesc->PreExposure,
                      },
                  motion_vector_format, mv_downscaled = std::move(mv_downscaled),
                  depth_origin = WMTOrigin{pDesc->DepthSubrectBaseX, pDesc->DepthSubrectBaseY, 0}
                ](ArgumentEncodingContext &enc) mutable {
      Rc<Texture> depth_input = depth_cropped ? depth_cropped : depth;

      auto mv_view = motion_vector->createView(
          {.format = motion_vector_format,
           .type = WMTTextureType2D,
           .firstMiplevel = 0,
           .miplevelCount = 1,
           .firstArraySlice = 0,
           .arraySize = 1});
      auto &scaler_info = enc.currentFrameStatistics().last_scaler_info;
      scaler_info.type = ScalerType::Temporal;
      scaler_info.auto_exposure = exposure == nullptr;
      scaler_info.input_width = props.input_content_width;
      scaler_info.input_height = props.input_content_height;
      scaler_info.output_width = output->width();
      scaler_info.output_height = output->height();

      scaler_info.motion_vector_highres = mv_downscaled != nullptr;

      if (scaler_info.motion_vector_highres) {
        enc.mv_scale_cmd.dispatch(
            motion_vector, mv_view, mv_downscaled, mv_downscaled->fullView, props.motion_vector_scale_x,
            props.motion_vector_scale_y
        );
        WMTFXTemporalScalerProps new_props = props;
        new_props.motion_vector_scale_x = 1.0;
        new_props.motion_vector_scale_y = 1.0;
        enc.upscaleTemporal(
            input, output, depth_input, mv_downscaled, mv_downscaled->fullView, exposure, reactive_mask, scaler,
            new_props,
            depth_cropped ? &depth : nullptr, depth_origin
        );
      } else {
        enc.upscaleTemporal(
            input, output, depth_input, motion_vector, mv_view, exposure, reactive_mask, scaler, props,
            depth_cropped ? &depth : nullptr, depth_origin
        );
      }
    });
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SpatialUpscale(const MTL_SPATIAL_UPSCALE_D3D11_DESC *) final {
    // Reserved interface slot inherited by temporal capture and frame interpolation.
    return E_NOTIMPL;
  }

  struct MSCPipeline {
    WMT::Reference<WMT::RenderPipelineState> pso;
    std::vector<MTL_MSC_BINDING> bindings[2]; // vertex, pixel
    uint32_t table_size[2];
    std::array<WMTPixelFormat, 8> rt_formats{};
    UINT num_render_targets;
    UINT written_targets; // attachments the pixel shader writes
    WMTPixelFormat depth_format;
    UINT vertex_stride;
    UINT instance_stride; // nonzero: per-instance attributes read vertex buffer slot 1
    bool draw_params;     // the vertex library reads SV_VertexID or SV_InstanceID
    // Template for blend variants, created on first use and keyed by
    // MSCBlendKey. The base pso is opaque with a full write mask on the
    // attachments the shader writes.
    WMT::Reference<WMT::Library> vs_library, ps_library;
    WMT::Reference<WMT::Function> vs, ps;
    WMTRenderPipelineInfo info;
    std::array<WMTVertexAttributeInfo, 16> attributes{};
    std::unordered_map<std::string, WMT::Reference<WMT::RenderPipelineState>> blend_variants;
  };
  // Metal Shader Converter fixed binding points.
  static constexpr unsigned kMSCTopLevelBufferIndex = 2;
  static constexpr unsigned kMSCVertexBufferIndex = 6;
  static constexpr unsigned kMSCDrawArgumentsIndex = 4;
  static constexpr unsigned kMSCDrawInfoIndex = 5;
  // IRRuntimeDrawIndexedArgument, then the IRRuntime index type 32 bytes in.
  static constexpr uint64_t kMSCDrawInfoOffset = 32;
  static constexpr uint64_t kMSCDrawParamsSize = 64;

  HRESULT STDMETHODCALLTYPE CreateMSCPipeline(const MTL_MSC_PIPELINE_D3D11_DESC *desc, UINT64 *pipeline) final {
    if (!pipeline)
      return E_POINTER;
    *pipeline = 0;
    if (!desc || desc->Size != sizeof(*desc) || !desc->VertexLibrary ||
        !desc->VertexLibrarySize || !desc->PixelLibrary || !desc->PixelLibrarySize || !desc->VertexStride ||
        !desc->NumAttributes || !desc->Attributes || desc->NumAttributes > 16 ||
        desc->VertexTableSize % 24 || desc->PixelTableSize % 24)
      return E_INVALIDARG;
    const UINT flags = desc->Flags;
    if (flags & ~UINT(MTL_MSC_PIPELINE_FLAG_DRAW_PARAMS))
      return E_INVALIDARG;
    auto pool = WMT::MakeAutoreleasePool();
    auto device = ctx_->device->GetMTLDevice();

    const UINT num_instance_attributes = desc->NumInstanceAttributes;
    if (num_instance_attributes &&
        (!desc->InstanceAttributes || !desc->InstanceStride || desc->NumAttributes + num_instance_attributes > 16))
      return E_INVALIDARG;
    const UINT num_targets = desc->NumRenderTargets;
    if (num_targets > 8)
      return E_INVALIDARG;
    // Slots below the last target may stay unbound.
    const UINT all_targets = (1u << num_targets) - 1;
    UINT written_targets = desc->PixelOutputMask & all_targets;
    if (num_targets && desc->RenderTargetFormats[num_targets - 1] == DXGI_FORMAT_UNKNOWN)
      return E_INVALIDARG;
    std::array<WMTPixelFormat, 8> rt_formats{};
    for (UINT i = 0; i < num_targets; ++i) {
      MTL_DXGI_FORMAT_DESC format{};
      const auto dxgi = desc->RenderTargetFormats[i];
      if (dxgi == DXGI_FORMAT_UNKNOWN) {
        // D3D11 drops writes to an unbound slot.
        written_targets &= ~(1u << i);
        rt_formats[i] = WMTPixelFormatInvalid;
        continue;
      }
      if (FAILED(MTLQueryDXGIFormat(device, dxgi, format)) || format.PixelFormat == WMTPixelFormatInvalid ||
          DepthStencilPlanarFlags(format.PixelFormat))
        return E_INVALIDARG;
      rt_formats[i] = format.PixelFormat;
    }
    MTL_DXGI_FORMAT_DESC depth_format{};
    depth_format.PixelFormat = WMTPixelFormatInvalid;
    if (desc->DepthStencilFormat != DXGI_FORMAT_UNKNOWN) {
      if (FAILED(MTLQueryDXGIFormat(device, desc->DepthStencilFormat, depth_format)) ||
          !(DepthStencilPlanarFlags(depth_format.PixelFormat) & 1))
        return E_INVALIDARG;
    }
    if (!num_targets && depth_format.PixelFormat == WMTPixelFormatInvalid)
      return E_INVALIDARG;

    std::array<WMTVertexAttributeInfo, 16> attributes{};
    for (unsigned i = 0; i < desc->NumAttributes; i++) {
      MTL_DXGI_FORMAT_DESC format;
      if (FAILED(MTLQueryDXGIFormat(device, desc->Attributes[i].Format, format)) ||
          format.AttributeFormat == WMTAttributeFormatInvalid || desc->Attributes[i].Index >= 31 ||
          desc->Attributes[i].Offset >= desc->VertexStride)
        return E_INVALIDARG;
      attributes[i] = {desc->Attributes[i].Index, format.AttributeFormat, desc->Attributes[i].Offset, 0};
    }
    for (unsigned i = 0; i < num_instance_attributes; i++) {
      const auto &attribute = desc->InstanceAttributes[i];
      MTL_DXGI_FORMAT_DESC format;
      if (FAILED(MTLQueryDXGIFormat(device, attribute.Format, format)) ||
          format.AttributeFormat == WMTAttributeFormatInvalid || attribute.Index >= 31 ||
          attribute.Offset >= desc->InstanceStride)
        return E_INVALIDARG;
      attributes[desc->NumAttributes + i] = {attribute.Index, format.AttributeFormat, attribute.Offset, 1};
    }
    std::bitset<31> attribute_used;
    for (unsigned i = 0; i < desc->NumAttributes + num_instance_attributes; i++) {
      if (attribute_used.test(attributes[i].index))
        return E_INVALIDARG;
      attribute_used.set(attributes[i].index);
    }

    for (const auto [bindings, count, table] :
         {std::tuple{desc->VertexBindings, desc->NumVertexBindings, desc->VertexTableSize},
          std::tuple{desc->PixelBindings, desc->NumPixelBindings, desc->PixelTableSize}}) {
      if ((count && !bindings) || count > 158 || table > 158 * 24)
        return E_INVALIDARG;
      std::bitset<158> used;
      for (unsigned i = 0; i < count; i++) {
        auto &b = bindings[i];
        bool slot_ok = b.Type == MTL_MSC_BINDING_SRV       ? b.Slot < 128
                       : b.Type == MTL_MSC_BINDING_CBV     ? b.Slot < 14
                       : b.Type == MTL_MSC_BINDING_SAMPLER ? b.Slot < 16
                                                              : false;
        if (!slot_ok || b.Offset % 24 || b.Offset >= table || used.test(b.Offset / 24))
          return E_INVALIDARG;
        used.set(b.Offset / 24);
      }
    }

    WMT::Reference<WMT::Error> error;
    auto vs_library = device.newLibrary(desc->VertexLibrary, desc->VertexLibrarySize, error);
    if (!vs_library) {
      ERR("CreateMSCPipeline: vertex library: ", error ? error.description().getUTF8String() : "unknown error");
      return E_FAIL;
    }
    auto ps_library = device.newLibrary(desc->PixelLibrary, desc->PixelLibrarySize, error);
    if (!ps_library) {
      ERR("CreateMSCPipeline: pixel library: ", error ? error.description().getUTF8String() : "unknown error");
      return E_FAIL;
    }
    auto vs = vs_library.newFunction("main");
    auto ps = ps_library.newFunction("main");
    if (!vs || !ps) {
      ERR("CreateMSCPipeline: libraries have no main function");
      return E_FAIL;
    }

    WMTRenderPipelineInfo info;
    WMT::InitializeRenderPipelineInfo(info);
    info.vertex_function = vs;
    info.fragment_function = ps;
    for (UINT i = 0; i < num_targets; ++i) {
      info.colors[i].pixel_format = rt_formats[i];
      // As in D3D11, an attachment the shader does not write keeps its contents.
      if (!(written_targets & (1u << i)))
        info.colors[i].write_mask = WMTColorWriteMaskNone;
    }
    info.depth_pixel_format = depth_format.PixelFormat;
    if (DepthStencilPlanarFlags(depth_format.PixelFormat) & 2)
      info.stencil_pixel_format = depth_format.PixelFormat;
    // Any list or strip topology; no shader writes a render target array index.
    info.input_primitive_topology = WMTPrimitiveTopologyClassUnspecified;
    info.num_vertex_attributes = desc->NumAttributes + num_instance_attributes;
    info.vertex_buffer_index = kMSCVertexBufferIndex;
    info.vertex_buffer_stride = desc->VertexStride;
    info.instance_buffer_stride = num_instance_attributes ? desc->InstanceStride : 0;
    info.vertex_attributes.set(attributes.data());
    // Through the pipeline store, so the pipeline lands in the session archive
    // and later launches find it there.
    auto pso = ctx_->device->GetPipelineStore().create(device, info, error);
    if (!pso) {
      ERR("CreateMSCPipeline: pipeline: ", error ? error.description().getUTF8String() : "unknown error");
      return E_FAIL;
    }

    auto entry = std::make_shared<MSCPipeline>();
    entry->pso = std::move(pso);
    if (desc->NumVertexBindings)
      entry->bindings[0].assign(desc->VertexBindings, desc->VertexBindings + desc->NumVertexBindings);
    if (desc->NumPixelBindings)
      entry->bindings[1].assign(desc->PixelBindings, desc->PixelBindings + desc->NumPixelBindings);
    entry->table_size[0] = desc->VertexTableSize;
    entry->table_size[1] = desc->PixelTableSize;
    entry->rt_formats = rt_formats;
    entry->num_render_targets = num_targets;
    entry->written_targets = written_targets;
    entry->depth_format = depth_format.PixelFormat;
    entry->vertex_stride = desc->VertexStride;
    entry->instance_stride = info.instance_buffer_stride;
    entry->draw_params = flags & MTL_MSC_PIPELINE_FLAG_DRAW_PARAMS;
    entry->vs_library = std::move(vs_library);
    entry->ps_library = std::move(ps_library);
    entry->vs = std::move(vs);
    entry->ps = std::move(ps);
    entry->info = info;
    entry->attributes = attributes;
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    *pipeline = next_msc_pipeline_++;
    msc_pipelines_.emplace(*pipeline, std::move(entry));
    return S_OK;
  }

  void STDMETHODCALLTYPE DestroyMSCPipeline(UINT64 pipeline) final {
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    msc_pipelines_.erase(pipeline);
  }

  struct MSCResource {
    MTL_MSC_BINDING binding;
    Rc<Texture> texture;
    uint64_t view_id = 0;
    Rc<Buffer> buffer; // constant buffer, or a raw or structured SRV
    uint32_t offset = 0, length = 0;
    BufferSlice slice{}; // buffer SRV
    Rc<Sampler> sampler;
    // Unbound slot: bound to the same stand-in a translated draw would read.
    bool null_slot = false;
  };

  // Unbound slots bind what translated draws bind: no texture, DXMT's zeroed
  // constant buffer and its default sampler. Returns the rejection reason.
  template <PipelineStage Stage>
  const char *
  CollectMSCResources(const std::vector<MTL_MSC_BINDING> &bindings, std::vector<MSCResource> &out, UINT &slot) {
    auto &stage = ctx_->state_.ShaderStages[Stage];
    for (auto &b : bindings) {
      MSCResource r{b};
      slot = b.Slot;
      switch (b.Type) {
      case MTL_MSC_BINDING_SRV:
        if (!stage.SRVs.test_bound(b.Slot)) {
          r.null_slot = true;
          break;
        }
        if (auto buffer = stage.SRVs[b.Slot].SRV->buffer(); buffer.ptr()) {
          // Raw and structured views read through the entry's address and
          // size. A typed view needs a texture buffer starting at the view;
          // DXMT's covers the whole allocation, beyond the converter's 8-bit
          // element offset.
          D3D11_SHADER_RESOURCE_VIEW_DESC view{};
          stage.SRVs[b.Slot].SRV->GetDesc(&view);
          const bool raw =
              view.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX && (view.BufferEx.Flags & D3D11_BUFFEREX_SRV_FLAG_RAW);
          if (view.Format != DXGI_FORMAT_UNKNOWN && !raw)
            return "typed buffer SRV";
          r.slice = stage.SRVs[b.Slot].SRV->bufferSlice();
          if (!r.slice.byteLength || uint64_t(r.slice.byteOffset) + r.slice.byteLength > buffer->length())
            return "buffer SRV range outside its buffer";
          r.buffer = std::move(buffer);
          break;
        }
        r.texture = stage.SRVs[b.Slot].SRV->texture();
        r.view_id = stage.SRVs[b.Slot].SRV->viewId();
        break;
      case MTL_MSC_BINDING_CBV:
        if (!stage.ConstantBuffers.test_bound(b.Slot)) {
          r.null_slot = true;
          break;
        }
        r.buffer = stage.ConstantBuffers[b.Slot].Buffer->buffer();
        r.offset = stage.ConstantBuffers[b.Slot].FirstConstant << 4;
        r.length = stage.ConstantBuffers[b.Slot].NumConstants << 4;
        if (!r.length || uint64_t(r.offset) + r.length > r.buffer->length())
          return "constant buffer range outside its buffer";
        break;
      case MTL_MSC_BINDING_SAMPLER:
        if (!stage.Samplers.test_bound(b.Slot)) {
          r.null_slot = true;
          break;
        }
        r.sampler = stage.Samplers[b.Slot].Sampler->sampler();
        break;
      }
      out.push_back(std::move(r));
    }
    return nullptr;
  }

  template <PipelineStage Stage>
  static void
  EncodeMSCTable(ArgumentEncodingContext &enc, std::span<MSCResource> resources, uint64_t offset) {
    auto table = enc.getMappedArgumentBuffer<uint64_t>(offset);
    for (auto &r : resources) {
      uint64_t *entry = table + r.binding.Offset / 8;
      switch (r.binding.Type) {
      case MTL_MSC_BINDING_SRV: {
        entry[0] = 0;
        entry[1] = 0;
        entry[2] = 0;
        if (r.null_slot)
          break;
        if (r.buffer.ptr()) {
          // IRDescriptorTableSetBuffer: address, no texture view, size in the
          // low 32 bits of the metadata.
          auto [allocation, sub_offset] =
              enc.access<Stage>(r.buffer, r.slice.byteOffset, r.slice.byteLength, ResourceAccess::Read);
          entry[0] = allocation->gpuAddress() + sub_offset + r.slice.byteOffset;
          entry[2] = r.slice.byteLength;
          enc.makeResident<Stage, PipelineKind::Ordinary>(r.buffer.ptr());
          break;
        }
        auto &view = enc.access<Stage>(r.texture, r.view_id, ResourceAccess::Read);
        entry[1] = view.gpuResourceID;
        enc.makeResident<Stage, PipelineKind::Ordinary>(r.texture.ptr(), r.view_id);
        break;
      }
      case MTL_MSC_BINDING_CBV: {
        entry[1] = 0;
        if (r.null_slot) {
          entry[0] = enc.nullConstantBufferAddress<Stage>();
          entry[2] = ArgumentEncodingContext::kNullConstantBufferLength;
          break;
        }
        auto [allocation, sub_offset] = enc.access<Stage>(r.buffer, r.offset, r.length, ResourceAccess::Read);
        entry[0] = allocation->gpuAddress() + sub_offset + r.offset;
        entry[2] = r.length;
        enc.makeResident<Stage, PipelineKind::Ordinary>(r.buffer.ptr());
        break;
      }
      case MTL_MSC_BINDING_SAMPLER:
        // IRDescriptorTableSetSampler stores the sampler ID in gpuVA,
        // unlike textures, whose ID occupies textureViewID.
        entry[1] = 0;
        if (r.null_slot) {
          entry[0] = enc.nullSamplerHandle();
          entry[2] = 0;
          break;
        }
        entry[0] = r.sampler->sampler_state_handle;
        entry[2] = std::bit_cast<uint32_t>(r.sampler->lod_bias);
        break;
      }
    }
  }

  // Blend fields that reach the Metal pipeline, for the targets an MSC
  // pipeline writes. Disabled blending ignores factors and operations.
  static std::string
  MSCBlendKey(const D3D11_BLEND_DESC1 &blend, UINT num_targets, UINT written_targets) {
    std::string key;
    for (UINT i = 0; i < num_targets; ++i) {
      if (!(written_targets & (1u << i)))
        continue;
      const auto &rt = blend.RenderTarget[blend.IndependentBlendEnable ? i : 0];
      uint8_t fields[8] = {uint8_t(rt.RenderTargetWriteMask), uint8_t(rt.BlendEnable ? 1 : 0)};
      if (rt.BlendEnable) {
        fields[2] = uint8_t(rt.SrcBlend);
        fields[3] = uint8_t(rt.DestBlend);
        fields[4] = uint8_t(rt.BlendOp);
        fields[5] = uint8_t(rt.SrcBlendAlpha);
        fields[6] = uint8_t(rt.DestBlendAlpha);
        fields[7] = uint8_t(rt.BlendOpAlpha);
      }
      key.append(reinterpret_cast<const char *>(fields), sizeof(fields));
    }
    return key;
  }

  __attribute__((format(printf, 2, 3))) static HRESULT
  RejectMSCDraw(const MTL_MSC_DRAW_D3D11_DESC *desc, const char *format, ...) {
    if (desc->Reason && desc->ReasonSize) {
      va_list args;
      va_start(args, format);
      std::vsnprintf(desc->Reason, desc->ReasonSize, format, args);
      va_end(args);
    }
    return E_INVALIDARG;
  }

  HRESULT STDMETHODCALLTYPE DrawMSCIndexed(const MTL_MSC_DRAW_D3D11_DESC *desc) final {
    if (!desc || desc->Size != sizeof(*desc) || !desc->IndexCount || !desc->InstanceCount ||
        (desc->Flags & ~UINT(MTL_MSC_DRAW_FLAG_NON_INDEXED)))
      return E_INVALIDARG;
    const bool non_indexed = desc->Flags & MTL_MSC_DRAW_FLAG_NON_INDEXED;
    const UINT instance_count = desc->InstanceCount;
    const UINT start_instance = desc->StartInstance;
    if (desc->Reason && desc->ReasonSize)
      desc->Reason[0] = 0;
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    auto found = msc_pipelines_.find(desc->Pipeline);
    if (found == msc_pipelines_.end())
      return E_INVALIDARG;
    auto pipeline = found->second;
    auto &state = ctx_->state_;
    auto &vb = state.InputAssembler.VertexBuffers;
    auto &om = state.OutputMerger;
    auto &ia = state.InputAssembler;
    auto &dsv = om.DSV;
    const bool has_depth = pipeline->depth_format != WMTPixelFormatInvalid;
    // The caller logs the reason once per shader pair.
#define DXMT_MSC_REJECT(cond, ...)                                                                                \
    if (cond)                                                                                                    \
      return RejectMSCDraw(desc, __VA_ARGS__);
    for (UINT i = 0; i < 8; ++i) {
      const auto &rtv = om.RTVs[i];
      if (i >= pipeline->num_render_targets) {
        DXMT_MSC_REJECT(rtv, "RTV %u bound beyond the pipeline's %u targets", i, pipeline->num_render_targets)
        continue;
      }
      if (pipeline->rt_formats[i] == WMTPixelFormatInvalid) {
        DXMT_MSC_REJECT(rtv, "RTV %u bound to a slot the pipeline leaves empty", i)
        continue;
      }
      DXMT_MSC_REJECT(!rtv, "RTV %u unbound", i)
      DXMT_MSC_REJECT(rtv->pixelFormat() != pipeline->rt_formats[i], "RTV %u format %u, pipeline expects %u", i,
                         unsigned(rtv->pixelFormat()), unsigned(pipeline->rt_formats[i]))
      DXMT_MSC_REJECT(rtv->description().RenderTargetArrayLength || rtv->description().DepthPlane,
                         "RTV %u is an array or 3D slice", i)
    }
    DXMT_MSC_REJECT(has_depth && !dsv, "depth/stencil view unbound")
    DXMT_MSC_REJECT(has_depth && dsv->pixelFormat() != pipeline->depth_format,
                       "depth/stencil format %u, pipeline expects %u", unsigned(dsv->pixelFormat()),
                       unsigned(pipeline->depth_format))
    DXMT_MSC_REJECT(has_depth && dsv->readonlyFlags(), "read-only depth/stencil view")
    DXMT_MSC_REJECT(has_depth && dsv->description().RenderTargetArrayLength, "depth/stencil view is an array")
    DXMT_MSC_REJECT(!has_depth && dsv, "depth/stencil view bound to a color-only pipeline")
    DXMT_MSC_REJECT(om.SampleCount != 1, "%u samples", unsigned(om.SampleCount))
    DXMT_MSC_REJECT(om.MaxUAVBinding > om.MinUAVBinding, "UAVs bound")
    DXMT_MSC_REJECT(om.SampleMask != ~0u, "sample mask 0x%x", unsigned(om.SampleMask))
    DXMT_MSC_REJECT(state.Rasterizer.NumViewports != 1, "%u viewports", unsigned(state.Rasterizer.NumViewports))
    DXMT_MSC_REJECT(!vb.test_bound(0), "vertex buffer 0 unbound")
    DXMT_MSC_REJECT(vb[0].Stride != pipeline->vertex_stride, "vertex stride %u, pipeline expects %u",
                       unsigned(vb[0].Stride), pipeline->vertex_stride)
    DXMT_MSC_REJECT(pipeline->instance_stride && !vb.test_bound(1), "instance buffer (slot 1) unbound")
    DXMT_MSC_REJECT(pipeline->instance_stride && vb[1].Stride != pipeline->instance_stride,
                       "instance stride %u, pipeline expects %u", unsigned(vb[1].Stride), pipeline->instance_stride)
    DXMT_MSC_REJECT(pipeline->instance_stride &&
                       uint64_t(vb[1].Offset) + (uint64_t(start_instance) + instance_count) * pipeline->instance_stride >
                           vb[1].Buffer->buffer()->length(),
                       "instances past the end of the instance buffer")
    DXMT_MSC_REJECT(!non_indexed && !ia.IndexBuffer, "index buffer unbound")
    // Points stay on DXMT: the converted vertex shader writes no point size,
    // and Metal leaves it undefined where D3D11 draws one pixel.
    WMTPrimitiveType primitive = WMTPrimitiveTypeTriangle;
    uint32_t control_points = 0;
    DXMT_MSC_REJECT(ia.Topology == D3D11_PRIMITIVE_TOPOLOGY_POINTLIST ||
                           !to_metal_primitive_type(ia.Topology, primitive, control_points) || control_points ||
                           to_metal_primitive_topology(ia.Topology) == WMTPrimitiveTopologyClassUnspecified,
                       "topology %u", unsigned(ia.Topology))
    DXMT_MSC_REJECT(!non_indexed && ia.IndexBufferFormat != DXGI_FORMAT_R16_UINT &&
                           ia.IndexBufferFormat != DXGI_FORMAT_R32_UINT,
                       "index format %u", unsigned(ia.IndexBufferFormat))
    DXMT_MSC_REJECT(state.ShaderStages[PipelineStage::Geometry].Shader ||
                       state.ShaderStages[PipelineStage::Hull].Shader || state.ShaderStages[PipelineStage::Domain].Shader,
                       "geometry or tessellation shader bound")
    DXMT_MSC_REJECT(state.StreamOutput.Targets.any_bound(), "stream output bound")
    auto *blend_state = om.BlendState ? om.BlendState : ctx_->default_blend_state;
    D3D11_BLEND_DESC1 blend{};
    blend_state->GetDesc1(&blend);
    auto* rasterizer_state = state.Rasterizer.RasterizerState ? state.Rasterizer.RasterizerState : ctx_->default_rasterizer_state;
    D3D11_RASTERIZER_DESC1 rasterizer{};
    rasterizer_state->GetDesc1(&rasterizer);
    // A depth-only pass has no color attachment for blend state to affect.
    bool opaque = true;
    if (pipeline->num_render_targets) {
      DXMT_MSC_REJECT(blend.AlphaToCoverageEnable, "alpha to coverage")
      DXMT_MSC_REJECT(blend_state->IsDualSourceBlending(), "dual-source blending")
      for (UINT i = 0; i < pipeline->num_render_targets; ++i) {
        const auto &color = blend.RenderTarget[blend.IndependentBlendEnable ? i : 0];
        DXMT_MSC_REJECT(color.LogicOpEnable, "logic op on RTV %u", i)
        // Attachments the shader does not write are masked off in every variant.
        if (!(pipeline->written_targets & (1u << i)))
          continue;
        if (color.BlendEnable || color.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL)
          opaque = false;
      }
    }
    DXMT_MSC_REJECT(rasterizer.FillMode != D3D11_FILL_SOLID, "wireframe fill")
    DXMT_MSC_REJECT(rasterizer.ForcedSampleCount, "forced sample count %u", unsigned(rasterizer.ForcedSampleCount))
    auto* depth_state = om.DepthStencilState ? om.DepthStencilState : ctx_->default_depth_stencil_state;
    // The attachment planes, bound depth/stencil state and stencil reference
    // are carried into the MSC pass as they are, including for depth-only
    // draws that only test depth, write stencil or count for a query.

    struct MSCScratchGuard {
      std::vector<MSCResource> &vs;
      std::vector<MSCResource> &ps;
      ~MSCScratchGuard() {
        vs.clear();
        ps.clear();
      }
    } msc_scratch_guard{msc_vs_scratch_, msc_ps_scratch_};
    msc_vs_scratch_.clear();
    msc_ps_scratch_.clear();
    UINT resource_slot = 0;
    const char *resource_error =
        CollectMSCResources<PipelineStage::Vertex>(pipeline->bindings[0], msc_vs_scratch_, resource_slot);
    DXMT_MSC_REJECT(resource_error, "vertex slot %u: %s", resource_slot, resource_error)
    resource_error = CollectMSCResources<PipelineStage::Pixel>(pipeline->bindings[1], msc_ps_scratch_, resource_slot);
    DXMT_MSC_REJECT(resource_error, "pixel slot %u: %s", resource_slot, resource_error)

    auto &vp = state.Rasterizer.viewports[0];
    bool index32 = ia.IndexBufferFormat == DXGI_FORMAT_R32_UINT;
    uint64_t index_size = index32 ? 4 : 2;
    uint64_t index_offset = ia.IndexBufferOffset + uint64_t(desc->StartIndex) * index_size;
    DXMT_MSC_REJECT(!non_indexed &&
                           index_offset + uint64_t(desc->IndexCount) * index_size > ia.IndexBuffer->buffer()->length(),
                       "indices past the end of the index buffer")
    DXMT_MSC_REJECT(non_indexed && uint64_t(vb[0].Offset) + (uint64_t(desc->StartIndex) + desc->IndexCount) *
                                              pipeline->vertex_stride > vb[0].Buffer->buffer()->length(),
                       "vertices past the end of the vertex buffer")
    DXMT_MSC_REJECT(vb[0].Offset >= vb[0].Buffer->buffer()->length(), "vertex offset past the end of the buffer")

    // Blend state and write mask are baked into a pipeline variant, as for
    // translated pipelines.
    WMT::Reference<WMT::RenderPipelineState> pso = pipeline->pso;
    if (!opaque) {
      auto key = MSCBlendKey(blend, pipeline->num_render_targets, pipeline->written_targets);
      auto variant = pipeline->blend_variants.find(key);
      if (variant == pipeline->blend_variants.end()) {
        auto pool = WMT::MakeAutoreleasePool();
        WMTRenderPipelineInfo info = pipeline->info;
        info.vertex_attributes.set(pipeline->attributes.data());
        blend_state->SetupMetalPipelineDescriptor((WMTRenderPipelineBlendInfo *)&info, pipeline->num_render_targets,
                                                  pipeline->written_targets);
        WMT::Reference<WMT::Error> error;
        auto created = ctx_->device->GetPipelineStore().create(ctx_->device->GetMTLDevice(), info, error);
        if (!created)
          ERR("DrawMSCIndexed: blend pipeline: ", error ? error.description().getUTF8String() : "unknown error");
        variant = pipeline->blend_variants.emplace(std::move(key), std::move(created)).first;
      }
      DXMT_MSC_REJECT(!variant->second, "blend pipeline creation failed")
      pso = variant->second;
    }
#undef DXMT_MSC_REJECT

    // Same rules as a translated draw's scissor.
    const UINT rt_width = om.RenderTargetWidth ? om.RenderTargetWidth : UINT(vp.Width);
    const UINT rt_height = om.RenderTargetHeight ? om.RenderTargetHeight : UINT(vp.Height);
    WMTScissorRect scissor{0, 0, rt_width, rt_height};
    if (rasterizer.ScissorEnable) {
      scissor = {0, 0, 0, 0};
      if (state.Rasterizer.NumScissorRects) {
        const auto &rect = state.Rasterizer.scissor_rects[0];
        LONG left = std::clamp(rect.left, (LONG)0, (LONG)rt_width);
        LONG top = std::clamp(rect.top, (LONG)0, (LONG)rt_height);
        LONG right = std::clamp(rect.right, left, (LONG)rt_width);
        LONG bottom = std::clamp(rect.bottom, top, (LONG)rt_height);
        scissor = {uint64_t(left), uint64_t(top), uint64_t(right - left), uint64_t(bottom - top)};
      }
    }

    wmtcmd_render_setrasterizerstate msc_rasterizer{};
    msc_rasterizer.type = WMTRenderCommandSetRasterizerState;
    rasterizer_state->SetupRasterizerState(msc_rasterizer);
    const auto planar_flags = DepthStencilPlanarFlags(pipeline->depth_format);
    WMT::Reference<WMT::DepthStencilState> msc_depth_state = depth_state->GetDepthStencilState(planar_flags);
    static constexpr WCHAR kMSCGbufferLabel[] = {'M','S','C',' ','G','-','b','u','f','f','e','r',0};
    const auto msc_label = CaptureState::enabled() && pipeline->num_render_targets > 1
        ? ctx_->DebugLabel(kMSCGbufferLabel) : NULL_OBJECT_HANDLE;
    // One encoder for the whole attachment run. A new pass per draw gives
    // each draw two encoder IDs, and the vertex fence then splits the run
    // every 33 draws, storing the G-buffer or shadow map out of tile memory.
    if (!ctx_->OpenMSCRenderPass())
      return E_FAIL;
    const size_t vs_resource_count = msc_vs_scratch_.size();
    const size_t ps_resource_count = msc_ps_scratch_.size();
    auto msc_resources = ctx_->template AllocateCommandData<MSCResource>(vs_resource_count + ps_resource_count);
    for (size_t i = 0; i < vs_resource_count; ++i)
      msc_resources[i] = std::move(msc_vs_scratch_[i]);
    for (size_t i = 0; i < ps_resource_count; ++i)
      msc_resources[vs_resource_count + i] = std::move(msc_ps_scratch_[i]);
    const uint64_t ps_table = (pipeline->table_size[0] + 63) & ~63ull;
    const uint64_t table_bytes = ps_table + pipeline->table_size[1];
    const uint64_t table_base = table_bytes ? ctx_->PreAllocateArgumentBuffer(table_bytes, 64) : 0;
    // Read before the capture list moves pipeline.
    const bool draw_params = pipeline->draw_params;
    const uint64_t draw_params_base = draw_params ? ctx_->PreAllocateArgumentBuffer(kMSCDrawParamsSize, 32) : 0;
    auto instances = pipeline->instance_stride ? vb[1].Buffer->buffer() : Rc<Buffer>{};
    const UINT instance_offset = pipeline->instance_stride ? vb[1].Offset : 0;
    ctx_->EmitOP([pipeline = std::move(pipeline), pso = std::move(pso), scissor,
                  blend_factor = std::array<float, 4>{om.BlendFactor[0], om.BlendFactor[1], om.BlendFactor[2],
                                                      om.BlendFactor[3]},
                  msc_resources = std::move(msc_resources), vs_resource_count,
                  msc_rasterizer, msc_label,
                  msc_depth_state = std::move(msc_depth_state), stencil_ref = om.StencilRef,
                  viewport = WMTViewport{vp.TopLeftX, vp.TopLeftY, vp.Width, vp.Height, vp.MinDepth, vp.MaxDepth},
                  vertices = vb[0].Buffer->buffer(), vertex_offset = vb[0].Offset,
                  instances = std::move(instances), instance_offset, instance_count, start_instance,
                  indices = non_indexed ? Rc<Buffer>{} : state.InputAssembler.IndexBuffer->buffer(), index_offset,
                  index32, non_indexed, primitive,
                  count = desc->IndexCount, start_index = desc->StartIndex, base_vertex = desc->BaseVertex,
                  table_base, draw_params, draw_params_base](ArgumentEncodingContext &enc) mutable {
      const uint64_t vs_table = 0, ps_table = (pipeline->table_size[0] + 63) & ~63ull;
      if (msc_label)
        enc.pushDebugGroup(msc_label);
      auto *encoder = enc.currentRenderEncoder();
      auto &last = encoder->msc;
      // The first MSC draw on an encoder sets the visibility mode
      // explicitly: a merged pass may still count for an earlier draw's query.
      // Later ones follow the query state like translated draws.
      enc.bumpVisibilityResultOffset(!(last.valid & kMSCStateVisibility));
      enc.resolveRenderPassBarrier();

      // Send only state that differs from what the encoder has. A translated
      // draw or tile barrier in between clears the bits it overwrote.
      const uint8_t valid = last.valid;
      if (!(valid & kMSCStatePSO) || last.pso != pso.handle) {
        auto &setpso = enc.encodeRenderCommand<wmtcmd_render_setpso>();
        setpso.type = WMTRenderCommandSetPSO;
        setpso.pso = pso;
        last.pso = pso.handle;
      }

      constexpr size_t raster_offset = offsetof(wmtcmd_render_setrasterizerstate, fill_mode);
      constexpr size_t raster_size = sizeof(wmtcmd_render_setrasterizerstate) - raster_offset;
      if (!(valid & kMSCStateRasterizer) ||
          memcmp((const char *)&last.rasterizer + raster_offset, (const char *)&msc_rasterizer + raster_offset,
                 raster_size)) {
        auto &setraster = enc.encodeRenderCommand<wmtcmd_render_setrasterizerstate>();
        setraster = msc_rasterizer;
        last.rasterizer = msc_rasterizer;
      }

      const bool depth_changed = !(valid & kMSCStateDepthStencil) || last.dsso != msc_depth_state.handle ||
                                 last.stencil_ref != stencil_ref;
      if (!(valid & kMSCStateBlend) || memcmp(last.blend, blend_factor.data(), sizeof(last.blend))) {
        auto &setblend = enc.encodeRenderCommand<wmtcmd_render_setblendcolor>();
        setblend.type = WMTRenderCommandSetBlendFactorAndStencilRef;
        setblend.red = blend_factor[0];
        setblend.green = blend_factor[1];
        setblend.blue = blend_factor[2];
        setblend.alpha = blend_factor[3];
        setblend.stencil_ref = stencil_ref;
        memcpy(last.blend, blend_factor.data(), sizeof(last.blend));
      }
      if (depth_changed) {
        auto &setdepth = enc.encodeRenderCommand<wmtcmd_render_setdsso>();
        setdepth.type = WMTRenderCommandSetDSSO;
        setdepth.dsso = msc_depth_state;
        setdepth.stencil_ref = stencil_ref;
        last.dsso = msc_depth_state.handle;
        last.stencil_ref = stencil_ref;
      }

      if (!(valid & kMSCStateViewport) || memcmp(&last.viewport, &viewport, sizeof(viewport))) {
        auto &setvp = enc.encodeRenderCommand<wmtcmd_render_setviewport>();
        setvp.type = WMTRenderCommandSetViewport;
        setvp.viewport = viewport;
        last.viewport = viewport;
      }

      // The pass may be merged with DXMT draws that left a scissor set.
      if (!(valid & kMSCStateScissor) || memcmp(&last.scissor, &scissor, sizeof(scissor))) {
        auto &setscissor = enc.encodeRenderCommand<wmtcmd_render_setscissorrect>();
        setscissor.type = WMTRenderCommandSetScissorRect;
        setscissor.scissor_rect = scissor;
        last.scissor = scissor;
      }
      last.valid = kMSCStatePSO | kMSCStateRasterizer | kMSCStateDepthStencil | kMSCStateBlend |
                   kMSCStateViewport | kMSCStateScissor | kMSCStateVisibility;

      auto res_span = msc_resources.span();
      EncodeMSCTable<PipelineStage::Vertex>(enc, res_span.subspan(0, vs_resource_count), table_base + vs_table);
      EncodeMSCTable<PipelineStage::Pixel>(enc, res_span.subspan(vs_resource_count), table_base + ps_table);
      // Vertex slot 2 is also DXMT's vertex-buffer table. Both draws use this
      // pass's argument buffer, so a later offset-only update stays valid.
      auto argbuf = enc.getFinalArgumentBuffer();
      for (auto [command, offset] : {std::pair{WMTRenderCommandSetVertexBuffer, vs_table},
                                     std::pair{WMTRenderCommandSetFragmentBuffer, ps_table}}) {
        if (!pipeline->table_size[command == WMTRenderCommandSetFragmentBuffer])
          continue;
        auto &setbuf = enc.encodeRenderCommand<wmtcmd_render_setbuffer>();
        setbuf.type = command;
        setbuf.buffer = argbuf;
        setbuf.offset = enc.getFinalArgumentBufferOffset(table_base + offset);
        setbuf.index = kMSCTopLevelBufferIndex;
      }
      if (draw_params) {
        // What IRRuntimeDrawIndexedPrimitives passes with setVertexBytes: the
        // D3D11 draw arguments at slot 4 and the converter's index type at
        // slot 5. Slot 5 is DXMT's stream-output table; it stays on this
        // pass's argument buffer, so a later offset-only update is still valid.
        // A non-indexed draw passes IRRuntimeDrawArgument and index type 0
        // (kIRNonIndexedDraw), as IRRuntimeDrawPrimitives does.
        auto *args = enc.getMappedArgumentBuffer<uint32_t>(draw_params_base);
        args[0] = count;
        args[1] = instance_count;
        args[2] = start_index;
        args[3] = non_indexed ? start_instance : std::bit_cast<uint32_t>(base_vertex);
        args[4] = non_indexed ? 0 : start_instance;
        *enc.getMappedArgumentBuffer<uint16_t>(draw_params_base + kMSCDrawInfoOffset) =
            non_indexed ? 0 : index32 ? 2 : 1;
        for (auto [index, offset] : {std::pair{kMSCDrawArgumentsIndex, uint64_t(0)},
                                     std::pair{kMSCDrawInfoIndex, kMSCDrawInfoOffset}}) {
          auto &setbuf = enc.encodeRenderCommand<wmtcmd_render_setbuffer>();
          setbuf.type = WMTRenderCommandSetVertexBuffer;
          setbuf.buffer = argbuf;
          setbuf.offset = enc.getFinalArgumentBufferOffset(draw_params_base + offset);
          setbuf.index = index;
        }
      }

      auto [vb_allocation, vb_sub] =
          enc.access<PipelineStage::Vertex>(vertices, vertex_offset, vertices->length() - vertex_offset, ResourceAccess::Read);
      auto &setvb = enc.encodeRenderCommand<wmtcmd_render_setbuffer>();
      setvb.type = WMTRenderCommandSetVertexBuffer;
      setvb.buffer = vb_allocation->buffer();
      setvb.offset = vb_sub + vertex_offset;
      setvb.index = kMSCVertexBufferIndex;
      if (instances.ptr()) {
        auto [ivb_allocation, ivb_sub] = enc.access<PipelineStage::Vertex>(
            instances, instance_offset, instances->length() - instance_offset, ResourceAccess::Read);
        auto &setivb = enc.encodeRenderCommand<wmtcmd_render_setbuffer>();
        setivb.type = WMTRenderCommandSetVertexBuffer;
        setivb.buffer = ivb_allocation->buffer();
        setivb.offset = ivb_sub + instance_offset;
        setivb.index = kMSCVertexBufferIndex + 1;
      }

      if (non_indexed) {
        auto &draw = enc.encodeRenderCommand<wmtcmd_render_draw>();
        draw.type = WMTRenderCommandDraw;
        draw.primitive_type = primitive;
        draw.vertex_start = start_index;
        draw.vertex_count = count;
        draw.instance_count = instance_count;
        draw.base_instance = start_instance;
      } else {
        auto [ib_allocation, ib_sub] = enc.access<PipelineStage::Vertex>(indices, index_offset,
                                                                         indices->length() - index_offset,
                                                                         ResourceAccess::Read);
        auto &draw = enc.encodeRenderCommand<wmtcmd_render_draw_indexed>();
        draw.type = WMTRenderCommandDrawIndexed;
        draw.primitive_type = primitive;
        draw.index_type = index32 ? WMTIndexTypeUInt32 : WMTIndexTypeUInt16;
        draw.index_count = count;
        draw.index_buffer = ib_allocation->buffer();
        draw.index_buffer_offset = ib_sub + index_offset;
        draw.instance_count = instance_count;
        draw.base_vertex = base_vertex;
        draw.base_instance = start_instance;
      }
      if (msc_label)
        enc.popDebugGroup();
    });
    ctx_->MSCDrawOverwrotePipeline();
    return S_OK;
  }

  void STDMETHODCALLTYPE BeginUAVOverlap() final {
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    ctx_->EmitOP([](ArgumentEncodingContext &enc) {
      enc.setIntrapassBarrierControl(kIntrapassControlBitIgnoreUAVWaW);
    });
  }

  void STDMETHODCALLTYPE EndUAVOverlap() final {
    std::lock_guard<typename ContextInternalState::device_mutex_t> lock(ctx_->mutex);
    ctx_->EmitOP([](ArgumentEncodingContext &enc) {
      enc.setIntrapassBarrierControl(0);
    });
  }

  virtual HRESULT STDMETHODCALLTYPE
  CheckFeatureSupport(MTL_FEATURE Feature, void *pFeatureSupportData, UINT FeatureSupportDataSize) final {
    if (!pFeatureSupportData)
      return E_INVALIDARG;
    switch (Feature) {
    case MTL_FEATURE_METALFX_SPATIAL_SCALER: {
      if (FeatureSupportDataSize != sizeof(BOOL))
        return E_INVALIDARG;
      *reinterpret_cast<BOOL *>(pFeatureSupportData) = FALSE;
      return S_OK;
    }
    case MTL_FEATURE_METALFX_TEMPORAL_SCALER: {
      if (FeatureSupportDataSize != sizeof(BOOL))
        return E_INVALIDARG;
      *reinterpret_cast<BOOL *>(pFeatureSupportData) = ctx_->device->GetMTLDevice().supportsFXTemporalScaler();
      return S_OK;
    }
    case MTL_FEATURE_METALFX_FRAME_INTERPOLATION: {
      if (FeatureSupportDataSize != sizeof(BOOL)) return E_INVALIDARG;
#ifdef __APPLE__
      *reinterpret_cast<BOOL *>(pFeatureSupportData) = WMTFrameInterpolationSupported(ctx_->device->GetMTLDevice());
#else
      *reinterpret_cast<BOOL *>(pFeatureSupportData) = FALSE;
#endif
      return S_OK;
    }
    }
    return E_INVALIDARG;
  };

private:

  MTLD3D11DeviceContextImplBase<ContextInternalState> *ctx_;
  std::vector<MSCResource> msc_vs_scratch_;
  std::vector<MSCResource> msc_ps_scratch_;
  bool capture_next_temporal_ = false;
  std::vector<CachedTemporalScaler> scaler_cache_;
  std::unordered_map<uint64_t, std::shared_ptr<MSCPipeline>> msc_pipelines_;
  uint64_t next_msc_pipeline_ = 1;
  Rc<TemporalScaler> active_temporal_scaler_;
  uint64_t active_temporal_scaler_frame_ = 0;
  std::array<uint32_t, 4> active_temporal_scaler_size_{};
#ifdef __APPLE__
  Rc<FrameInterpolator> frame_interpolator_;
  std::shared_ptr<FrameInterpolationState> frame_interpolation_state_ = std::make_shared<FrameInterpolationState>();
#endif
};

struct used_dynamic_buffer {
  Rc<DynamicBuffer> buffer;
  Rc<BufferAllocation> allocation;
  uint32_t suballocation;
  bool latest;
};

struct used_dynamic_lineartexture {
  Rc<DynamicLinearTexture> texture;
  Rc<TextureAllocation> allocation;
  bool latest;
};

class MTLD3D11CommandList : public ManagedDeviceChild<ID3D11CommandList> {
public:
  MTLD3D11CommandList(MTLD3D11Device *pDevice, MTLD3D11CommandListPoolBase *pPool, UINT context_flag) :
      ManagedDeviceChild(pDevice),
      context_flag(context_flag),
      cmdlist_pool(pPool),
      staging_allocator({pDevice->GetMTLDevice(), WMTResourceOptionCPUCacheModeWriteCombined |
                                       WMTResourceHazardTrackingModeUntracked | WMTResourceStorageModeManaged, false
      }),
      cpu_command_allocator({}) {};

  ~MTLD3D11CommandList() {
    Reset();
  }

  void Recycle() final {
    Reset();
    cmdlist_pool->RecycleCommandList(this);
  }

  void
  Reset() {
    auto current_seq_id = m_parent->GetDXMTDevice().queue().CurrentSeqId();

    while (!used_dynamic_buffers.empty()) {
      auto &buffer = used_dynamic_buffers.back();
      buffer.buffer->recycle(current_seq_id, std::move(buffer.allocation));
      used_dynamic_buffers.pop_back();
    }
    while (!used_dynamic_lineartextures.empty()) {
      auto &texture = used_dynamic_lineartextures.back();
      texture.texture->recycle(current_seq_id, std::move(texture.allocation));
      used_dynamic_lineartextures.pop_back();
    }
    read_staging_resources.clear();
    written_staging_resources.clear();
    visibility_query_count = 0;
    issued_visibility_query.clear();
    issued_event_query.clear();
    issued_timestamp_query.clear();
    list.reset();
    staging_allocator.free_blocks(~0uLL);
    cpu_command_allocator.free_blocks(~0uLL);

    promote_flush = false;
  };

  HRESULT
  STDMETHODCALLTYPE
  QueryInterface(REFIID riid, void **ppvObject) override {
    if (ppvObject == nullptr)
      return E_POINTER;

    *ppvObject = nullptr;

    if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3D11DeviceChild) || riid == __uuidof(ID3D11CommandList)) {
      *ppvObject = ref(this);
      return S_OK;
    }

    if (logQueryInterfaceError(__uuidof(ID3D11CommandList), riid)) {
      WARN("D3D11CommandList: Unknown interface query ", str::format(riid));
    }
    return E_NOINTERFACE;
  }

  UINT
  STDMETHODCALLTYPE
  GetContextFlags() override {
    return context_flag;
  };

#pragma region DeferredContext-related

  template <typename T>
  moveonly_list<T>
  AllocateCommandData(size_t n) {
    return moveonly_list<T>((T *)allocate_cpu_heap(sizeof(T) * n, alignof(T)), n);
  }

  std::tuple<WMT::Buffer, uint64_t>
  AllocateStagingBuffer(size_t size, size_t alignment) {
    auto [block, offset] = staging_allocator.allocate(1, 0, size, alignment);
    return {block.buffer, offset};
  }

  void *
  allocate_cpu_heap(size_t size, size_t alignment) {
    auto [block, offset] = cpu_command_allocator.allocate(1, 0, size, alignment);
    return ptr_add(block.ptr, offset);
  }

  template <typename T>
  T *
  allocate_cpu_heap() {
    return (T *)allocate_cpu_heap(sizeof(T), alignof(T));
  }

  template <CommandWithContext<ArgumentEncodingContext> cmd>
  void Emit(cmd &&fn) {
    list.emit(std::forward<cmd>(fn),
              allocate_cpu_heap(list.calculateCommandSize<cmd>(), 16));
  }

#pragma endregion

#pragma region ImmediateContext-related

  void Execute(ArgumentEncodingContext& ctx) {
    list.execute(ctx);
  };

#pragma endregion

  bool promote_flush = false;

  std::vector<used_dynamic_buffer> used_dynamic_buffers;
  std::vector<used_dynamic_lineartexture> used_dynamic_lineartextures;
  std::vector<Rc<StagingResource>> read_staging_resources;
  std::vector<Rc<StagingResource>> written_staging_resources;
  uint32_t visibility_query_count = 0;
  std::vector<std::pair<Com<MTLD3D11OcclusionQuery>, uint32_t>> issued_visibility_query;
  std::vector<Com<MTLD3D11EventQuery>> issued_event_query;
  std::vector<Com<MTLD3D11TimestampQuery>> issued_timestamp_query;

private:
  UINT context_flag;
  MTLD3D11CommandListPoolBase *cmdlist_pool;

  CommandList<ArgumentEncodingContext> list;

  RingBumpState<StagingBufferBlockAllocator, kStagingBlockSizeForDeferredContext> staging_allocator;
  RingBumpState<HostBufferBlockAllocator, kStagingBlockSizeForDeferredContext, dxmt::null_mutex> cpu_command_allocator; 

};

} // namespace dxmt

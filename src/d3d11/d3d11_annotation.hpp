#pragma once
#include "d3d11_1.h"
#include "d3d11_2.h"
#include "dxmt_capture.hpp"

namespace dxmt {

/**
Forwards to the owning context's ID3D11DeviceContext2 annotation methods, which
record Metal debug groups. Active only while Metal capture is enabled.
*/
class D3D11UserDefinedAnnotation : public ID3DUserDefinedAnnotation {
public:
  D3D11UserDefinedAnnotation(ID3D11DeviceContext2 *container) : container_(container) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                           void **ppvObject) override {
    return container_->QueryInterface(riid, ppvObject);
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return container_->AddRef(); }

  ULONG STDMETHODCALLTYPE Release() override { return container_->Release(); }

  INT STDMETHODCALLTYPE BeginEvent(LPCWSTR Name) override {
    if (!CaptureState::enabled())
      return -1;
    container_->BeginEventInt(Name, 0);
    return depth_++;
  }

  INT STDMETHODCALLTYPE EndEvent() override {
    if (!CaptureState::enabled() || !depth_)
      return -1;
    container_->EndEvent();
    return --depth_;
  }

  void STDMETHODCALLTYPE SetMarker(LPCWSTR Name) override {
    if (CaptureState::enabled())
      container_->SetMarkerInt(Name, 0);
  }

  WINBOOL STDMETHODCALLTYPE GetStatus() override { return CaptureState::enabled(); }

private:
  ID3D11DeviceContext2 *container_;
  INT depth_ = 0;
};

} // namespace dxmt

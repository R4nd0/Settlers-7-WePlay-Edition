#pragma once
// x64 SDK worker only: NVIDIA DLSS Frame Generation (NGX feature, no Streamline)
// computes the frame between two real ones. It shows nothing itself: the FFX
// swap chain of FramePresenter paces and presents the result. Needs an RTX 40 or
// newer and NGX already initialised on this device by the DLSS upscaler.
#include "on12_frame_generation.h"
#include <memory>

namespace On12Graphics::Reconstruction {
class DlssGenerator {
public:
    DlssGenerator();~DlssGenerator();DlssGenerator(const DlssGenerator&)=delete;DlssGenerator& operator=(const DlssGenerator&)=delete;
    // DXGI_ERROR_UNSUPPORTED: this card or driver does not offer it. The queue is the one Record's lists run on.
    HRESULT Initialize(ID3D12Device*,ID3D12CommandQueue*,const PresenterConfig&);
    // All inputs in COMMON before and after; the generated frame lands in Output (COMMON).
    HRESULT Record(ID3D12GraphicsCommandList*,const GenerationInputs&);
    ID3D12Resource* Output()const;
    void Shutdown()noexcept;
    std::uint32_t LastResult()const{return last_;}
private:struct Impl;std::unique_ptr<Impl> impl_;std::uint32_t last_=0;
};
}

// DlssBackend for the WePlay release worker (on12_product_worker_build.ps1).
// The release ships no NVIDIA NGX/DLSS code or runtime
// (docs/ON12-PRODUCT-INTEGRATION.md); the provider then always uses FSR.
#include "on12_dlss_backend.h"

namespace On12Graphics::Reconstruction {
struct DlssBackend::Impl {};
DlssBackend::DlssBackend() { info_.selected = "DLSS unavailable"; }
DlssBackend::~DlssBackend() = default;
HRESULT DlssBackend::Initialize(ID3D12Device*, const std::wstring&, const std::wstring&, const BackendConfig&) { return E_NOTIMPL; }
HRESULT DlssBackend::Record(ID3D12GraphicsCommandList*, const BackendFrame&) { return E_NOTIMPL; }
HRESULT DlssBackend::Commit(ID3D12Fence*, std::uint64_t) { return E_NOTIMPL; }
void DlssBackend::Abort() noexcept {}
HRESULT DlssBackend::Shutdown() { return S_OK; }
}

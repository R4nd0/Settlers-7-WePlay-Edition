#pragma once
#include "on12_fsr_backend.h"
#include "on12_dlss_backend.h"
namespace On12Graphics::Reconstruction {
enum class ProviderChoice:std::uint32_t {FsrAutomatic=1,Fsr31=2,Fsr41=3,Automatic=4,Dlss=5,Fsr23=6};
struct ProviderInfo {
    std::string selected,description,skipped;std::vector<std::string> available;unsigned family=0;bool still_view=false;  // family: FSR generation, 0 for DLSS; still_view: calms a running jitter at rest
    std::uint64_t recorded=0,committed=0,calmed=0;
    bool dlss_attempted=false,fallback_used=false,retire_required=false;
    HRESULT dlss_result=S_FALSE;std::uint32_t dlss_requirements=0,dlss_init=0;
};
class Provider {
public:
    HRESULT Initialize(ID3D12Device*,const std::wstring& directory,const std::wstring& cache,const BackendConfig&,ProviderChoice,FsrFixture={});
    HRESULT Record(ID3D12GraphicsCommandList*,const BackendFrame&);HRESULT Commit(ID3D12Fence*,std::uint64_t);
    HRESULT Shutdown();void Abort()noexcept;const ProviderInfo& Info()const noexcept{return info_;}
private:
    enum class Active{None,Fsr,Dlss};Active active_=Active::None;DWORD owner_=0;FsrBackend fsr_;DlssBackend dlss_;ProviderInfo info_;
    void Snapshot();
};
}

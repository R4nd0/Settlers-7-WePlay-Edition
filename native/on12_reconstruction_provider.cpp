#include "on12_reconstruction_provider.h"
namespace On12Graphics::Reconstruction {
void Provider::Snapshot(){
    if(active_==Active::Fsr){const auto& value=fsr_.Info();info_.calmed=value.calmed;info_.recorded=value.recorded;info_.committed=value.committed;info_.retire_required=value.retire_required;}
    if(active_==Active::Dlss){const auto& value=dlss_.Info();info_.recorded=value.recorded;info_.committed=value.committed;info_.retire_required=value.retire_required;}
}
HRESULT Provider::Initialize(ID3D12Device* device,const std::wstring& directory,const std::wstring& cache,const BackendConfig& config,ProviderChoice choice,FsrFixture fixture){
    if(owner_||!device||!ValidBackendConfig(config)||choice<ProviderChoice::FsrAutomatic||choice>ProviderChoice::Fsr23)return E_INVALIDARG;
    owner_=GetCurrentThreadId();
    std::string refused;
    if(choice==ProviderChoice::Automatic||choice==ProviderChoice::Dlss){
        info_.dlss_attempted=true;info_.dlss_result=dlss_.Initialize(device,directory,cache,config);const auto& query=dlss_.Info();info_.dlss_requirements=query.requirements_result;info_.dlss_init=query.init_result;
        if(info_.dlss_result==S_OK){active_=Active::Dlss;info_.selected=info_.description=query.selected;return S_OK;}
        // Fallback is allowed before any DLSS frame/feature creation, and only
        // after its initialization state has been cleanly released.
        const auto cleaned=dlss_.Shutdown();if(FAILED(cleaned)){info_.retire_required=true;return cleaned;}
        if(choice==ProviderChoice::Dlss)return info_.dlss_result;
        refused=info_.dlss_result==DXGI_ERROR_UNSUPPORTED||info_.dlss_result==E_NOTIMPL?"DLSS not offered":"DLSS failed 1";
    }
    active_=Active::Fsr;const auto selected=choice==ProviderChoice::Fsr31?FsrSelection::Analytic31:choice==ProviderChoice::Fsr41?FsrSelection::MachineLearning41:choice==ProviderChoice::Fsr23?FsrSelection::Fsr23:FsrSelection::Automatic;
    const auto result=fsr_.Initialize(device,directory+L"\\amd_fidelityfx_loader_dx12.dll",config,selected,fixture);Snapshot();
    const auto& fsr=fsr_.Info();info_.available=fsr.available;info_.skipped=refused;if(!fsr.skipped.empty())info_.skipped+=(refused.empty()?"":", ")+FsrSkipText(fsr.skipped);
    if(result==S_OK){info_.selected=fsr.selected;info_.family=fsr.family;info_.still_view=fsr.still_view;info_.description=info_.skipped.empty()?fsr.selected:fsr.selected+" ("+info_.skipped+")";info_.fallback_used=info_.dlss_attempted;}return result;
}
HRESULT Provider::Record(ID3D12GraphicsCommandList* list,const BackendFrame& frame){
    if(GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;const auto result=active_==Active::Fsr?fsr_.Record(list,frame):active_==Active::Dlss?dlss_.Record(list,frame):E_UNEXPECTED;Snapshot();return result;
}
HRESULT Provider::Commit(ID3D12Fence* fence,std::uint64_t value){
    if(GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;const auto result=active_==Active::Fsr?fsr_.Commit(fence,value):active_==Active::Dlss?dlss_.Commit(fence,value):E_UNEXPECTED;Snapshot();return result;
}
HRESULT Provider::Shutdown(){
    if(!owner_)return S_OK;if(GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;const auto result=active_==Active::Fsr?fsr_.Shutdown():active_==Active::Dlss?dlss_.Shutdown():S_OK;Snapshot();if(SUCCEEDED(result))active_=Active::None;return result;
}
void Provider::Abort()noexcept{if(active_==Active::Fsr)fsr_.Abort();if(active_==Active::Dlss)dlss_.Abort();info_.retire_required=true;}
}

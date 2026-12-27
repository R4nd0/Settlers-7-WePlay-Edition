#pragma once
#include "on12_reconstruction_backend.h"
#include <memory>
#include <mutex>
#include <string>

namespace On12Graphics::Reconstruction {
struct DlssInfo {
    std::uint32_t requirements_result=0,support=UINT32_MAX,init_result=0,capabilities_result=0,last_result=0;
    std::uint32_t minimum_driver_major=0,minimum_driver_minor=0,quality=0;
    std::uint32_t optimal_width=0,optimal_height=0,min_width=0,min_height=0,max_width=0,max_height=0;
    std::uint64_t recorded=0,committed=0;bool available=false,created=false,retire_required=false;
    std::string selected="DLSS NGX 310.9.16";
};
// NGX is not thread-safe: the upscaler and frame generation run on different threads.
inline std::mutex& NgxMutex(){static std::mutex value;return value;}
class DlssBackend {
public:
    DlssBackend();~DlssBackend();DlssBackend(const DlssBackend&)=delete;DlssBackend& operator=(const DlssBackend&)=delete;
    // Private, parent-verified SDK runtime directory and writable cache. The
    // custom project ID belongs to this integration; no third-party app ID.
    HRESULT Initialize(ID3D12Device*,const std::wstring& runtime,const std::wstring& cache,const BackendConfig&);
    // Feature creation and evaluation are recorded into the caller's list.
    HRESULT Record(ID3D12GraphicsCommandList*,const BackendFrame&);
    HRESULT Commit(ID3D12Fence*,std::uint64_t value);
    void Abort()noexcept;HRESULT Shutdown();const DlssInfo& Info()const noexcept{return info_;}
private:struct Impl;std::unique_ptr<Impl> impl_;DlssInfo info_;
};
}

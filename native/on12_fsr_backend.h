#pragma once
#include "on12_reconstruction_backend.h"
#include "on12_fsr_selection.h"
#include <memory>
#include <string>
#include <vector>

namespace On12Graphics::Reconstruction {
struct FsrInfo {std::vector<std::string> available;std::string selected;std::uint64_t version_id=0,recorded=0,committed=0,rested=0,calmed=0;bool still_view=false;
    std::uint32_t sdk_result=0,requirements_result=0,tuning_result=0;std::uint64_t required_resources=0,optional_resources=0;bool retire_required=false;
    unsigned family=0;std::vector<FsrSkip> skipped;};  // family of the running version; versions tried or missing before it
// Fixtures only: bit n hides family n from the offered list or refuses its creation.
struct FsrFixture {unsigned hide=0,refuse=0;const FsrTuning* tuning=nullptr;bool no_rest=false;};
class FsrBackend {
public:
    FsrBackend();~FsrBackend();FsrBackend(const FsrBackend&)=delete;FsrBackend& operator=(const FsrBackend&)=delete;
    // Loader/upscaler DLLs must be the parent's source-verified immutable SDK
    // payload. An absolute path avoids the process's general DLL search path.
    // Tries the versions in the order of on12_fsr_selection.h until one context
    // is created. Fails only when none is left.
    HRESULT Initialize(ID3D12Device*,const std::wstring& loader,const BackendConfig&,FsrSelection=FsrSelection::Automatic,FsrFixture={});
    HRESULT Record(ID3D12GraphicsCommandList*,const BackendFrame&);
    // Call only after ExecuteCommandLists and a successful same-queue Signal.
    HRESULT Commit(ID3D12Fence*,std::uint64_t value);
    void Abort()noexcept;
    HRESULT Shutdown();const FsrInfo& Info()const noexcept{return info_;}
private:struct Impl;std::unique_ptr<Impl> impl_;FsrInfo info_;
};
}

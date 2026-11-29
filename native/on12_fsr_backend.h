#pragma once
#include "on12_reconstruction_backend.h"
#include <memory>
#include <string>
#include <vector>

namespace On12Graphics::Reconstruction {
enum class FsrSelection {Automatic,Analytic31,MachineLearning41};
struct FsrInfo {std::vector<std::string> available;std::string selected;std::uint64_t version_id=0,recorded=0,committed=0;
    std::uint32_t sdk_result=0,requirements_result=0;std::uint64_t required_resources=0,optional_resources=0;bool retire_required=false;};
class FsrBackend {
public:
    FsrBackend();~FsrBackend();FsrBackend(const FsrBackend&)=delete;FsrBackend& operator=(const FsrBackend&)=delete;
    // Loader/upscaler DLLs must be the parent's source-verified immutable SDK
    // payload. An absolute path avoids the process's general DLL search path.
    HRESULT Initialize(ID3D12Device*,const std::wstring& loader,const BackendConfig&,FsrSelection=FsrSelection::Automatic);
    HRESULT Record(ID3D12GraphicsCommandList*,const BackendFrame&);
    // Call only after ExecuteCommandLists and a successful same-queue Signal.
    HRESULT Commit(ID3D12Fence*,std::uint64_t value);
    void Abort()noexcept;
    HRESULT Shutdown();const FsrInfo& Info()const noexcept{return info_;}
private:struct Impl;std::unique_ptr<Impl> impl_;FsrInfo info_;
};
}

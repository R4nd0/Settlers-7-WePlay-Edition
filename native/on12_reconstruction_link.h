#pragma once
#include "on12_reconstruction_worker_protocol.h"
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <stdexcept>

namespace On12Graphics::Reconstruction::Link {
using Microsoft::WRL::ComPtr;namespace W=WorkerWire;
inline void Need(bool okay,const char* what){if(!okay)throw std::runtime_error(what);}inline void HR(HRESULT hr,const char* what){Need(SUCCEEDED(hr),what);}
struct Handle{HANDLE value=nullptr;Handle()=default;explicit Handle(HANDLE h):value(h){};Handle(const Handle&)=delete;~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
inline std::uint64_t Started(HANDLE process){FILETIME a{},b{},c{},d{};Need(!!GetProcessTimes(process,&a,&b,&c,&d),"process creation time");return(static_cast<std::uint64_t>(a.dwHighDateTime)<<32)|a.dwLowDateTime;}
inline DWORD Parent(DWORD pid){Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));Need(snapshot.value!=INVALID_HANDLE_VALUE,"process snapshot");PROCESSENTRY32W row{};row.dwSize=sizeof(row);
    if(Process32FirstW(snapshot.value,&row))do{if(row.th32ProcessID==pid)return row.th32ParentProcessID;}while(Process32NextW(snapshot.value,&row));return 0;}
inline void Sibling(DWORD pid){const auto parent=Parent(GetCurrentProcessId());Need(parent&&Parent(pid)==parent,"SDK peer parent mismatch");}
inline W::Nonce Nonce(const wchar_t* text){Need(wcslen(text)==32,"session nonce length");W::Nonce result{};for(unsigned n=0;n<32;++n){const auto c=text[n];Need((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f'),"session nonce digit");result[n/8]=(result[n/8]<<4)|static_cast<unsigned>(c<=L'9'?c-L'0':c-L'a'+10);}return result;}
inline HANDLE Pipe(DWORD which){const auto h=GetStdHandle(which);Need(h&&h!=INVALID_HANDLE_VALUE&&GetFileType(h)==FILE_TYPE_PIPE,"private SDK pipe required");return h;}
inline void Read(void* output,DWORD bytes,DWORD timeout=INFINITE,HANDLE peer=nullptr){auto* target=static_cast<unsigned char*>(output);const auto pipe=Pipe(STD_INPUT_HANDLE);const auto deadline=GetTickCount64()+timeout;
    while(bytes){if(timeout!=INFINITE){DWORD available=0;Need(!!PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr),"SDK pipe closed");if(!available){Need(GetTickCount64()<deadline&&(!peer||WaitForSingleObject(peer,0)==WAIT_TIMEOUT),"SDK reply timeout or peer exit");Sleep(1);continue;}}
        DWORD got=0;Need(!!ReadFile(pipe,target,bytes,&got,nullptr)&&got,"SDK pipe read");target+=got;bytes-=got;}}
template<class T> inline T Receive(W::Type type,const W::Nonce& nonce,DWORD timeout=10000,HANDLE peer=nullptr){T result{};Read(&result,sizeof(result),timeout,peer);Need(W::Valid(result.header,type,sizeof(result),nonce),"SDK packet header");return result;}
inline bool ReadHeader(W::Header& header){auto* target=reinterpret_cast<unsigned char*>(&header);DWORD remaining=sizeof(header);while(remaining){DWORD got=0;
    const auto okay=ReadFile(Pipe(STD_INPUT_HANDLE),target,remaining,&got,nullptr);if(!okay||!got){const auto error=GetLastError();if(remaining==sizeof(header)&&(!got&&(okay||error==ERROR_BROKEN_PIPE||error==ERROR_PIPE_NOT_CONNECTED)))return false;Need(false,"partial SDK frame header or pipe error");}
    target+=got;remaining-=got;}return true;}
template<class T> inline void Send(const T& packet){DWORD bytes=0;Need(!!WriteFile(Pipe(STD_OUTPUT_HANDLE),&packet,sizeof(packet),&bytes,nullptr)&&bytes==sizeof(packet),"SDK pipe write");}
inline void Status(W::Type type,const W::Nonce& nonce,std::uint64_t sequence,std::uint64_t epoch,const std::string& provider,std::uint32_t shown=0){W::Status s;W::Stamp(s,type,nonce);s.shown=shown;s.sequence=sequence;s.epoch=epoch;strncpy_s(s.provider.data(),s.provider.size(),provider.c_str(),_TRUNCATE);Send(s);}
inline void CheckStatus(const W::Status& s,std::uint64_t sequence=0,std::uint64_t epoch=0){Need(!s.result&&!s.shown&&s.sequence==sequence&&s.epoch==epoch,"SDK peer status");}
inline void Report(const wchar_t* path,const std::string& text){Handle file(CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));Need(file.value!=INVALID_HANDLE_VALUE,"fresh SDK worker report");DWORD bytes=0;Need(!!WriteFile(file.value,text.data(),static_cast<DWORD>(text.size()),&bytes,nullptr)&&bytes==text.size(),"SDK worker report write");}
inline std::uint64_t Luid(LUID id){return(static_cast<std::uint64_t>(static_cast<std::uint32_t>(id.HighPart))<<32)|id.LowPart;}
inline ComPtr<ID3D12Device> Device(std::uint64_t luid=0){ComPtr<ID3D12Device> result;if(luid){ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> adapter;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"SDK adapter factory");const LUID id{static_cast<DWORD>(luid),static_cast<LONG>(luid>>32)};HR(factory->EnumAdapterByLuid(id,IID_PPV_ARGS(&adapter)),"SDK source adapter");HR(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&result)),"SDK device");}
    else HR(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&result)),"SDK producer device");return result;}
inline D3D12_RESOURCE_DESC Texture(const W::Bind& b,size_t role){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=role==W::Output?b.output_width:b.width;d.Height=role==W::Output?b.output_height:b.height;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;
    d.Format=role==W::Color||role==W::Output?DXGI_FORMAT_R16G16B16A16_FLOAT:role==W::Depth?DXGI_FORMAT_R32_FLOAT:role==W::Motion?DXGI_FORMAT_R16G16_FLOAT:DXGI_FORMAT_R8_UNORM;d.Flags=role==W::Output?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;return d;}
inline void CheckTexture(ID3D12Resource* resource,const W::Bind& b,size_t role){const auto a=resource->GetDesc(),d=Texture(b,role);Need(a.Dimension==d.Dimension&&a.Width==d.Width&&a.Height==d.Height&&a.Format==d.Format&&a.Flags==d.Flags&&a.SampleDesc.Count==1&&a.DepthOrArraySize==1&&a.MipLevels==1,"SDK shared resource description");}
inline void Barrier(ID3D12GraphicsCommandList* list,ID3D12Resource* resource,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};list->ResourceBarrier(1,&b);}
inline D3D12_HEAP_PROPERTIES Heap(D3D12_HEAP_TYPE type){D3D12_HEAP_PROPERTIES h{};h.Type=type;h.CreationNodeMask=h.VisibleNodeMask=1;return h;}
template<class T> inline ComPtr<T> Open(ID3D12Device* device,std::uint64_t raw){Need(Wire::Handle(raw),"SDK imported handle");Handle handle(reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(raw)));ComPtr<T> result;HR(device->OpenSharedHandle(handle.value,IID_PPV_ARGS(&result)),"open SDK shared object");return result;}
inline std::uint64_t Duplicate(ID3D12Device* device,ID3D12DeviceChild* object,HANDLE peer){Handle local;HR(device->CreateSharedHandle(object,nullptr,GENERIC_ALL,nullptr,&local.value),"create SDK shared handle");HANDLE remote=nullptr;Need(!!DuplicateHandle(GetCurrentProcess(),local.value,peer,&remote,0,FALSE,DUPLICATE_SAME_ACCESS),"duplicate SDK shared handle");const auto raw=static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(remote));Need(Wire::Handle(raw),"SDK remote handle range");return raw;}
struct SharedFrames {
    std::array<ComPtr<ID3D12Resource>,W::ResourceCount> textures;ComPtr<ID3D12Fence> ready,done;
    void Create(ID3D12Device* device,const W::Bind& b){const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);for(size_t r=0;r<textures.size();++r){const auto d=Texture(b,r);HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&textures[r])),"create shared SDK frame texture");}
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&ready)),"create SDK ready fence");HR(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&done)),"create SDK done fence");}
    void Export(ID3D12Device* device,HANDLE peer,W::Bind& b){for(size_t r=0;r<textures.size();++r)b.resources[r]=Duplicate(device,textures[r].Get(),peer);b.ready_fence=Duplicate(device,ready.Get(),peer);b.done_fence=Duplicate(device,done.Get(),peer);}
    void Import(ID3D12Device* device,const W::Bind& b){for(size_t r=0;r<textures.size();++r){textures[r]=Open<ID3D12Resource>(device,b.resources[r]);CheckTexture(textures[r].Get(),b,r);}ready=Open<ID3D12Fence>(device,b.ready_fence);done=Open<ID3D12Fence>(device,b.done_fence);}
};
struct Queue {
    ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> completion;std::uint64_t serial=0;
    explicit Queue(ID3D12Device* device){D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"SDK command queue");HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"SDK allocator");HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"SDK command list");HR(list->Close(),"SDK initial close");HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&completion)),"SDK completion fence");}
    static void Wait(ID3D12Fence* fence,std::uint64_t value){const auto done=fence->GetCompletedValue();Need(done!=UINT64_MAX,"SDK device removed");if(done>=value)return;Handle event(CreateEventW(nullptr,FALSE,FALSE,nullptr));Need(!!event.value,"SDK fence event");HR(fence->SetEventOnCompletion(value,event.value),"SDK completion notification");Need(WaitForSingleObject(event.value,10000)==WAIT_OBJECT_0&&fence->GetCompletedValue()!=UINT64_MAX,"SDK GPU completion timeout");}
    void Begin(){Wait(completion.Get(),serial);HR(allocator->Reset(),"SDK allocator reset");HR(list->Reset(allocator.Get(),nullptr),"SDK list reset");}
    void Execute(){HR(list->Close(),"SDK list close");ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);HR(queue->Signal(completion.Get(),++serial),"SDK signal completion");}
    void Drain(){Wait(completion.Get(),serial);}
};
}

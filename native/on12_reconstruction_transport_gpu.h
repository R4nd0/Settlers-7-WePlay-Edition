#pragma once
// GPU-fixture support. The runtime protocol itself has no process or graphics API.
#include "on12_reconstruction_protocol.h"
#include "on12_reconstruction_depth_pass.h"
#include "on12_reconstruction_depth_cases.h"
#include <dxgi1_4.h>
#include <tlhelp32.h>
#include <vector>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <sstream>
#include <climits>
#include <limits>

namespace ReconstructionTransportGpu {
using Microsoft::WRL::ComPtr;namespace Wire=On12Graphics::Reconstruction::Wire;
using On12Graphics::Reconstruction::DepthParameters;using On12Graphics::Reconstruction::DepthProjection;
using On12Graphics::Reconstruction::BuildDepth;using On12Graphics::Reconstruction::DeviceDepth;
inline unsigned checks=0;
inline void Need(bool value,const char* what){++checks;if(!value)throw std::runtime_error(what);}
inline void HR(HRESULT value,const char* what){Need(SUCCEEDED(value),what);}
struct Handle {
    HANDLE value=nullptr;Handle()=default;explicit Handle(HANDLE h):value(h){};Handle(const Handle&)=delete;Handle& operator=(const Handle&)=delete;
    ~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
};
inline std::uint64_t Started(HANDLE process){FILETIME created{},exited{},kernel{},user{};Need(!!GetProcessTimes(process,&created,&exited,&kernel,&user),"process creation time");return (static_cast<std::uint64_t>(created.dwHighDateTime)<<32)|created.dwLowDateTime;}
inline DWORD Parent(DWORD pid){Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));Need(snapshot.value!=INVALID_HANDLE_VALUE,"process snapshot");PROCESSENTRY32W row{};row.dwSize=sizeof(row);
    if(Process32FirstW(snapshot.value,&row))do{if(row.th32ProcessID==pid)return row.th32ParentProcessID;}while(Process32NextW(snapshot.value,&row));return 0;}
inline void Sibling(DWORD peer){const auto parent=Parent(GetCurrentProcessId());Need(parent&&Parent(peer)==parent,"peer is not a sibling launched by the same parent");}
inline Wire::Nonce Nonce(const wchar_t* text){Need(wcslen(text)==32,"nonce length");Wire::Nonce result{};for(unsigned n=0;n<32;++n){const auto c=text[n];Need((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f'),"nonce digit");result[n/8]=(result[n/8]<<4)|static_cast<unsigned>(c<=L'9'?c-L'0':c-L'a'+10);}return result;}
inline std::uint64_t Number(const wchar_t* text){wchar_t* end=nullptr;const auto value=_wcstoui64(text,&end,10);Need(value&&end&&!*end,"numeric process argument");return value;}
inline HANDLE Pipe(DWORD kind){auto h=GetStdHandle(kind);Need(h&&h!=INVALID_HANDLE_VALUE&&GetFileType(h)==FILE_TYPE_PIPE,"private pipe required");return h;}
inline void ReadBytes(void* target,DWORD bytes,HANDLE peer=nullptr){auto* out=static_cast<unsigned char*>(target);const auto pipe=Pipe(STD_INPUT_HANDLE);const auto deadline=GetTickCount64()+10000;
    while(bytes){DWORD available=0;Need(!!PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr),"peer pipe closed");
        if(!available){Need(GetTickCount64()<deadline&&(!peer||WaitForSingleObject(peer,0)==WAIT_TIMEOUT),"peer read timeout or exit");Sleep(1);continue;}
        DWORD got=0;Need(!!ReadFile(pipe,out,(std::min)(bytes,available),&got,nullptr)&&got,"peer read failed");out+=got;bytes-=got;}}
template<class T> inline T Receive(Wire::Type type,const Wire::Nonce& nonce,HANDLE peer=nullptr){T packet{};ReadBytes(&packet,sizeof(packet),peer);Need(Wire::Valid(packet.header,type,sizeof(packet),nonce),"wire header mismatch");return packet;}
template<class T> inline void Send(const T& packet){DWORD written=0;Need(!!WriteFile(Pipe(STD_OUTPUT_HANDLE),&packet,sizeof(packet),&written,nullptr)&&written==sizeof(packet),"peer write failed");}
inline void SendHeader(Wire::Type type,const Wire::Nonce& nonce){Wire::Header h;h.size=sizeof(h);h.type=type;h.nonce=nonce;Send(h);}
inline void Status(Wire::Type type,const Wire::Nonce& nonce,std::uint64_t sequence=0,std::uint64_t epoch=0){Wire::Status s;Wire::Stamp(s,type,nonce);s.sequence=sequence;s.epoch=epoch;Send(s);}
inline void CheckStatus(const Wire::Status& s,std::uint64_t sequence=0,std::uint64_t epoch=0){Need(!s.result&&!s.reserved&&s.sequence==sequence&&s.epoch==epoch,"peer rejected work");}
inline void Report(const wchar_t* path,const std::string& text){Handle file(CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));Need(file.value!=INVALID_HANDLE_VALUE,"fresh fixture report");DWORD written=0;Need(!!WriteFile(file.value,text.data(),static_cast<DWORD>(text.size()),&written,nullptr)&&written==text.size(),"fixture report write");}
inline std::vector<unsigned char> Read(const wchar_t* path){FILE* file=nullptr;Need(!_wfopen_s(&file,path,L"rb")&&file,"shader file");std::fseek(file,0,SEEK_END);const long count=std::ftell(file);std::rewind(file);
    std::vector<unsigned char> result;if(count>0&&count<1024*1024){result.resize(count);if(std::fread(result.data(),1,result.size(),file)!=result.size())result.clear();}std::fclose(file);Need(!result.empty(),"shader bytes");return result;}
inline std::uint64_t Luid(LUID value){return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(value.HighPart))<<32)|value.LowPart;}
inline ComPtr<ID3D12Device> Device(std::uint64_t luid=0){ComPtr<ID3D12Device> device;
    if(luid){ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> adapter;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI factory");const LUID id{static_cast<DWORD>(luid),static_cast<LONG>(luid>>32)};
        HR(factory->EnumAdapterByLuid(id,IID_PPV_ARGS(&adapter)),"source adapter");HR(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"worker device");}
    else HR(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"producer device");return device;}
inline D3D12_HEAP_PROPERTIES Heap(D3D12_HEAP_TYPE type){D3D12_HEAP_PROPERTIES h{};h.Type=type;h.CreationNodeMask=h.VisibleNodeMask=1;return h;}
inline D3D12_RESOURCE_DESC Buffer(UINT64 bytes){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=bytes;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;return d;}
inline DXGI_FORMAT Format(std::size_t role){return role==Wire::Color||role==Wire::Output?DXGI_FORMAT_R16G16B16A16_FLOAT:role==Wire::GeometryMotion?DXGI_FORMAT_R32G32B32A32_FLOAT:role==Wire::DepthValidity?DXGI_FORMAT_R8_UNORM:DXGI_FORMAT_R32_FLOAT;}
inline unsigned PixelBytes(std::size_t role){return role==Wire::Color||role==Wire::Output?8:role==Wire::GeometryMotion?16:role==Wire::DepthValidity?1:4;}
inline D3D12_RESOURCE_DESC Texture(std::size_t role,UINT width,UINT height){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=width;d.Height=height;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=Format(role);
    if(role>=Wire::Output)d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;if(role==Wire::Output)d.Flags|=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;return d;}
inline void CheckTexture(ID3D12Resource* resource,std::size_t role,UINT width,UINT height){const auto a=resource->GetDesc(),b=Texture(role,width,height);
    Need(a.Dimension==b.Dimension&&a.Width==b.Width&&a.Height==b.Height&&a.DepthOrArraySize==1&&a.MipLevels==1&&a.Format==b.Format&&a.SampleDesc.Count==1&&a.Flags==b.Flags,"shared texture description mismatch");}
inline void Barrier(ID3D12GraphicsCommandList* list,ID3D12Resource* resource,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};list->ResourceBarrier(1,&b);}
struct Queue {
    ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> local;std::uint64_t serial=0;
    explicit Queue(ID3D12Device* device){D3D12_COMMAND_QUEUE_DESC d{};HR(device->CreateCommandQueue(&d,IID_PPV_ARGS(&queue)),"command queue");HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");
        HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"command list");HR(list->Close(),"initial command close");HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&local)),"local fence");}
    static void Wait(ID3D12Fence* fence,std::uint64_t value){const auto completed=fence->GetCompletedValue();Need(completed!=UINT64_MAX,"device removed");if(completed>=value)return;
        Handle event(CreateEventW(nullptr,FALSE,FALSE,nullptr));Need(!!event.value,"fence event");HR(fence->SetEventOnCompletion(value,event.value),"fence completion");Need(WaitForSingleObject(event.value,10000)==WAIT_OBJECT_0&&fence->GetCompletedValue()!=UINT64_MAX,"fence timeout or removed device");}
    void Begin(){Wait(local.Get(),serial);HR(allocator->Reset(),"allocator reset");HR(list->Reset(allocator.Get(),nullptr),"command reset");}
    void Execute(){HR(list->Close(),"command close");ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);HR(queue->Signal(local.Get(),++serial),"local completion signal");}
    void Drain(){Wait(local.Get(),serial);}
};
// Construct after transfer/resource owners so exceptional unwinding drains the
// submitted list before releasing them. Failed waits retire this fixture process.
struct DrainGuard {Queue& queue;~DrainGuard(){try{queue.Drain();}catch(...){}}};
struct Transfer {
    ComPtr<ID3D12Resource> buffer;D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};UINT width=0,height=0,bytes_per_pixel=0;
    void Create(ID3D12Device* device,const D3D12_RESOURCE_DESC& texture,bool upload,unsigned bytes){width=static_cast<UINT>(texture.Width);height=texture.Height;bytes_per_pixel=bytes;UINT64 length=0;
        device->GetCopyableFootprints(&texture,0,1,0,&footprint,nullptr,nullptr,&length);auto h=Heap(upload?D3D12_HEAP_TYPE_UPLOAD:D3D12_HEAP_TYPE_READBACK);auto d=Buffer(length);
        HR(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,upload?D3D12_RESOURCE_STATE_GENERIC_READ:D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&buffer)),"transfer buffer");}
    void Upload(const std::vector<unsigned char>& bytes){Need(bytes.size()==static_cast<std::size_t>(width)*height*bytes_per_pixel,"upload size");void* mapped=nullptr;D3D12_RANGE empty{};HR(buffer->Map(0,&empty,&mapped),"upload map");
        for(UINT y=0;y<height;++y)std::memcpy(static_cast<unsigned char*>(mapped)+footprint.Offset+y*footprint.Footprint.RowPitch,bytes.data()+static_cast<std::size_t>(y)*width*bytes_per_pixel,width*bytes_per_pixel);buffer->Unmap(0,nullptr);}
    void Copy(ID3D12GraphicsCommandList* list,ID3D12Resource* texture,bool upload){D3D12_TEXTURE_COPY_LOCATION linear{},image{};linear.pResource=buffer.Get();linear.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;linear.PlacedFootprint=footprint;
        image.pResource=texture;image.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;if(upload)list->CopyTextureRegion(&image,0,0,0,&linear,nullptr);else list->CopyTextureRegion(&linear,0,0,0,&image,nullptr);}
    std::vector<unsigned char> Read(){std::vector<unsigned char> bytes(static_cast<std::size_t>(width)*height*bytes_per_pixel);void* mapped=nullptr;HR(buffer->Map(0,nullptr,&mapped),"readback map");
        for(UINT y=0;y<height;++y)std::memcpy(bytes.data()+static_cast<std::size_t>(y)*width*bytes_per_pixel,static_cast<const unsigned char*>(mapped)+footprint.Offset+y*footprint.Footprint.RowPitch,width*bytes_per_pixel);D3D12_RANGE empty{};buffer->Unmap(0,&empty);return bytes;}
};
inline std::uint64_t Hash(const std::vector<unsigned char>& bytes){std::uint64_t h=14695981039346656037ull;for(auto b:bytes)h=(h^b)*1099511628211ull;return h;}
inline std::string HashRows(const std::vector<std::array<std::uint64_t,4>>& rows){std::ostringstream out;out<<"[";for(std::size_t n=0;n<rows.size();++n){if(n)out<<",";out<<"[";for(unsigned c=0;c<4;++c)out<<(c?",":"")<<rows[n][c];out<<"]";}out<<"]";return out.str();}
}

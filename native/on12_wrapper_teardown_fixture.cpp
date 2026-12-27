// Closing a device through the real dxwrapper + D3D9On12 chain: counts writes
// into memory dxwrapper has already freed. Authored textures only, no game.
// Argument "plain" leaves dxwrapper as it is, "repair" applies the correction.
#include "on12_wrapper_teardown.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <cstdio>
#include <cwchar>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace {
struct Block{unsigned char* data;SIZE_T size;};
std::vector<Block> held;bool holding=false;DWORD owner=0;
using Free=BOOL(WINAPI*)(HANDLE,DWORD,void*);Free original=nullptr;
// While the device closes, freed blocks are kept and filled instead of returned.
BOOL WINAPI Hold(HANDLE heap,DWORD flags,void* data){
    if(!holding||!data||GetCurrentThreadId()!=owner)return original(heap,flags,data);
    const SIZE_T size=HeapSize(heap,flags,data);if(size==static_cast<SIZE_T>(-1))return original(heap,flags,data);
    std::memset(data,0xdd,size);holding=false;held.push_back({static_cast<unsigned char*>(data),size});holding=true;return TRUE;
}
bool Hook(HMODULE module){
    auto* base=reinterpret_cast<unsigned char*>(module);const auto* nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& directory=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for(auto* d=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+directory.VirtualAddress);d->Name;++d)
        for(auto* n=reinterpret_cast<IMAGE_THUNK_DATA32*>(base+d->OriginalFirstThunk),*a=reinterpret_cast<IMAGE_THUNK_DATA32*>(base+d->FirstThunk);n->u1.AddressOfData;++n,++a){
            if(IMAGE_SNAP_BY_ORDINAL32(n->u1.Ordinal)||std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+n->u1.AddressOfData)->Name,"HeapFree"))continue;
            DWORD before=0;if(!VirtualProtect(&a->u1.Function,4,PAGE_READWRITE,&before))return false;
            original=reinterpret_cast<Free>(a->u1.Function);a->u1.Function=reinterpret_cast<DWORD>(Hold);VirtualProtect(&a->u1.Function,4,before,&before);return true;}
    return false;
}
}
int wmain(int count,wchar_t** arguments){
    const bool repair=count==2&&!wcscmp(arguments[1],L"repair");if(!repair&&(count!=2||wcscmp(arguments[1],L"plain")))return 2;
    HWND window=CreateWindowW(L"STATIC",L"dxwrapper teardown fixture",WS_OVERLAPPEDWINDOW,0,0,256,256,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HMODULE module=LoadLibraryW(L"d3d9.dll");if(!window||!module)return 1;
    using Factory=IDirect3D9*(WINAPI*)(UINT);const auto create=reinterpret_cast<Factory>(GetProcAddress(module,"Direct3DCreate9"));if(!create)return 1;
    ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));const HMODULE wrapper=GetModuleHandleW(L"dxwrapper.dll");if(!api||!wrapper)return 1;
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.BackBufferWidth=pp.BackBufferHeight=256;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=window;
    IDirect3DDevice9* device=nullptr;
    if(FAILED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&device))||!GetModuleHandleW(L"d3d9on12.dll"))return 1;
    // The last reference of some textures is one to dxwrapper's inner surface (the graphics host holds such
    // references for a frame): neither outer object sees its own end, and both are reused in new pairs.
    constexpr GUID inner{0x00000000,0x1c77,0x4d40,{0xb0,0xcf,0x98,0xfe,0xfd,0xff,0xff,0xff}};
    unsigned made=0;
    for(unsigned round=0;round<60;++round){
        std::vector<ComPtr<IDirect3DTexture9>> kept;std::vector<ComPtr<IDirect3DSurface9>> raw;
        for(unsigned n=0;n<16;++n){ComPtr<IDirect3DTexture9> t;ComPtr<IDirect3DSurface9> s;
            if(FAILED(device->CreateTexture(32u<<((round*7+n*5)%3),32,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&t,nullptr))||FAILED(t->GetSurfaceLevel(0,&s)))return 1;
            ++made;IDirect3DSurface9* borrowed=nullptr;if(n%3){if(FAILED(s->QueryInterface(inner,reinterpret_cast<void**>(&borrowed)))||!borrowed||borrowed==s.Get())return 1;raw.emplace_back(borrowed);}else kept.push_back(t);}
        device->Present(nullptr,nullptr,nullptr,nullptr);}
    if(repair&&(!WrapperTeardown::Repair(wrapper)||!WrapperTeardown::Repair(wrapper)))return 3;
    if(!Hook(wrapper))return 4;
    held.reserve(65536);owner=GetCurrentThreadId();holding=true;const ULONG left=device->Release();holding=false;
    unsigned blocks=0,at4c=0;for(const auto& b:held){bool bad=false;for(SIZE_T i=0;i<b.size;++i)if(b.data[i]!=0xdd){bad=true;if(i>=0x4c&&i<0x50)++at4c;}blocks+=bad;}
    std::printf("%ls: textures %u, device references left %lu, freed blocks %u, written after free %u (%u bytes at +0x4c)\n",arguments[1],made,left,static_cast<unsigned>(held.size()),blocks,at4c);
    std::fflush(stdout);if(left||held.empty())return 5;return blocks?10:0;
}

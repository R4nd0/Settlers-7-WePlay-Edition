#define CINTERFACE
#include "on12_motion_binding.h"
#include "on12_motion_assets.h"
#include <cstdio>
#include <thread>

namespace {
unsigned checks=0;bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"motion binding check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
struct Device;
struct Shader {
    union {IDirect3DVertexShader9 vertex;IDirect3DPixelShader9 pixel;} api{};
    Device* device=nullptr;ULONG refs=1;bool vertex=true,generated=false;
    unsigned function_calls=0;std::vector<DWORD> code;
};
struct Device {
    IDirect3DDevice9 api{};ULONG refs=1;unsigned created=0,destroyed=0;
    bool fail_pixel=false;std::vector<DWORD> expected_vertex,expected_pixel;
};
IDirect3DDevice9Vtbl device_methods{};IDirect3DVertexShader9Vtbl vertex_methods{};IDirect3DPixelShader9Vtbl pixel_methods{};
ULONG STDMETHODCALLTYPE DeviceAdd(IDirect3DDevice9* pointer){return ++reinterpret_cast<Device*>(pointer)->refs;}
ULONG STDMETHODCALLTYPE DeviceRelease(IDirect3DDevice9* pointer){return --reinterpret_cast<Device*>(pointer)->refs;}
HRESULT STDMETHODCALLTYPE DeviceQuery(IDirect3DDevice9* pointer,REFIID iid,void** output){
    if(!output)return E_POINTER;*output=nullptr;if(iid!=IID_IUnknown&&iid!=IID_IDirect3DDevice9)return E_NOINTERFACE;
    *output=pointer;DeviceAdd(pointer);return S_OK;
}
template<class T> ULONG STDMETHODCALLTYPE ShaderAdd(T* pointer){return ++reinterpret_cast<Shader*>(pointer)->refs;}
template<class T> ULONG STDMETHODCALLTYPE ShaderRelease(T* pointer){
    auto* shader=reinterpret_cast<Shader*>(pointer);const ULONG refs=--shader->refs;
    if(!refs){if(shader->generated)++shader->device->destroyed;DeviceRelease(&shader->device->api);delete shader;}return refs;
}
template<class T> HRESULT STDMETHODCALLTYPE ShaderQuery(T* pointer,REFIID iid,void** output){
    if(!output)return E_POINTER;*output=nullptr;const auto* shader=reinterpret_cast<Shader*>(pointer);
    const auto& expected=shader->vertex?IID_IDirect3DVertexShader9:IID_IDirect3DPixelShader9;
    if(iid!=IID_IUnknown&&iid!=expected)return E_NOINTERFACE;*output=pointer;ShaderAdd(pointer);return S_OK;
}
template<class T> HRESULT STDMETHODCALLTYPE ShaderDevice(T* pointer,IDirect3DDevice9** output){
    if(!output)return E_POINTER;*output=&reinterpret_cast<Shader*>(pointer)->device->api;DeviceAdd(*output);return S_OK;
}
template<class T> HRESULT STDMETHODCALLTYPE ShaderFunction(T* pointer,void* output,UINT* bytes){
    auto* shader=reinterpret_cast<Shader*>(pointer);++shader->function_calls;if(!bytes)return E_POINTER;
    const UINT required=static_cast<UINT>(shader->code.size()*4);if(output&&*bytes<required)return D3DERR_INVALIDCALL;
    if(output)std::memcpy(output,shader->code.data(),required);*bytes=required;return S_OK;
}
Shader* Make(Device& device,bool vertex,const std::vector<DWORD>& code,bool generated=false){
    auto* shader=new Shader;shader->device=&device;shader->vertex=vertex;shader->code=code;shader->generated=generated;
    if(vertex)shader->api.vertex.lpVtbl=&vertex_methods;else shader->api.pixel.lpVtbl=&pixel_methods;
    DeviceAdd(&device.api);if(generated)++device.created;return shader;
}
HRESULT STDMETHODCALLTYPE CreateVertex(IDirect3DDevice9* pointer,const DWORD* code,IDirect3DVertexShader9** output){
    auto& device=*reinterpret_cast<Device*>(pointer);if(!output)return E_POINTER;*output=nullptr;
    if(!code||std::memcmp(code,device.expected_vertex.data(),device.expected_vertex.size()*4))return D3DERR_INVALIDCALL;
    *output=&Make(device,true,device.expected_vertex,true)->api.vertex;return S_OK;
}
HRESULT STDMETHODCALLTYPE CreatePixel(IDirect3DDevice9* pointer,const DWORD* code,IDirect3DPixelShader9** output){
    auto& device=*reinterpret_cast<Device*>(pointer);if(!output)return E_POINTER;*output=nullptr;if(device.fail_pixel)return E_FAIL;
    if(!code||std::memcmp(code,device.expected_pixel.data(),device.expected_pixel.size()*4))return D3DERR_INVALIDCALL;
    *output=&Make(device,false,device.expected_pixel,true)->api.pixel;
    unsigned ignored=0;_controlfp_s(&ignored,_RC_DOWN,_MCW_RC);SetLastError(0x12344321);return S_OK;
}
void InitializeMethods(){
    device_methods.QueryInterface=DeviceQuery;device_methods.AddRef=DeviceAdd;device_methods.Release=DeviceRelease;
    device_methods.CreateVertexShader=CreateVertex;device_methods.CreatePixelShader=CreatePixel;
    vertex_methods.QueryInterface=ShaderQuery<IDirect3DVertexShader9>;vertex_methods.AddRef=ShaderAdd<IDirect3DVertexShader9>;vertex_methods.Release=ShaderRelease<IDirect3DVertexShader9>;
    vertex_methods.GetDevice=ShaderDevice<IDirect3DVertexShader9>;vertex_methods.GetFunction=ShaderFunction<IDirect3DVertexShader9>;
    pixel_methods.QueryInterface=ShaderQuery<IDirect3DPixelShader9>;pixel_methods.AddRef=ShaderAdd<IDirect3DPixelShader9>;pixel_methods.Release=ShaderRelease<IDirect3DPixelShader9>;
    pixel_methods.GetDevice=ShaderDevice<IDirect3DPixelShader9>;pixel_methods.GetFunction=ShaderFunction<IDirect3DPixelShader9>;
}
std::vector<DWORD> Read(const wchar_t* path){FILE* file=nullptr;if(_wfopen_s(&file,path,L"rb")||!file)return {};
    std::fseek(file,0,SEEK_END);const long bytes=std::ftell(file);std::rewind(file);std::vector<DWORD> data;
    if(bytes>0&&bytes<=16*1024*1024&&bytes%4==0){data.resize(bytes/4);if(std::fread(data.data(),1,bytes,file)!=static_cast<size_t>(bytes))data.clear();}std::fclose(file);return data;
}
}
int wmain(int argc,wchar_t** argv){
    static_assert(offsetof(IDirect3DDevice9Vtbl,CreateVertexShader)==91*sizeof(void*),"SDK vertex creation ABI");
    static_assert(offsetof(IDirect3DDevice9Vtbl,CreatePixelShader)==106*sizeof(void*),"SDK pixel creation ABI");
    static_assert(offsetof(IDirect3DVertexShader9Vtbl,GetFunction)==4*sizeof(void*),"SDK vertex function ABI");
    static_assert(offsetof(IDirect3DPixelShader9Vtbl,GetFunction)==4*sizeof(void*),"SDK pixel function ABI");
    if(argc!=4)return 1;const auto data=Read(argv[1]),vs=Read(argv[2]),ps=Read(argv[3]);REQUIRE(!data.empty()&&!vs.empty()&&!ps.empty());
    std::string vs_key,ps_key;REQUIRE(WaterOn12Identity::Hash(vs.data(),static_cast<ULONG>(vs.size()*4),vs_key)&&WaterOn12Identity::Hash(ps.data(),static_cast<ULONG>(ps.size()*4),ps_key));
    On12Graphics::MotionShaderAssets assets;REQUIRE(assets.Load(data.data(),data.size()*4));const auto* asset=assets.Find(vs_key,ps_key);REQUIRE(asset);
    InitializeMethods();Device device,foreign;device.api.lpVtbl=foreign.api.lpVtbl=&device_methods;
    device.expected_vertex=asset->vertex;device.expected_pixel=asset->pixel;
    auto* vertex=Make(device,true,vs);auto* pixel=Make(device,false,ps);
    auto altered=vs;altered[altered.size()-2]^=1;auto* unknown=Make(device,true,altered);auto* other_pixel=Make(foreign,false,ps);
    On12Graphics::MotionShaderBindings bindings(2);REQUIRE(SUCCEEDED(bindings.Initialize(&device.api,data.data(),data.size()*4)));
    const On12Graphics::MotionShaderBinding* result=nullptr;
    unsigned original_control=0,ignored_control=0,after_control=0;_controlfp_s(&original_control,0,0);_controlfp_s(&ignored_control,_RC_UP,_MCW_RC);SetLastError(0x76543210);
    REQUIRE(bindings.Resolve(&vertex->api.vertex,&pixel->api.pixel,result)==S_OK&&result&&result->target==asset->target&&result->raster==asset->raster&&result->previous_sampler==3);
    const DWORD preserved_error=GetLastError();_controlfp_s(&after_control,0,0);
    REQUIRE(preserved_error==0x76543210&&(after_control&_MCW_RC)==_RC_UP);_controlfp_s(&ignored_control,original_control,_MCW_RC);
    const auto* first=result;const auto calls=vertex->function_calls+pixel->function_calls;
    for(unsigned n=0;n<1000;++n)REQUIRE(bindings.Resolve(&vertex->api.vertex,&pixel->api.pixel,result)==S_OK&&result==first);
    REQUIRE(vertex->function_calls+pixel->function_calls==calls&&bindings.Stats().hashes==2&&bindings.Stats().created_pairs==1);
    REQUIRE(bindings.Resolve(&vertex->api.vertex,&other_pixel->api.pixel,result)==D3DERR_INVALIDCALL&&!result);
    REQUIRE(bindings.Resolve(&unknown->api.vertex,&pixel->api.pixel,result)==S_FALSE&&!result&&bindings.Stats().misses==1);
    std::string unknown_key;REQUIRE(WaterOn12Identity::Hash(altered.data(),static_cast<ULONG>(altered.size()*4),unknown_key));
    REQUIRE(bindings.LastMissingPair().vertex==unknown_key&&bindings.LastMissingPair().pixel==ps_key);
    const auto unknown_calls=unknown->function_calls+pixel->function_calls;
    REQUIRE(bindings.Resolve(&unknown->api.vertex,&pixel->api.pixel,result)==S_FALSE&&!result&&unknown->function_calls+pixel->function_calls==unknown_calls);
    HRESULT wrong_thread=S_OK;std::thread worker([&]{const On12Graphics::MotionShaderBinding* entry=nullptr;wrong_thread=bindings.Resolve(&vertex->api.vertex,&pixel->api.pixel,entry);});worker.join();
    REQUIRE(wrong_thread==RPC_E_WRONG_THREAD);
    On12Graphics::MotionShaderBindings failures;REQUIRE(SUCCEEDED(failures.Initialize(&device.api,data.data(),data.size()*4)));
    device.fail_pixel=true;const auto destroyed=device.destroyed;
    REQUIRE(failures.Resolve(&vertex->api.vertex,&pixel->api.pixel,result)==E_FAIL&&!result&&device.destroyed==destroyed+1);
    device.fail_pixel=false;REQUIRE(failures.Resolve(&vertex->api.vertex,&pixel->api.pixel,result)==S_OK&&result);
    REQUIRE(SUCCEEDED(failures.Shutdown()));
    On12Graphics::MotionShaderBindings bounded(1);auto corrupt=data;corrupt.back()^=1;
    REQUIRE(bounded.Initialize(&device.api,corrupt.data(),corrupt.size()*4)==E_INVALIDARG);
    REQUIRE(SUCCEEDED(bounded.Initialize(&device.api,data.data(),data.size()*4))&&bounded.Resolve(&vertex->api.vertex,&pixel->api.pixel,result)==S_OK);
    REQUIRE(bounded.Resolve(&unknown->api.vertex,&pixel->api.pixel,result)==S_FALSE&&!result&&bounded.Stats().capacity_rejections==1);
    REQUIRE(SUCCEEDED(bounded.Shutdown()));
    ShaderRelease(&other_pixel->api.pixel);REQUIRE(foreign.refs==1);
    ShaderRelease(&vertex->api.vertex);ShaderRelease(&pixel->api.pixel);ShaderRelease(&unknown->api.vertex);
    REQUIRE(bindings.Resolve(&vertex->api.vertex,&pixel->api.pixel,result)==S_OK&&result==first);
    REQUIRE(SUCCEEDED(bindings.Shutdown())&&device.refs==1&&device.created==device.destroyed);
    REQUIRE(bindings.Resolve(nullptr,nullptr,result)==E_UNEXPECTED&&!result);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"gpu_device_created\":false,\"strong_shader_lifetimes\":true,\"foreign_device_rejected\":true,\"negative_cache\":true,\"partial_creation_cleanup\":true,\"game_taa_enabled\":false}\n",checks);
}

#include "on12_motion_binding.h"
#include "on12_motion_assets.h"
#include <wrl/client.h>

namespace On12Graphics {
using Microsoft::WRL::ComPtr;
struct MotionShaderBindings::Impl {
    struct Entry {
        ComPtr<IDirect3DVertexShader9> original_vertex,vertex;
        ComPtr<IDirect3DPixelShader9> original_pixel,pixel;
        MotionShaderBinding binding;
        bool supported=false;
    };
    size_t capacity=0;DWORD owner=0;MotionBindingStats stats;
    MotionShaderPairKey last_missing;
    MotionShaderAssets assets;ComPtr<IDirect3DDevice9> device;ComPtr<IUnknown> identity;
    std::vector<std::unique_ptr<Entry>> entries;
    template<class Shader> HRESULT Device(Shader* shader){
        ComPtr<IDirect3DDevice9> parent;HRESULT hr=shader->GetDevice(&parent);if(FAILED(hr))return hr;
        ComPtr<IUnknown> id;if(!parent)return D3DERR_INVALIDCALL;hr=parent.As(&id);if(FAILED(hr))return hr;
        return id.Get()==identity.Get()?S_OK:D3DERR_INVALIDCALL;
    }
    template<class Shader> HRESULT Key(Shader* shader,bool vertex,std::string& key){
        UINT bytes=0;HRESULT hr=shader->GetFunction(nullptr,&bytes);if(FAILED(hr))return hr;
        if(bytes<16||bytes>65536||bytes%4)return D3DERR_INVALIDCALL;
        std::vector<DWORD> code(bytes/4);UINT returned=bytes;hr=shader->GetFunction(code.data(),&returned);if(FAILED(hr))return hr;
        if(returned!=bytes||code.front()!=(vertex?0xfffe0300u:0xffff0300u)||code.back()!=0xffff)return D3DERR_INVALIDCALL;
        if(!WaterOn12Identity::Hash(code.data(),bytes,key))return E_FAIL;++stats.hashes;return S_OK;
    }
};
MotionShaderBindings::MotionShaderBindings(size_t capacity):impl_(std::make_unique<Impl>()){impl_->capacity=capacity;}
MotionShaderBindings::~MotionShaderBindings(){if(FAILED(Shutdown()))impl_.release();}
HRESULT MotionShaderBindings::Initialize(IDirect3DDevice9* device,const void* assets,size_t bytes){
    WaterOn12Identity::Guard guard;
    if(impl_->owner&&impl_->owner!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
    if(!device||!impl_->capacity||impl_->capacity>4096||impl_->device)return D3DERR_INVALIDCALL;
    try {
        if(!impl_->assets.Load(assets,bytes))return E_INVALIDARG;ComPtr<IUnknown> identity;HRESULT hr=device->QueryInterface(IID_PPV_ARGS(&identity));if(FAILED(hr))return hr;
        if(!identity)return E_FAIL;impl_->device=device;impl_->identity=identity;impl_->owner=GetCurrentThreadId();impl_->stats={};impl_->last_missing={};return S_OK;
    }catch(...){return E_OUTOFMEMORY;}
}
HRESULT MotionShaderBindings::Resolve(IDirect3DVertexShader9* vertex,IDirect3DPixelShader9* pixel,const MotionShaderBinding*& output){
    output=nullptr;if(!impl_->owner||!impl_->device)return E_UNEXPECTED;
    if(impl_->owner!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
    WaterOn12Identity::Guard guard;++impl_->stats.lookups;if(!vertex||!pixel)return S_FALSE;
    for(const auto& entry:impl_->entries)if(entry->original_vertex.Get()==vertex&&entry->original_pixel.Get()==pixel){
        ++impl_->stats.hits;if(entry->supported){output=&entry->binding;return S_OK;}return S_FALSE;
    }
    if(impl_->entries.size()>=impl_->capacity){++impl_->stats.capacity_rejections;return S_FALSE;}
    try {
        HRESULT hr=impl_->Device(vertex);if(FAILED(hr))return hr;hr=impl_->Device(pixel);if(FAILED(hr))return hr;
        auto entry=std::make_unique<Impl::Entry>();entry->original_vertex=vertex;entry->original_pixel=pixel;
        std::string vs,ps;hr=impl_->Key(vertex,true,vs);if(FAILED(hr))return hr;hr=impl_->Key(pixel,false,ps);if(FAILED(hr))return hr;
        const auto* asset=impl_->assets.Find(vs,ps);
        if(asset){
            hr=impl_->device->CreateVertexShader(asset->vertex.data(),&entry->vertex);if(FAILED(hr))return hr;if(!entry->vertex)return E_FAIL;
            hr=impl_->device->CreatePixelShader(asset->pixel.data(),&entry->pixel);if(FAILED(hr))return hr;if(!entry->pixel)return E_FAIL;
            entry->supported=true;entry->binding={entry->vertex.Get(),entry->pixel.Get(),asset->target,asset->raster,asset->confidence,asset->previous_sampler};
            ++impl_->stats.created_pairs;
        }else {impl_->last_missing={vs,ps};++impl_->stats.misses;}
        auto* stable=entry.get();impl_->entries.push_back(std::move(entry));
        if(!stable->supported)return S_FALSE;output=&stable->binding;return S_OK;
    }catch(...){return E_OUTOFMEMORY;}
}
HRESULT MotionShaderBindings::Shutdown(){
    if(!impl_->owner)return S_OK;if(impl_->owner!=GetCurrentThreadId())return RPC_E_WRONG_THREAD;
    WaterOn12Identity::Guard guard;impl_->entries.clear();impl_->identity.Reset();impl_->device.Reset();impl_->assets=MotionShaderAssets{};impl_->owner=0;return S_OK;
}
MotionBindingStats MotionShaderBindings::Stats()const {return impl_->stats;}
MotionShaderPairKey MotionShaderBindings::LastMissingPair()const {return impl_->last_missing;}
}

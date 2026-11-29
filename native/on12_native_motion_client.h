#pragma once
#include "on12_native_motion_packet.h"
#include "on12_native_mailbox_link.h"

namespace On12Graphics {
// The caller retains the output through Shutdown's D3D9 event-query drain.
// Previous pose and all stability proofs must already be established by the
// caller. This client never promotes an unknown pose into valid history.
class NativeMotionClient {
public:
    HRESULT Initialize(IDirect3DDevice9* device,HMODULE runtime,const void* assets,size_t bytes,IDirect3DSurface9* output){
        if(!device||!output||owner_)return E_INVALIDARG;owner_=GetCurrentThreadId();device_=device;output_=output;
        configure_=Resolve(runtime,"WePlayOn12MotionConfigure");queue_=Resolve(runtime,"WePlayOn12MotionQueue");query_=Resolve(runtime,"WePlayOn12MotionQuery");
        metadata_=Resolve(runtime,"WePlayOn12MailboxQueue");geometry_=Resolve(runtime,"WePlayOn12MailboxGeometry");
        if(!configure_||!queue_||!query_||!metadata_||!geometry_)return E_NOINTERFACE;
        auto hr=link_.Initialize(device,runtime);if(FAILED(hr))return hr;hr=link_.Snapshot();if(FAILED(hr))return hr;
        const auto& key=link_.Last();configuration_.device12=key.device12;configuration_.resource12=key.resource12;configuration_.cookie=key.cookie;
        configuration_.assets=reinterpret_cast<std::uintptr_t>(assets);configuration_.asset_bytes=bytes;
        if(configure_(&configuration_)!=On12NativeMailbox::Accepted)return E_FAIL;
        Microsoft::WRL::ComPtr<ID3D12Device> native;
        hr=device->QueryInterface(IID_PPV_ARGS(&bridge_));if(FAILED(hr))return hr;hr=bridge_->GetD3D12Device(IID_PPV_ARGS(&native));if(FAILED(hr))return hr;
        D3D12_COMMAND_QUEUE_DESC desc{};desc.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr=native->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue12_));if(FAILED(hr))return hr;
        hr=bridge_->UnwrapUnderlyingResource(output,queue12_.Get(),IID_PPV_ARGS(&output12_));if(FAILED(hr))return hr;checked_out_=true;
        hr=bridge_->ReturnUnderlyingResource(output,0,nullptr,nullptr);if(FAILED(hr))return hr;checked_out_=false;
        D3DSURFACE_DESC surface{};hr=output->GetDesc(&surface);if(FAILED(hr))return hr;width_=surface.Width;height_=surface.Height;return S_OK;
    }
    HRESULT Probe(std::uint64_t frame){
        if(!Own())return RPC_E_WRONG_THREAD;On12NativeMailbox::Message message;Keys(message);message.sequence=++sequence_;message.frame=frame;message.object=1;
        if(metadata_(&message)!=On12NativeMailbox::Accepted)return E_FAIL;return link_.Marker(message.token);
    }
    HRESULT Geometry(On12NativeMailbox::Geometry& output){
        if(!Own())return RPC_E_WRONG_THREAD;On12NativeMailbox::GeometryQuery value;value.device12=configuration_.device12;value.resource12=configuration_.resource12;value.cookie=configuration_.cookie;
        if(geometry_(&value)!=1)return E_FAIL;output=value.geometry;return S_OK;
    }
    HRESULT Draw(std::uint64_t frame,std::uint64_t object,const On12NativeMailbox::Geometry& expected,const PackedShaderPose& previous,DWORD proofs,float jitter_x,float jitter_y,float confidence){
        if(!Own())return RPC_E_WRONG_THREAD;On12NativeMotion::Packet packet;Keys(packet.marker);packet.marker.sequence=++sequence_;packet.marker.frame=frame;packet.marker.object=object;
        packet.output12=reinterpret_cast<std::uintptr_t>(output12_.Get());packet.width=width_;packet.height=height_;packet.proofs=proofs;
        packet.expected=expected;packet.previous=previous;packet.jitter_x=jitter_x;packet.jitter_y=jitter_y;packet.confidence=confidence;
        if(queue_(&packet)!=On12NativeMailbox::Accepted)return E_FAIL;
        auto hr=device_->ColorFill(output_.Get(),nullptr,0);if(FAILED(hr))return hr;return link_.Marker(packet.marker.token);
    }
    HRESULT Snapshot(On12NativeMotion::Statistics& output){
        if(!Own())return RPC_E_WRONG_THREAD;output={};output.device12=configuration_.device12;output.resource12=configuration_.resource12;output.cookie=configuration_.cookie;
        return query_(&output)==1?S_OK:E_FAIL;
    }
    HRESULT Shutdown(){
        if(!owner_)return S_OK;if(!Own())return RPC_E_WRONG_THREAD;
        if(checked_out_){const auto hr=bridge_->ReturnUnderlyingResource(output_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;checked_out_=false;}
        const auto hr=link_.Shutdown();if(FAILED(hr))return hr;
        output12_.Reset();output_.Reset();queue12_.Reset();bridge_.Reset();device_.Reset();owner_=0;return S_OK;
    }
private:
    using Call=DWORD(WINAPI*)(void*);
    static Call Resolve(HMODULE runtime,const char* name){const auto value=reinterpret_cast<Call>(GetProcAddress(runtime,name));
        return value&&WaterOn12Identity::Belongs(reinterpret_cast<void*>(value),runtime)?value:nullptr;}
    bool Own()const{return owner_&&owner_==GetCurrentThreadId();}
    void Keys(On12NativeMailbox::Message& message){message.device12=configuration_.device12;message.resource12=configuration_.resource12;message.cookie=configuration_.cookie;}
    DWORD owner_=0;UINT width_=0,height_=0;bool checked_out_=false;std::uint64_t sequence_=0;NativeMailboxLink link_;On12NativeMotion::Configuration configuration_;
    Call configure_=nullptr,queue_=nullptr,query_=nullptr,metadata_=nullptr,geometry_=nullptr;
    Microsoft::WRL::ComPtr<IDirect3DDevice9> device_;Microsoft::WRL::ComPtr<IDirect3DSurface9> output_;Microsoft::WRL::ComPtr<ID3D12Resource> output12_;
    Microsoft::WRL::ComPtr<IDirect3DDevice9On12> bridge_;Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue12_;
};
}

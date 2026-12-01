#pragma once
#include "on12_native_motion_packet.h"
#include "on12_native_colour_packet.h"
#include "on12_native_mailbox_link.h"

namespace On12Graphics {
// The caller retains the output through Shutdown's D3D9 event-query drain.
// Explicit packets require caller-established previous poses. Automatic packets
// require a current pose; the native renderer qualifies and commits its history.
class NativeMotionClient {
public:
    HRESULT Initialize(IDirect3DDevice9* device,HMODULE runtime,const void* assets,size_t bytes,IDirect3DSurface9* output){
        if(!device||!output||owner_)return E_INVALIDARG;owner_=GetCurrentThreadId();device_=device;output_=output;
        configure_=Resolve(runtime,"WePlayOn12MotionConfigure");queue_=Resolve(runtime,"WePlayOn12MotionQueue");query_=Resolve(runtime,"WePlayOn12MotionQuery");
        metadata_=Resolve(runtime,"WePlayOn12MailboxQueue");geometry_=Resolve(runtime,"WePlayOn12MailboxGeometry");
        automatic_=Resolve(runtime,"WePlayOn12MotionAutomatic");history_=Resolve(runtime,"WePlayOn12MotionHistory");
        reactive_=Resolve(runtime,"WePlayOn12MotionReactive");
        colour_=Resolve(runtime,"WePlayOn12MotionColour");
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
        const DWORD layouts[][2]{{sizeof(value),4},{920,3},{792,2}};
        for(const auto& layout:layouts){value={};value.size=layout[0];value.version=layout[1];value.device12=configuration_.device12;value.resource12=configuration_.resource12;value.cookie=configuration_.cookie;
            if(geometry_(&value)==1){output=value.geometry;return S_OK;}}return E_FAIL;
    }
    HRESULT Delivery(On12NativeMailbox::Query& output){if(!Own())return RPC_E_WRONG_THREAD;const auto hr=link_.Snapshot();if(SUCCEEDED(hr))output=link_.Last();return hr;}
    DWORD LastSubmissionStatus()const{return submission_status_;}
    std::uint64_t SubmissionStalls()const{return submission_stalls_;}
    std::uint64_t SubmissionWaitMilliseconds()const{return submission_wait_ms_;}
    HRESULT Draw(std::uint64_t frame,std::uint64_t object,const On12NativeMailbox::Geometry& expected,const PackedShaderPose& previous,DWORD proofs,float jitter_x,float jitter_y,float confidence,DWORD legacy_format=0){
        if(!Own())return RPC_E_WRONG_THREAD;On12NativeMotion::Packet packet;Keys(packet.marker);packet.marker.sequence=++sequence_;packet.marker.frame=frame;packet.marker.object=object;
        packet.output12=reinterpret_cast<std::uintptr_t>(output12_.Get());packet.width=width_;packet.height=height_;packet.proofs=proofs;
        packet.expected=expected;packet.previous=previous;packet.jitter_x=jitter_x;packet.jitter_y=jitter_y;packet.confidence=confidence;
        On12NativeMotion::LegacyPacket old;On12NativeMotion::LegacyPacketV2 old2;DWORD status;
        if(legacy_format==1){if(!On12NativeMotion::Contract(packet,old))return E_INVALIDARG;status=queue_(&old);if(status==On12NativeMailbox::Accepted)packet.marker=old.marker;}
        else if(legacy_format==2){if(!On12NativeMotion::Contract(packet,old2))return E_INVALIDARG;status=queue_(&old2);if(status==On12NativeMailbox::Accepted)packet.marker=old2.marker;}
        else if(!legacy_format)status=queue_(&packet);else return E_INVALIDARG;
        if(!legacy_format&&status==On12NativeMailbox::Malformed&&On12NativeMotion::Contract(packet,old2)){status=queue_(&old2);if(status==On12NativeMailbox::Accepted)packet.marker=old2.marker;}
        if(!legacy_format&&status==On12NativeMailbox::Malformed&&On12NativeMotion::Contract(packet,old)){status=queue_(&old);if(status==On12NativeMailbox::Accepted)packet.marker=old.marker;}
        if(status!=On12NativeMailbox::Accepted)return E_FAIL;
        auto hr=device_->ColorFill(output_.Get(),nullptr,0);if(FAILED(hr))return hr;return link_.Marker(packet.marker.token);
    }
    HRESULT Snapshot(On12NativeMotion::Statistics& output){
        if(!Own())return RPC_E_WRONG_THREAD;output={};output.device12=configuration_.device12;output.resource12=configuration_.resource12;output.cookie=configuration_.cookie;
        return query_(&output)==1?S_OK:E_FAIL;
    }
    HRESULT Current(std::uint64_t frame,std::uint64_t epoch,std::uint64_t object,const ShaderPose& pose,UINT projection,float jitter_x,float jitter_y,float confidence=1,bool camera_motion=false){
        if(!Own())return RPC_E_WRONG_THREAD;if(!automatic_)return E_NOINTERFACE;
        On12NativeMotion::Automatic input;Keys(input.marker);input.marker.sequence=++sequence_;input.marker.frame=frame;input.marker.object=object;
        input.output12=reinterpret_cast<std::uintptr_t>(output12_.Get());input.epoch=epoch;input.width=width_;input.height=height_;input.projection=projection;
        input.current=pose;input.jitter_x=jitter_x;input.jitter_y=jitter_y;input.confidence=confidence;input.reserved=camera_motion?On12NativeMotion::CameraMotionFrame:0u;
        const auto submitted=Submit(automatic_,&input);if(FAILED(submitted))return submitted;
        if(cleared_frame_!=frame){const auto hr=device_->ColorFill(output_.Get(),nullptr,0);if(FAILED(hr))return hr;cleared_frame_=frame;}
        return link_.Marker(input.marker.token);
    }
    HRESULT Finish(std::uint64_t frame,std::uint64_t epoch){
        if(!Own())return RPC_E_WRONG_THREAD;if(!automatic_)return E_NOINTERFACE;
        On12NativeMotion::Automatic input;Keys(input.marker);input.marker.sequence=++sequence_;input.marker.frame=frame;input.kind=On12NativeMotion::AutomaticEnd;
        input.output12=reinterpret_cast<std::uintptr_t>(output12_.Get());input.epoch=epoch;input.width=width_;input.height=height_;
        const auto submitted=Submit(automatic_,&input);if(FAILED(submitted))return submitted;const auto hr=link_.Marker(input.marker.token);
        if(SUCCEEDED(hr)){finished_sequence_=input.marker.sequence;finished_frame_=frame;}return hr;
    }
    HRESULT InitializeReactive(IDirect3DSurface9* output,IDirect3DSurface9* colour){
        if(!Own())return RPC_E_WRONG_THREAD;if(!reactive_||!bridge_||!output||!colour||output==colour||reactive_output_)return E_INVALIDARG;
        D3DSURFACE_DESC mask{},source{};auto hr=output->GetDesc(&mask);if(FAILED(hr))return hr;hr=colour->GetDesc(&source);if(FAILED(hr))return hr;
        if(mask.Format!=D3DFMT_R32F||mask.Width!=width_||mask.Height!=height_||source.Width!=width_||source.Height!=height_
            ||mask.MultiSampleType!=D3DMULTISAMPLE_NONE||source.MultiSampleType!=D3DMULTISAMPLE_NONE
            ||(source.Format!=D3DFMT_A8R8G8B8&&source.Format!=D3DFMT_X8R8G8B8))return E_INVALIDARG;
        reactive_output_=output;reactive_colour_=colour;
        hr=bridge_->UnwrapUnderlyingResource(output,queue12_.Get(),IID_PPV_ARGS(&reactive_output12_));if(FAILED(hr))return hr;reactive_checked_=true;
        hr=bridge_->ReturnUnderlyingResource(output,0,nullptr,nullptr);if(FAILED(hr))return hr;reactive_checked_=false;
        return BindReactiveColour(colour);
    }
    HRESULT BindReactiveColour(IDirect3DSurface9* colour){
        if(!Own()||!bridge_||!reactive_output_||!colour||colour_checked_)return E_UNEXPECTED;D3DSURFACE_DESC desc{};auto hr=colour->GetDesc(&desc);if(FAILED(hr))return hr;
        if(desc.Width!=width_||desc.Height!=height_||desc.MultiSampleType!=D3DMULTISAMPLE_NONE||(desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8))return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;hr=bridge_->UnwrapUnderlyingResource(colour,queue12_.Get(),IID_PPV_ARGS(&resource));if(FAILED(hr))return hr;
        reactive_colour_=colour;reactive_colour12_=resource;colour_checked_=true;
        hr=bridge_->ReturnUnderlyingResource(colour,0,nullptr,nullptr);if(FAILED(hr))return hr;colour_checked_=false;return S_OK;
    }
    HRESULT ReactiveDraw(std::uint64_t frame,std::uint64_t epoch,const std::array<unsigned char,32>& vertex,const std::array<unsigned char,32>& pixel,bool explicit_source=false,DWORD grade=0){
        if(!Own())return RPC_E_WRONG_THREAD;if(!reactive_||!reactive_output12_||!reactive_colour12_||reactive_checked_||colour_checked_)return E_UNEXPECTED;
        On12NativeMotion::Reactive input;Keys(input.marker);input.marker.sequence=++sequence_;input.marker.frame=frame;input.epoch=epoch;
        input.output12=reinterpret_cast<std::uintptr_t>(reactive_output12_.Get());input.colour12=reinterpret_cast<std::uintptr_t>(reactive_colour12_.Get());
        input.width=width_;input.height=height_;input.vertex_key=vertex;input.pixel_key=pixel;input.flags=explicit_source?1u:0u;input.grade=grade;
        const auto hr=Submit(reactive_,&input);if(FAILED(hr))return hr;
        if(reactive_cleared_!=frame){const auto cleared=device_->ColorFill(reactive_output_.Get(),nullptr,0);if(FAILED(cleared))return cleared;reactive_cleared_=frame;}
        return link_.Marker(input.marker.token);
    }
    bool SupportsColour()const{return colour_!=nullptr;}
    HRESULT ColourDraw(std::uint64_t frame,std::uint64_t epoch,const ShaderPose& pose,float jitter_x,float jitter_y,const std::array<unsigned char,32>& vertex,const std::array<unsigned char,32>& pixel){
        if(!Own())return RPC_E_WRONG_THREAD;if(!colour_||!reactive_output12_||!reactive_colour12_||reactive_checked_||colour_checked_)return E_UNEXPECTED;
        On12NativeMotion::ColourAutomatic input;auto& automatic=input.automatic;Keys(automatic.marker);automatic.marker.sequence=++sequence_;automatic.marker.frame=frame;
        automatic.output12=reinterpret_cast<std::uintptr_t>(output12_.Get());automatic.epoch=epoch;automatic.width=width_;automatic.height=height_;automatic.projection=12;
        automatic.current=pose;automatic.jitter_x=jitter_x;automatic.jitter_y=jitter_y;
        input.reactive_output12=reinterpret_cast<std::uintptr_t>(reactive_output12_.Get());input.colour12=reinterpret_cast<std::uintptr_t>(reactive_colour12_.Get());input.vertex_key=vertex;input.pixel_key=pixel;
        const auto hr=Submit(colour_,&input);if(FAILED(hr))return hr;
        if(cleared_frame_!=frame){const auto cleared=device_->ColorFill(output_.Get(),nullptr,0);if(FAILED(cleared))return cleared;cleared_frame_=frame;}
        if(reactive_cleared_!=frame){const auto cleared=device_->ColorFill(reactive_output_.Get(),nullptr,0);if(FAILED(cleared))return cleared;reactive_cleared_=frame;}
        return link_.Marker(automatic.marker.token);
    }
    HRESULT History(On12NativeMotion::HistoryStatistics& output){
        if(!Own())return RPC_E_WRONG_THREAD;if(!history_)return E_NOINTERFACE;
        const DWORD layouts[][2]{{sizeof(output),6},{1416,5},{1288,4},{328,3},{264,2}};
        for(const auto& layout:layouts){output={};output.size=layout[0];output.version=layout[1];output.device12=configuration_.device12;output.resource12=configuration_.resource12;output.cookie=configuration_.cookie;
            if(history_(&output)==1)return S_OK;}
        return E_FAIL;
    }
    // Flush the ordered D3D9 command stream through resource interop. This
    // publishes CPU completion without a texture readback or GPU event wait.
    // GPU resource dependencies are still transferred by Unwrap/Return.
    HRESULT FinishOrdered(std::uint64_t frame,std::uint64_t epoch,On12NativeMotion::HistoryStatistics& output){
        if(!Own()||checked_out_||!bridge_||!output12_)return E_UNEXPECTED;
        auto hr=Finish(frame,epoch);if(FAILED(hr))return hr;
        Microsoft::WRL::ComPtr<ID3D12Resource> current;
        hr=bridge_->UnwrapUnderlyingResource(output_.Get(),queue12_.Get(),IID_PPV_ARGS(&current));if(FAILED(hr))return hr;checked_out_=true;
        hr=bridge_->ReturnUnderlyingResource(output_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;checked_out_=false;
        if(current.Get()!=output12_.Get())return E_UNEXPECTED;
        hr=History(output);if(FAILED(hr))return hr;
        if(output.completed_sequence>finished_sequence_)return E_UNEXPECTED;
        return output.completed_sequence==finished_sequence_&&output.completed_frame==finished_frame_
            &&(!output.frame_valid||output.ready_frame==finished_frame_)?S_OK:S_FALSE;
    }
    // Bounded diagnostic readback only. A GPU query can complete while the
    // driver's other CPU thread has not yet published the history report.
    HRESULT WaitHistory(On12NativeMotion::HistoryStatistics& output,DWORD milliseconds=5000){
        if(!Own()||!finished_frame_)return E_UNEXPECTED;
        Microsoft::WRL::ComPtr<IDirect3DQuery9> event;auto hr=device_->CreateQuery(D3DQUERYTYPE_EVENT,&event);if(FAILED(hr))return hr;
        hr=event->Issue(D3DISSUE_END);if(FAILED(hr))return hr;const auto start=GetTickCount64();
        do{BOOL ready=FALSE;hr=event->GetData(&ready,sizeof(ready),D3DGETDATA_FLUSH);if(FAILED(hr))return hr;
            hr=History(output);if(FAILED(hr))return hr;
            if(output.completed_sequence>finished_sequence_)return E_UNEXPECTED;
            if(output.completed_sequence==finished_sequence_&&output.completed_frame==finished_frame_&&(!output.frame_valid||output.ready_frame==finished_frame_))return S_OK;
            if(GetTickCount64()-start>=milliseconds)return HRESULT_FROM_WIN32(WAIT_TIMEOUT);Sleep(1);
        }while(true);
    }
    HRESULT Shutdown(){
        if(!owner_)return S_OK;if(!Own())return RPC_E_WRONG_THREAD;
        if(checked_out_){const auto hr=bridge_->ReturnUnderlyingResource(output_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;checked_out_=false;}
        if(reactive_checked_){const auto hr=bridge_->ReturnUnderlyingResource(reactive_output_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;reactive_checked_=false;}
        if(colour_checked_){const auto hr=bridge_->ReturnUnderlyingResource(reactive_colour_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;colour_checked_=false;}
        const auto hr=link_.Shutdown();if(FAILED(hr))return hr;
        reactive_output12_.Reset();reactive_colour12_.Reset();reactive_output_.Reset();reactive_colour_.Reset();reactive_cleared_=0;
        output12_.Reset();output_.Reset();queue12_.Reset();bridge_.Reset();device_.Reset();owner_=0;finished_sequence_=finished_frame_=cleared_frame_=0;return S_OK;
    }
private:
    using Call=DWORD(WINAPI*)(void*);
    HRESULT Submit(Call call,void* packet){
        submission_status_=call(packet);if(submission_status_!=On12NativeMailbox::Full)return submission_status_==On12NativeMailbox::Accepted?S_OK:E_FAIL;
        // The bounded CPU mailbox can fill before D3D9 submits its deferred DDI
        // batch. Flush that batch and wait for CPU receipt, without growing the
        // mailbox or requiring the GPU event itself to finish.
        ++submission_stalls_;const auto start=GetTickCount64();
        struct Elapsed{std::uint64_t& total;ULONGLONG start;~Elapsed(){total+=GetTickCount64()-start;}} elapsed{submission_wait_ms_,start};
        Microsoft::WRL::ComPtr<IDirect3DQuery9> event;auto hr=device_->CreateQuery(D3DQUERYTYPE_EVENT,&event);if(FAILED(hr))return hr;
        hr=event->Issue(D3DISSUE_END);if(FAILED(hr))return hr;
        do{BOOL complete=FALSE;hr=event->GetData(&complete,sizeof(complete),D3DGETDATA_FLUSH);if(FAILED(hr))return hr;
            submission_status_=call(packet);if(submission_status_!=On12NativeMailbox::Full)return submission_status_==On12NativeMailbox::Accepted?S_OK:E_FAIL;
            if(GetTickCount64()-start>=5000)return HRESULT_FROM_WIN32(WAIT_TIMEOUT);Sleep(1);
        }while(true);
    }
    static Call Resolve(HMODULE runtime,const char* name){const auto value=reinterpret_cast<Call>(GetProcAddress(runtime,name));
        return value&&WaterOn12Identity::Belongs(reinterpret_cast<void*>(value),runtime)?value:nullptr;}
    bool Own()const{return owner_&&owner_==GetCurrentThreadId();}
    void Keys(On12NativeMailbox::Message& message){message.device12=configuration_.device12;message.resource12=configuration_.resource12;message.cookie=configuration_.cookie;}
    DWORD owner_=0;UINT width_=0,height_=0;bool checked_out_=false;std::uint64_t sequence_=0,cleared_frame_=0,finished_sequence_=0,finished_frame_=0;NativeMailboxLink link_;On12NativeMotion::Configuration configuration_;
    Call configure_=nullptr,queue_=nullptr,query_=nullptr,metadata_=nullptr,geometry_=nullptr;
    Call automatic_=nullptr,history_=nullptr;
    Call reactive_=nullptr,colour_=nullptr;bool reactive_checked_=false,colour_checked_=false;std::uint64_t reactive_cleared_=0;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> reactive_output_,reactive_colour_;Microsoft::WRL::ComPtr<ID3D12Resource> reactive_output12_,reactive_colour12_;
    DWORD submission_status_=On12NativeMailbox::NoMessage;std::uint64_t submission_stalls_=0,submission_wait_ms_=0;
    Microsoft::WRL::ComPtr<IDirect3DDevice9> device_;Microsoft::WRL::ComPtr<IDirect3DSurface9> output_;Microsoft::WRL::ComPtr<ID3D12Resource> output12_;
    Microsoft::WRL::ComPtr<IDirect3DDevice9On12> bridge_;Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue12_;
};
}

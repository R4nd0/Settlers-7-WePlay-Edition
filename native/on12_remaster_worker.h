#pragma once
// Worker side of the remaster passes: owns the graph, switches passes by
// PassControl and averages their GPU time for PassReport. Until a pass is
// switched on there is no graph, no texture and no command: the upscaler then
// gets exactly the shared input. Destroy it after the queue is drained.
#include "on12_remaster_passes.h"
#include "remaster_effects.h"
#include <algorithm>
#include <chrono>
#include <memory>

namespace On12Graphics::Remaster {
class WorkerPasses {
public:
    void Initialize(ID3D12Device* device,ID3D12CommandQueue* queue)noexcept{device_=device;queue_=queue;}
    void Control(const Wire::ControlPacket& p){
        if(p.enabled&&!graph_&&SUCCEEDED(result_)){
            auto graph=std::make_unique<Graph>();result_=graph->Initialize(device_);if(SUCCEEDED(result_))result_=AddEffects(*graph,&settings_);
            // Both name tables must describe the graph that was built.
            if(SUCCEEDED(result_))for(const auto* name:SwitchNames)if(!graph->Enable(name,false))result_=E_UNEXPECTED;
            if(SUCCEEDED(result_)){graph->Profile(queue_);graph_=std::move(graph);}
        }
        enabled_=graph_?p.enabled:0;settings_=Preset(p.look==1?Look::Subtle:p.look==2?Look::Strong:Look::Default);settings_.view=p.view;
        if(graph_)for(std::uint32_t n=0;n<Switches;++n)graph_->Enable(SwitchNames[n],((enabled_>>n)&1)!=0);
        if(!enabled_)Clear();
    }
    bool Active()const noexcept{return enabled_!=0;}
    // Replaces frame.color by the processed picture; a pass that cannot run
    // leaves the input as it is.
    // The clouds drift only while the
    // jitter runs: at rest the host averages the upscaled picture over many frames,
    // and a change slower than its limit would smear.
    HRESULT Record(ID3D12GraphicsCommandList* list,Frame frame,ID3D12Resource** colour){
        const auto now=std::chrono::steady_clock::now();const double seconds=std::chrono::duration<double>(now-recorded_).count();recorded_=now;
        if(frame.jitter_x!=jitter_[0]||frame.jitter_y!=jitter_[1])air_seconds_+=(std::min)(seconds,.1);
        jitter_={frame.jitter_x,frame.jitter_y};frame.air_seconds=air_seconds_;
        const HRESULT hr=graph_->Record(list,frame,colour);if(FAILED(hr))return hr;if(FAILED(graph_->Error()))error_=graph_->Error();
        ran_=0;for(const auto& name:graph_->Ran()){const auto n=TimerIndex(name.c_str());if(n<Timers)ran_|=1u|1u<<n;}
        for(const auto& t:graph_->Timings()){const auto n=TimerIndex(t.name.c_str());if(n<Timers){sums_[n]+=t.milliseconds;++counts_[n];}}
        return S_OK;
    }
    // Averages since the previous report.
    Wire::ReportPacket Report(const Wire::Nonce& nonce,std::uint64_t sequence){
        Wire::ReportPacket r;Wire::StampPacket(r,Wire::PassReport,nonce);r.sequence=sequence;r.result=FAILED(result_)?result_:error_;r.ran=ran_;r.count=Timers;
        for(std::uint32_t n=0;n<Timers;++n)if(counts_[n])r.milliseconds[n]=static_cast<float>(sums_[n]/counts_[n]);
        sums_={};counts_={};error_=S_OK;return r;
    }
    std::uint64_t TextureBytes()const{return graph_?graph_->TextureBytes():0;}
private:
    void Clear(){ran_=0;sums_={};counts_={};}
    ID3D12Device* device_=nullptr;ID3D12CommandQueue* queue_=nullptr;std::unique_ptr<Graph> graph_;EffectSettings settings_=Preset(Look::Default);
    std::chrono::steady_clock::time_point recorded_{};double air_seconds_=0;std::array<float,2> jitter_{};std::uint32_t enabled_=0,ran_=0;HRESULT result_=S_OK,error_=S_OK;std::array<double,Timers> sums_{};std::array<std::uint32_t,Timers> counts_{};
};
}

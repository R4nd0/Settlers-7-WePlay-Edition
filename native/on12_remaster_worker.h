#pragma once
// Worker side of the remaster passes: owns the graph, switches passes by
// PassControl and averages their GPU time for PassReport. Until a pass is
// switched on there is no graph, no texture and no command: the upscaler then
// gets exactly the shared input. Its compute pipelines are built on a thread of
// their own: the game's render thread waits for the answer to PassControl, and a
// cold shader cache can take seconds. Until they are ready the picture stays as
// it is. Destroy it after the queue is drained; that also waits for the thread.
#include "on12_remaster_passes.h"
#include "remaster_effects.h"
#include <chrono>
#include <future>
#include <memory>

namespace On12Graphics::Remaster {
class WorkerPasses {
public:
    void Initialize(ID3D12Device* device,ID3D12CommandQueue* queue)noexcept{device_=device;queue_=queue;}
    void Control(const Wire::ControlPacket& p){
        // The graph only keeps the address of settings_; the builder never reads it.
        if(p.enabled&&!graph_&&!building_.valid()&&SUCCEEDED(result_))
            building_=std::async(std::launch::async,[device=device_,settings=&settings_]{Built b;b.graph=std::make_unique<Graph>();
                b.result=b.graph->Initialize(device);if(SUCCEEDED(b.result))b.result=AddEffects(*b.graph,settings);
                // Both name tables must describe the graph that was built.
                if(SUCCEEDED(b.result))for(const auto* name:SwitchNames)if(!b.graph->Enable(name,false))b.result=E_UNEXPECTED;
                return b;});
        wanted_=p.enabled;settings_=Preset(p.look==1?Look::Subtle:p.look==2?Look::Strong:Look::Default);settings_.view=p.view;
        Apply();
    }
    // Once per frame: takes over a finished build. True when the passes start with this frame.
    bool Adopt(){
        if(!building_.valid()||building_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
        try{auto built=building_.get();result_=built.result;if(SUCCEEDED(result_)){built.graph->Profile(queue_);graph_=std::move(built.graph);}}catch(...){result_=E_FAIL;}
        Apply();return enabled_!=0;
    }
    bool Active()const noexcept{return enabled_!=0;}
    // Replaces frame.color by the processed picture; a pass that cannot run
    // leaves the input as it is.
    HRESULT Record(ID3D12GraphicsCommandList* list,const Frame& frame,ID3D12Resource** colour){
        const HRESULT hr=graph_->Record(list,frame,colour);if(FAILED(hr))return hr;if(FAILED(graph_->Error()))error_=graph_->Error();
        ran_=0;for(const auto& name:graph_->Ran()){const auto n=TimerIndex(name.c_str());if(n<Timers)ran_|=1u|1u<<n;}if(ran_)ran_|=1u<<(Timers-1);
        for(const auto& t:graph_->Timings()){const auto n=TimerIndex(t.name.c_str());if(n<Timers){sums_[n]+=t.milliseconds;++counts_[n];}}
        drift_={};if(ran_>>TimerIndex("cloud_shadows")&1)drift_=CloudTaken(frame);return S_OK;
    }
    // How long this frame waited for the card to finish the one before (see TimerNames).
    void Waited(double milliseconds){if(enabled_){sums_[Timers-1]+=milliseconds;++counts_[Timers-1];}}
    // Light that moves all the time (cloud shadows): the passes multiplied the picture by 1 - its alpha * this. 0: none.
    std::array<float,3> Drift()const noexcept{return drift_;}
    // Averages since the previous report.
    Wire::ReportPacket Report(const Wire::Nonce& nonce,std::uint64_t sequence){
        Wire::ReportPacket r;Wire::StampPacket(r,Wire::PassReport,nonce);r.sequence=sequence;r.result=FAILED(result_)?result_:error_;r.ran=ran_;r.count=Timers;
        for(std::uint32_t n=0;n<Timers;++n)if(counts_[n])r.milliseconds[n]=static_cast<float>(sums_[n]/counts_[n]);
        sums_={};counts_={};error_=S_OK;return r;
    }
    std::uint64_t TextureBytes()const{return graph_?graph_->TextureBytes():0;}
private:
    struct Built {std::unique_ptr<Graph> graph;HRESULT result=S_OK;};
    void Apply(){enabled_=graph_?wanted_:0;if(graph_)for(std::uint32_t n=0;n<Switches;++n)graph_->Enable(SwitchNames[n],((enabled_>>n)&1)!=0);if(!enabled_)Clear();}
    void Clear(){ran_=0;sums_={};counts_={};}
    ID3D12Device* device_=nullptr;ID3D12CommandQueue* queue_=nullptr;std::unique_ptr<Graph> graph_;EffectSettings settings_=Preset(Look::Default);
    std::future<Built> building_;std::uint32_t wanted_=0,enabled_=0,ran_=0;std::array<float,3> drift_{};HRESULT result_=S_OK,error_=S_OK;std::array<double,Timers> sums_{};std::array<std::uint32_t,Timers> counts_{};
};
}

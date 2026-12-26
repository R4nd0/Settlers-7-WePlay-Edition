#include "on12_projection_jitter.h"
#include "on12_projection_binding.h"
#include "on12_temporal_camera.h"
#include <cmath>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <thread>

namespace {
struct Device {std::array<float,1024> values{};unsigned sets=0,gets=0;bool fail=false;};
HRESULT STDMETHODCALLTYPE Set(IDirect3DDevice9* opaque,UINT first,const float* values,UINT count){auto& d=*reinterpret_cast<Device*>(opaque);++d.sets;
    if(d.fail){d.fail=false;return E_FAIL;}if(first>=256||count>256-first||!values)return D3DERR_INVALIDCALL;std::memcpy(d.values.data()+first*4,values,count*16);return S_OK;}
HRESULT STDMETHODCALLTYPE Get(IDirect3DDevice9* opaque,UINT first,float* values,UINT count){auto& d=*reinterpret_cast<Device*>(opaque);++d.gets;
    if(first>=256||count>256-first||!values)return D3DERR_INVALIDCALL;std::memcpy(values,d.values.data()+first*4,count*16);return S_OK;}
unsigned checks=0;bool Check(bool good,unsigned line){++checks;if(!good)std::fprintf(stderr,"projection jitter check failed at %u\n",line);return good;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int main(){
    Device device;auto* raw=reinterpret_cast<IDirect3DDevice9*>(&device);
    const std::array<float,16> matrix{1.5f,0,0,0,0,2,0,0,0,0,1,1,1,2,3,0};
    REQUIRE(SUCCEEDED(Set(raw,12,matrix.data(),4))&&SUCCEEDED(Set(raw,64,matrix.data(),4)));
    On12Graphics::ProjectionJitter jitter;REQUIRE(SUCCEEDED(jitter.Initialize(raw,Set,Get)));
    REQUIRE(SUCCEEDED(jitter.Begin(1,1280,720,true))&&SUCCEEDED(jitter.BeforeDraw(12,1280,720)));
    REQUIRE(std::memcmp(device.values.data()+48,matrix.data(),64)!=0);
    std::array<float,16> logical{};REQUIRE(SUCCEEDED(jitter.GetConstants(12,logical.data(),4))&&logical==matrix);
    const auto writes=device.sets;for(unsigned i=0;i<1000;++i)REQUIRE(SUCCEEDED(jitter.BeforeDraw(12,1280,720)));
    REQUIRE(device.sets==writes);
    REQUIRE(jitter.Stats().verified_frame==1&&jitter.Stats().verified_banks==1&&jitter.Stats().readbacks==1&&jitter.Stats().readback_result==S_OK);
    const float update[]{0.2f,0.4f,0.6f,0.8f};REQUIRE(SUCCEEDED(jitter.SetConstants(13,update,1,false)));
    REQUIRE(SUCCEEDED(jitter.GetConstants(13,logical.data(),1))&&!std::memcmp(update,logical.data(),16));
    auto expected=matrix;std::memcpy(expected.data()+4,update,16);
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(0,1280,720))&&!std::memcmp(device.values.data()+48,expected.data(),64));
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(12,512,512))&&!std::memcmp(device.values.data()+48,expected.data(),64));
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(64,1280,720))&&SUCCEEDED(jitter.Suspend()));
    REQUIRE(!std::memcmp(device.values.data()+256,matrix.data(),64));
    auto changed=matrix;changed[12]=9;REQUIRE(SUCCEEDED(Set(raw,12,changed.data(),4)));
    REQUIRE(SUCCEEDED(jitter.Resume())&&SUCCEEDED(jitter.BeforeDraw(12,1280,720))&&SUCCEEDED(jitter.GetConstants(12,logical.data(),4))&&logical==changed);
    REQUIRE(SUCCEEDED(jitter.Ui())&&!std::memcmp(device.values.data()+48,changed.data(),64));
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(12,1280,720))&&!std::memcmp(device.values.data()+48,changed.data(),64));
    REQUIRE(SUCCEEDED(jitter.Begin(2,1280,720,true)));device.fail=true;
    REQUIRE(FAILED(jitter.BeforeDraw(12,1280,720))&&!std::memcmp(device.values.data()+48,changed.data(),64));
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(12,1280,720))&&SUCCEEDED(jitter.Stop()));
    HRESULT foreign=S_OK;std::thread other([&]{foreign=jitter.BeforeDraw(12,1280,720);});other.join();REQUIRE(foreign==RPC_E_WRONG_THREAD);
    REQUIRE(!std::memcmp(device.values.data()+48,changed.data(),64));
    for(unsigned slot:{12u,64u,70u,72u,96u}){
        const char* name=slot==12?"g_VSMainViewProjectionMatrix":slot==64?"g_View2ClipTM":"g_VSDecalViewProjMatrix";
        const auto source=std::string("float4x4 ")+name+":register(c"+std::to_string(slot)+");float4 VS(float4 p:POSITION0):POSITION0{return mul("+name+",p);}";
        Microsoft::WRL::ComPtr<ID3DBlob> code,error;
        REQUIRE(SUCCEEDED(D3DCompile(source.data(),source.size(),"authored-projection-binding",nullptr,nullptr,"VS","vs_3_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error)));
        REQUIRE(On12Graphics::ProjectionRegisterForShader(code->GetBufferPointer(),code->GetBufferSize())==slot);
        REQUIRE(!On12Graphics::ProjectionRegisterForShader(code->GetBufferPointer(),code->GetBufferSize()-4));
    }
    REQUIRE(!On12Graphics::ProjectionRegisterForShader(nullptr,0));
    std::thread inactive([&]{jitter.ForeignMutation();});inactive.join();
    REQUIRE(SUCCEEDED(jitter.Begin(3,1280,720,false))&&SUCCEEDED(jitter.BeforeDraw(12,1280,720)));
    REQUIRE(SUCCEEDED(jitter.Begin(4,1280,720,true))&&SUCCEEDED(jitter.BeforeDraw(12,1280,720))&&SUCCEEDED(jitter.Stop()));
    std::array<float,1024> palette{};for(unsigned n=0;n<palette.size();++n)palette[n]=static_cast<float>(n)*0.125f;
    REQUIRE(SUCCEEDED(jitter.Begin(5,1280,720,true))&&SUCCEEDED(jitter.BeforeDraw(12,1280,720))&&SUCCEEDED(jitter.SetConstants(0,palette.data(),256,false)));
    REQUIRE(SUCCEEDED(jitter.GetConstants(0,logical.data(),4))&&!std::memcmp(logical.data(),palette.data(),64));
    REQUIRE(!std::memcmp(device.values.data()+128,palette.data()+128,(palette.size()-128)*sizeof(float)));
    REQUIRE(SUCCEEDED(jitter.GetConstants(12,logical.data(),4))&&!std::memcmp(logical.data(),palette.data()+48,64));
    REQUIRE(SUCCEEDED(jitter.Stop())&&device.values==palette);
    // The decal banks overlap at70/72. Alternating them and updating a shared
    // column must restore the complete logical state, including state blocks.
    REQUIRE(SUCCEEDED(jitter.Begin(6,1280,720,true)));
    for(unsigned slot:{70u,72u,96u,70u,12u,72u}){
        REQUIRE(SUCCEEDED(jitter.BeforeDraw(slot,1280,720))&&SUCCEEDED(jitter.GetConstants(slot,logical.data(),4))&&!std::memcmp(logical.data(),palette.data()+slot*4,64));
    }
    REQUIRE(SUCCEEDED(jitter.SetConstants(72,update,1,false)));std::memcpy(palette.data()+72*4,update,16);
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(70,1280,720))&&SUCCEEDED(jitter.GetConstants(70,logical.data(),4))&&!std::memcmp(logical.data(),palette.data()+70*4,64));
    REQUIRE(SUCCEEDED(jitter.BeforeDraw(96,1280,720))&&SUCCEEDED(jitter.Ui())&&device.values==palette);
    REQUIRE(jitter.Stats().verified_frame==6&&(jitter.Stats().verified_banks&29)==29);
    REQUIRE(SUCCEEDED(jitter.Begin(7,1280,720,true))&&SUCCEEDED(jitter.BeforeDraw(70,1280,720))&&SUCCEEDED(jitter.Suspend()));
    REQUIRE(SUCCEEDED(Set(raw,0,palette.data(),256))&&SUCCEEDED(jitter.Resume())&&SUCCEEDED(jitter.BeforeDraw(72,1280,720))&&SUCCEEDED(jitter.Stop())&&device.values==palette);
    REQUIRE(On12Graphics::Temporal::UpscaleJitterPhases(1280,720,1920,1080)==18);
    REQUIRE(On12Graphics::Temporal::UpscaleJitterPhases(960,540,1920,1080)==32&&On12Graphics::Temporal::UpscaleJitterPhases(1920,1080,1920,1080)==8);
    REQUIRE(!On12Graphics::Temporal::UpscaleJitterPhases(1280,720,1920,1200)&&!On12Graphics::Temporal::UpscaleJitterPhases(0,720,1920,1080));
    // Settled and Untouched: whenever they say yes, the full call changes nothing in the device, or sends what it was given.
    {std::uint32_t random=1;const auto next=[&](unsigned n){random=random*1664525u+1013904223u;return (random>>8)%n;};std::uint64_t frame=100;unsigned settled=0,plain=0,shifted=0;
        On12Graphics::ProjectionJitter ordered;Device target;auto* to=reinterpret_cast<IDirect3DDevice9*>(&target);REQUIRE(SUCCEEDED(ordered.Initialize(to,Set,Get)));std::array<float,1024> model{};
        for(unsigned n=0;n<200000;++n){const unsigned kind=next(40);
            if(kind==0){REQUIRE(SUCCEEDED(ordered.Begin(++frame,1280,720,next(4)!=0)));}
            else if(kind==1){REQUIRE(SUCCEEDED(ordered.Ui()));}
            else if(kind==2){REQUIRE(SUCCEEDED(ordered.Suspend())&&target.values==model&&SUCCEEDED(ordered.Resume()));}
            else if(kind<20){const unsigned slots[]{0,12,64,70,72,96};const unsigned slot=slots[next(6)],width=next(8)?1280:512;
                const bool easy=ordered.Settled(slot,width,720);const auto before=target;REQUIRE(SUCCEEDED(ordered.BeforeDraw(slot,width,720)));
                if(easy){++settled;REQUIRE(before.values==target.values&&before.sets==target.sets&&before.gets==target.gets);}}
            else{const unsigned first=next(110),count=1+next(16);std::array<float,64> values{};for(auto& v:values)v=static_cast<float>(next(1000))*.01f;
                const bool easy=ordered.Untouched(first,count);REQUIRE(SUCCEEDED(ordered.SetConstants(first,values.data(),count,false)));std::memcpy(model.data()+first*4,values.data(),count*16);
                if(easy){++plain;REQUIRE(!std::memcmp(target.values.data()+first*4,values.data(),count*16));}else ++shifted;}
            std::array<float,1024> seen{};REQUIRE(SUCCEEDED(ordered.GetConstants(0,seen.data(),256))&&seen==model);}
        std::fprintf(stderr,"ordered calls: settled %u, untouched %u, translated or recorded %u\n",settled,plain,shifted);REQUIRE(settled>10000&&plain>10000&&shifted>1000);REQUIRE(SUCCEEDED(ordered.Stop())&&target.values==model);
        // Values that cannot be read, wholly or in part, set nothing.
        SYSTEM_INFO system{};GetSystemInfo(&system);const DWORD page=system.dwPageSize;auto* memory=static_cast<char*>(VirtualAlloc(nullptr,page*2,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));REQUIRE(memory);DWORD old=0;
        REQUIRE(SUCCEEDED(ordered.Begin(++frame,1280,720,true))&&SUCCEEDED(ordered.BeforeDraw(12,1280,720)));
        for(const DWORD protection:{DWORD(PAGE_NOACCESS),DWORD(PAGE_READWRITE|PAGE_GUARD)})for(const DWORD at:{page,page-32}){REQUIRE(VirtualProtect(memory+page,page,protection,&old));
            const auto before=target;REQUIRE(ordered.SetConstants(12,reinterpret_cast<float*>(memory+at),4,false)==D3DERR_INVALIDCALL&&before.values==target.values&&before.sets==target.sets);}
        REQUIRE(ordered.SetConstants(12,reinterpret_cast<const float*>(16),4,false)==D3DERR_INVALIDCALL&&VirtualProtect(memory+page,page,PAGE_READWRITE,&old)&&SUCCEEDED(ordered.SetConstants(12,reinterpret_cast<float*>(memory+page-32),4,false)));
        VirtualFree(memory,0,MEM_RELEASE);}
    REQUIRE(SUCCEEDED(Set(raw,12,matrix.data(),4)));
    for(unsigned frame=8;frame<44;++frame){
        REQUIRE(SUCCEEDED(jitter.Begin(frame,1280,720,true,18))&&jitter.Phases()==18&&jitter.Jitter()==On12Graphics::Temporal::Jitter(frame,18));
        REQUIRE(jitter.Jitter()==On12Graphics::Temporal::Jitter(frame+18,18));
        REQUIRE(SUCCEEDED(jitter.BeforeDraw(12,1280,720))&&SUCCEEDED(jitter.GetConstants(12,logical.data(),4))&&logical==matrix);
        REQUIRE(SUCCEEDED(jitter.Stop())&&!std::memcmp(device.values.data()+48,matrix.data(),64));
    }
    REQUIRE(On12Graphics::Temporal::Jitter(9,18)!=On12Graphics::Temporal::Jitter(9));
    for(unsigned phases:{0u,7u,257u})REQUIRE(jitter.Begin(44,1280,720,true,phases)==E_INVALIDARG);
    On12Graphics::Temporal::HistoryState history;On12Graphics::Temporal::Parameters quality;On12Graphics::Temporal::Frame frame;
    frame.enabled=true;frame.sequence=100;frame.projection_epoch=1;frame.width=1280;frame.height=720;frame.proofs=On12Graphics::Temporal::AllProofs;frame.jitter_phases=18;
    auto offset=On12Graphics::Temporal::Jitter(frame.sequence,frame.jitter_phases);frame.jitter_x=offset[0];frame.jitter_y=offset[1];
    REQUIRE(history.Prepare(frame,quality).dispatch&&history.Commit(frame));
    ++frame.sequence;offset=On12Graphics::Temporal::Jitter(frame.sequence,18);frame.jitter_x=offset[0];frame.jitter_y=offset[1];REQUIRE(history.Prepare(frame,quality).reuse&&history.Commit(frame));
    ++frame.sequence;frame.jitter_phases=8;offset=On12Graphics::Temporal::Jitter(frame.sequence);frame.jitter_x=offset[0];frame.jitter_y=offset[1];const auto changed_phase=history.Prepare(frame,quality);
    REQUIRE(changed_phase.dispatch&&!changed_phase.reuse&&changed_phase.reset==On12Graphics::Temporal::Reset::Settings);
    auto wrong_phase=frame;wrong_phase.jitter_phases=18;REQUIRE(!history.Commit(wrong_phase)&&history.Commit(frame));
    // Held phase: a still camera repeats jitter_sequence while frames advance.
    REQUIRE(SUCCEEDED(jitter.Begin(60,1280,720,true,18,5))&&jitter.JitterSequence()==5&&jitter.Jitter()==On12Graphics::Temporal::Jitter(5,18)&&SUCCEEDED(jitter.Stop()));
    REQUIRE(SUCCEEDED(jitter.Begin(61,1280,720,true,18,5))&&jitter.Jitter()==On12Graphics::Temporal::Jitter(5,18)&&SUCCEEDED(jitter.Stop()));
    REQUIRE(SUCCEEDED(jitter.Begin(62,1280,720,true,18))&&jitter.JitterSequence()==62&&SUCCEEDED(jitter.Stop()));
    frame.jitter_phases=18;frame.jitter_sequence=7;offset=On12Graphics::Temporal::Jitter(7,18);frame.jitter_x=offset[0];frame.jitter_y=offset[1];
    for(int held=0;held<3;++held){++frame.sequence;const auto d=history.Prepare(frame,quality);REQUIRE(d.dispatch&&history.Commit(frame));
        if(held)REQUIRE(d.reuse&&d.parameters.previous_jitter_x==offset[0]);}
    // Hold threshold input: screen motion between two cameras in render pixels.
    On12Graphics::Temporal::CameraMatrix still{};still[0]=1;still[5]=1;still[10]=0.5f;still[11]=1;
    auto shifted=still;shifted[12]=0.01f;  // previous clip.x += 0.01: 0.01/w NDC, w = depth*100
    REQUIRE(On12Graphics::Temporal::CameraPixelMotion(still,still,100,1280,720)==0);
    const float moved=On12Graphics::Temporal::CameraPixelMotion(still,shifted,100,1280,720);
    REQUIRE(std::fabs(moved-0.01f/2*640)<0.01f);
    REQUIRE(!std::isfinite(On12Graphics::Temporal::CameraPixelMotion(On12Graphics::Temporal::CameraMatrix{},still,100,1280,720)));
    auto unheld=frame;++unheld.sequence;unheld.jitter_sequence=0;REQUIRE(history.Prepare(unheld,quality).reset==On12Graphics::Temporal::Reset::InvalidFrame);
    {   // A long loading picture must not cost the first frames of the map their jitter (before: up to 224 frames).
        On12Graphics::RejectedScene rejected;for(int n=0;n<636;++n)rejected.Rejected(false);
        for(std::uint64_t at=636;at<640;++at)REQUIRE(rejected.Jitter(at));
        for(int n=0;n<119;++n)rejected.Rejected(true);REQUIRE(rejected.Jitter(100));
        rejected.Rejected(true);REQUIRE(!rejected.Jitter(100)&&!rejected.Jitter(239)&&rejected.Jitter(240)&&rejected.Jitter(255)&&!rejected.Jitter(256));
        rejected.Rejected(true);REQUIRE(!rejected.Jitter(100));rejected.Rejected(false);REQUIRE(rejected.Jitter(100));
        for(int n=0;n<200;++n)rejected.Rejected(true);rejected.Accepted();REQUIRE(rejected.Jitter(100));
    }
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"gpu_device_created\":false,\"logical_projection_preserved\":true,\"repeated_draws\":1000,\"redundant_uploads\":0}\n",checks);return 0;
}

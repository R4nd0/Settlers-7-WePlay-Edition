#pragma once
#include "on12_reconstruction_resolve.h"
#include "on12_reconstruction_worker_protocol.h"
#include "on12_scene_light.h"
#include "on12_remaster_passes.h"
#include "on12_rest_hold.h"
#include <memory>

namespace On12Graphics::Reconstruction {
#pragma pack(push,8)
struct Connection {
    std::uint32_t size=sizeof(Connection),version=1,source_pid=0,worker_pid=0;
    std::uint64_t source_started=0,worker_started=0,read_pipe=0,write_pipe=0;WorkerWire::Nonce nonce{};
    std::uint32_t width=0,height=0,output_width=0,output_height=0,depth_flags=0,color_encoding=0,backend=0,reserved=0;
    float units_to_meters=0;std::uint32_t reserved2=0;
};
struct ConnectionCommand {
    std::uint32_t size=sizeof(ConnectionCommand),version=1,sequence=0,enabled=0;Connection connection;
};
struct ConnectionCommandV2 {ConnectionCommand command;std::uint64_t device_generation=0;};
#pragma pack(pop)
static_assert(sizeof(Connection)==104,"Native SDK connection ABI");
static_assert(sizeof(ConnectionCommand)==120,"Owner-thread SDK command ABI");
static_assert(sizeof(ConnectionCommandV2)==128,"Generation-bound SDK command ABI");
struct SessionFrame {std::array<float,16> camera{};float depth_scale=0,jitter_x=0,jitter_y=0,frame_ms=0,pre_exposure=1;std::uint64_t frame=0,epoch=0;bool reset=false;
    const SceneLight* light=nullptr;};  // this frame's light constants; sent ahead of the frame when it carries fields
// Remaster passes in the worker: last answer to a PassControl packet. The GPU
// times are averages since the answer before (order: Remaster::TimerNames).
struct PassState {std::uint32_t enabled=0,view=0,look=0,ran=0,count=0;HRESULT result=S_FALSE;std::uint64_t reports=0;std::array<float,Remaster::Wire::MaxPasses> milliseconds{};};
struct SessionStats {std::uint64_t submitted=0,applied=0,failed=0,lit=0,rest_held=0;bool still_view=false;std::uint32_t light_fields=0,shown=0;  // frames sent with light constants, fields the worker agreed to
    HRESULT result=S_FALSE;std::array<char,64> provider{};};
// One owner thread. The parent duplicates private pipe endpoints into this
// process before configuration; Initialize consumes them after identity checks.
class Session {
public:
    Session();~Session();Session(const Session&)=delete;Session& operator=(const Session&)=delete;
    HRESULT Initialize(ID3D12Device*,DXGI_FORMAT,const Connection&,const void* vs,size_t vb,const void* prepare,size_t pb,const void* compose,size_t cb,bool* pipes_consumed=nullptr);
    HRESULT Prepare(ID3D12GraphicsCommandList*,UINT slot,ID3D12Resource* color,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* reactive,const DepthParameters&,const CameraMotionParameters* camera=nullptr,ID3D12Resource* sun_mask=nullptr);
    // Source preparation must already be submitted to this queue. No queue wait
    // on the worker fence is issued unless its completion ACK was received.
    // Submit hands the frame to the worker and returns; Acknowledge reads the ACK. Between the two the
    // caller may Compose into a list it does not execute yet: the worker records meanwhile. The time
    // limit runs from Submit, and a worker that ended is noticed at once, in the same frame.
    HRESULT Submit(ID3D12CommandQueue*,const SessionFrame&);
    HRESULT Acknowledge();
    HRESULT WaitOutput(ID3D12CommandQueue*);
    HRESULT Compose(ID3D12GraphicsCommandList*,UINT slot,ID3D12Resource* color,ID3D12Resource* target,float fallback_antialiasing=0);
    // Worker presentation (frame generation, on12_frame_generation_wire.h): the
    // worker owns the only swap chain of the top-level game window. Each frame
    // the caller acquires a latency slot, waits on its queue until the slot's
    // previous frame is no longer read, copies into PresentTexture(slot) (and
    // HudlessTexture(slot)), executes that copy and submits.
    // flags: PresentWire::BindFlags (HUD-less slots, hybrid pacing, diagnostics).
    // queue: frames the caller may have in flight to the worker, 1..PresentWire::Depth
    // (1 trades throughput headroom for one frame less queueing latency).
    HRESULT InitializePresent(HWND window,std::uint32_t generation,std::uint32_t flags,std::uint32_t queue,std::array<char,64>* provider=nullptr);bool PresentReady()const;
    // S_OK: a latency slot is reserved for the next SubmitPresent; S_FALSE: none within timeout_ms.
    HRESULT AcquirePresent(DWORD timeout_ms);
    // Returns a reserved slot unused (the frame is not submitted).
    void ReleasePresent();
    UINT PresentSlot()const;ID3D12Resource* PresentTexture(UINT slot)const;ID3D12Resource* HudlessTexture(UINT slot)const;
    HRESULT WaitPresentSlot(ID3D12CommandQueue*);
    HRESULT SubmitPresent(ID3D12CommandQueue*,float frame_ms,bool hudless);
    HRESULT ControlPresent(std::uint32_t generation);
    // The worker releases its swap chain. S_OK once it acknowledged or exited;
    // only then may D3D9 present into the window again.
    HRESULT StopPresent();
    bool WorkerExited()const;
    // Switches the worker's remaster passes (bits: Remaster::SwitchNames) and
    // reads their report. Look: 0 default, 1 subtle, 2 strong. A change restarts the
    // rest hold, which only sees changes of the game's own picture. One pipe round trip; the caller decides how often.
    HRESULT ControlPasses(std::uint32_t enabled,std::uint32_t view,std::uint32_t look);PassState Passes()const;
    // Rest hold (on12_rest_hold.h): runs in Compose while the projection jitter
    // repeats, which the caller does exactly while the camera stands still.
    HRESULT PrepareRestHold(const void* vs,size_t vb,const void* ps,size_t pb);void SetRestHold(bool enabled);
    HRESULT Shutdown();bool Ready()const;bool Matches(UINT sw,UINT sh,UINT ow,UINT oh,DXGI_FORMAT)const;
    SessionStats Stats()const;
private:struct Impl;std::unique_ptr<Impl> impl_;
};
}

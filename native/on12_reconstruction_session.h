#pragma once
#include "on12_reconstruction_resolve.h"
#include "on12_reconstruction_worker_protocol.h"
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
struct SessionFrame {std::array<float,16> camera{};float depth_scale=0,jitter_x=0,jitter_y=0,frame_ms=0,pre_exposure=1;std::uint64_t frame=0,epoch=0;bool reset=false;};
struct SessionStats {std::uint64_t submitted=0,applied=0,failed=0;HRESULT result=S_FALSE;std::array<char,64> provider{};};
// One owner thread. The parent duplicates private pipe endpoints into this
// process before configuration; Initialize consumes them after identity checks.
class Session {
public:
    Session();~Session();Session(const Session&)=delete;Session& operator=(const Session&)=delete;
    HRESULT Initialize(ID3D12Device*,DXGI_FORMAT,const Connection&,const void* vs,size_t vb,const void* prepare,size_t pb,const void* compose,size_t cb,bool* pipes_consumed=nullptr);
    HRESULT Prepare(ID3D12GraphicsCommandList*,UINT slot,ID3D12Resource* color,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* reactive,const DepthParameters&,const CameraMotionParameters* camera=nullptr);
    // Source preparation must already be submitted to this queue. No queue wait
    // on the worker fence is issued unless its completion ACK was received.
    HRESULT Submit(ID3D12CommandQueue*,const SessionFrame&);
    HRESULT WaitOutput(ID3D12CommandQueue*);
    HRESULT Compose(ID3D12GraphicsCommandList*,UINT slot,ID3D12Resource* color,ID3D12Resource* target,float fallback_antialiasing=0);
    // Frame generation: the worker presents each game frame (with UI) into a
    // child window of the game window. PresentTexture is the shared copy target.
    HRESULT InitializePresent(HWND window,std::array<char,64>* provider=nullptr);bool PresentReady()const;ID3D12Resource* PresentTexture()const;
    // The caller has executed the copy into PresentTexture on this queue.
    HRESULT SubmitPresent(ID3D12CommandQueue*);
    // GPU wait until the worker no longer reads the present copy or the frame inputs.
    HRESULT WaitPresented(ID3D12CommandQueue*);
    HRESULT Shutdown();bool Ready()const;bool Matches(UINT sw,UINT sh,UINT ow,UINT oh,DXGI_FORMAT)const;
    SessionStats Stats()const;
private:struct Impl;std::unique_ptr<Impl> impl_;
};
}

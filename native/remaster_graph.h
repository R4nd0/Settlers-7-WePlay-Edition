#pragma once
// Pass graph for remaster effects in the x64 worker, recorded between the
// shared scene inputs and the upscaler. A pass is data: compute stages with
// the resources they read and write, one constant block and its requirements.
// The graph owns transient textures, states, descriptors and GPU timestamps.
//
// Caller contract (docs/REMASTER-FRAME-CONTRACT.md):
//  - one thread; at most `frames_in_flight` recorded lists unfinished;
//  - every external input is in NON_PIXEL_SHADER_RESOURCE and stays there;
//  - the returned scene colour is in NON_PIXEL_SHADER_RESOURCE. With no active
//    pass it is the input itself and nothing is recorded: bit-identical;
//  - descriptor heap, compute root signature and pipeline are clobbered as soon
//    as one pass runs.
#include "on12_reconstruction_depth.h"
#include "on12_frame_generation_camera.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace On12Graphics::Remaster {
using Id=std::uint32_t;
// External inputs. The first four exist today, the others need the contract
// extension (remaster_frame_contract.h) and may be null.
enum Input:Id {Color,Depth,Motion,Reactive,SurfaceNormal,MaterialId,PreGradeColor,ShadowMask,EngineOcclusion,InputCount,ColorOut=31,FirstTransient=32};
constexpr Id Previous=0x80000000u;  // read last frame's content of a history texture
constexpr std::uint32_t Need(Id input){return 1u<<input;}
constexpr std::uint32_t NeedCamera=1u<<30,NeedSun=1u<<31;

struct Sun {std::array<float,3> direction{},colour{};bool valid=false;};  // world space, from the surface towards the sun

struct Frame {
    std::array<ID3D12Resource*,InputCount> inputs{};
    std::uint32_t width=0,height=0;
    Reconstruction::DepthParameters depth{};  // device depth = a + b/distance
    std::array<float,16> camera{};            // game c12..c15 without jitter
    bool sun_mask=false;                      // alpha of Color is the game's shadow result, 1 = sunlit
    float jitter_x=0,jitter_y=0,raster_origin=0,units_to_meters=.01f;
    std::uint64_t sequence=0;bool reset=false;Sun sun;
    double air_seconds=-1;  // time of the wind; negative: real time while pictures come
    std::array<float,3> haze{.714f,.820f,.914f};  // the game's fog colour (c22), display encoded; observed value until Extras delivers it
    // Ambient cube +x -x +y -y +z -z as the game's shaders use it (c12..c17); observed values until Extras delivers it.
    std::array<std::array<float,3>,6> ambient{{{.490f,.499f,.703f},{.528f,.435f,.491f},{.599f,.490f,.489f},{.302f,.290f,.424f},{.602f,.675f,.857f},{.330f,.371f,.523f}}};
};

struct FrameConstants {  // register(b0) of every stage
    float size[4];       // width, height, 1/width, 1/height
    float depth[4];      // a, b, far distance, cleared value
    float ray[4];        // view x/w = ray.x*pixel+ray.z, view y/w = ray.y*pixel+ray.w
    float right[4],up[4],forward[4],eye[4];  // world basis; right.w/up.w: pixels per unit slope; forward.w: metres per unit
    float sun[4],sun_colour[4];              // sun.w = 1 when valid
    std::uint32_t index,flags,depth_flags,ran;  // flags bit 0: history unusable
};
static_assert(sizeof(FrameConstants)==160,"Remaster frame constants ABI");
// False when the matrix is not the game's perspective form.
bool BuildFrameConstants(const Frame& frame,FrameConstants& result)noexcept;

struct Stage {const char* name="";const void* code=nullptr;std::size_t bytes=0;std::vector<Id> reads,writes;std::uint32_t divisor=1,fixed=0;};  // 8x8 groups over size/divisor, or over fixed x fixed
// A pass without stages is a plain switch for a composite that `follows` it.
struct PassDesc {
    std::string name;std::vector<Stage> stages;
    std::uint32_t inputs=0;          // Need(...) bits that must be present
    std::vector<std::string> needs;  // earlier helper passes pulled in with this one
    std::vector<std::string> follows;// runs only when one of these runs (e.g. a shared composite)
    bool helper=false;               // no switch of its own
    std::function<void(const Frame&,void* data,std::size_t capacity)> constants;  // register(b1)
    std::function<bool(const Frame&)> idle;  // true: would change nothing in this frame and is left out
};
struct TextureDesc {const wchar_t* name=L"";DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;std::uint32_t divisor=1;bool history=false;std::uint32_t fixed=0;};  // fixed: a square of this size, whatever the picture
struct Timing {std::string name;double milliseconds=0;};

// Owns every texture its passes use. Wait for the last recorded list before the
// graph is destroyed: freeing them under a running list removes the device.
class Graph {
public:
    static constexpr std::uint32_t MaxPasses=24,MaxStages=96,MaxReads=12,MaxWrites=6,MaxConstants=256;
    HRESULT Initialize(ID3D12Device* device,std::uint32_t frames_in_flight=1);
    Id Texture(const TextureDesc& desc);                 // declare a transient; created on first use
    HRESULT Add(PassDesc pass);                          // in execution order; disabled until Enable
    bool Enable(const std::string& name,bool on);        // false: unknown name or a helper
    bool Enabled(const std::string& name)const;
    void EnableAll(bool on);
    // Never fails the frame: a pass that cannot run is skipped, an error before
    // recording returns the unchanged input with the reason in Error().
    HRESULT Record(ID3D12GraphicsCommandList* list,const Frame& frame,ID3D12Resource** colour);
    void Profile(ID3D12CommandQueue* queue,bool stages=false);  // enables timestamps; stages: also one entry "pass/stage" each
    // Timings of the newest frame known to be complete; empty until then.
    const std::vector<Timing>& Timings()const{return timings_;}
    const std::vector<std::string>& Ran()const{return ran_names_;}  // in the last Record
    HRESULT Error()const{return error_;}
    std::uint64_t TextureBytes()const{return texture_bytes_;}
private:
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Physical {Ptr<ID3D12Resource> resource;D3D12_RESOURCE_STATES state=D3D12_RESOURCE_STATE_COMMON;std::uint64_t written=0,bytes=0;};
    struct Transient {TextureDesc desc;std::array<Physical,2> physical;std::uint32_t current=0,width=0,height=0;};
    struct Pass {PassDesc desc;std::vector<Ptr<ID3D12PipelineState>> pipelines;std::uint32_t needs=0,follows=0;bool enabled=false;};
    struct Slot {std::vector<std::string> names;std::uint32_t queries=0;std::vector<Ptr<ID3D12Resource>> retired;};
    int Find(const std::string& name)const;
    std::uint32_t Select(const Frame& frame)const;
    HRESULT Prepare(const Frame& frame,std::uint32_t active);
    HRESULT Create(Transient& texture,std::uint32_t width,std::uint32_t height);
    void Collect(Slot& slot);
    Ptr<ID3D12Device> device_;Ptr<ID3D12RootSignature> root_;Ptr<ID3D12DescriptorHeap> heap_;Ptr<ID3D12Resource> upload_,readback_;Ptr<ID3D12QueryHeap> queries_;
    unsigned char* mapped_=nullptr;UINT step_=0;double tick_ms_=0;bool stage_times_=false;
    std::vector<Transient> textures_;std::array<Transient,2> chain_;std::vector<Pass> passes_;std::vector<Slot> slots_;
    std::vector<Timing> timings_;std::vector<std::string> ran_names_;
    static constexpr std::uint64_t RetryFrames=120;
    std::uint64_t serial_=0,texture_bytes_=0,failed_at_=0;std::array<std::uint32_t,3> failed_for_{};HRESULT error_=S_OK,failed_=S_OK;
};
}

// Rest hold on the software adapter: steady noise disappears, any change of the
// game's picture, motion or particle mask passes through in the same frame.
#include "on12_rest_hold.h"
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include "on12_spatial_shader.generated.h"
using Microsoft::WRL::ComPtr;
namespace {
void Need(bool okay,const char* what){if(!okay){std::printf("rest hold fixture: %s\n",what);std::exit(1);}}void HR(HRESULT hr,const char* what){Need(SUCCEEDED(hr),what);}
constexpr UINT W=64,H=64;
struct Gpu {
    ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;UINT64 serial=0;
    Gpu(){ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"factory");HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"software adapter");HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"device");
        D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");
        HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list");HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");}
    void Run(){HR(list->Close(),"close");ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);HR(queue->Signal(fence.Get(),++serial),"signal");while(fence->GetCompletedValue()<serial)Sleep(0);HR(device->GetDeviceRemovedReason(),"device lost");HR(allocator->Reset(),"allocator reset");HR(list->Reset(allocator.Get(),nullptr),"list reset");}
    void Move(ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){D3D12_RESOURCE_BARRIER t{};t.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};list->ResourceBarrier(1,&t);}
};
ComPtr<ID3D12Resource> Make(Gpu& g,D3D12_HEAP_TYPE type,D3D12_RESOURCE_DESC d,D3D12_RESOURCE_STATES state){D3D12_HEAP_PROPERTIES h{};h.Type=type;h.CreationNodeMask=h.VisibleNodeMask=1;ComPtr<ID3D12Resource> r;HR(g.device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)),"resource");return r;}
D3D12_RESOURCE_DESC Buffer(UINT64 size){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;return d;}
constexpr auto Shader=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
struct Picture {
    ComPtr<ID3D12Resource> texture,upload;D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};UINT floats;float value[H][W][4]{};
    Picture(Gpu& g,DXGI_FORMAT format,UINT channels):floats(channels){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=W;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Format=format;
        texture=Make(g,D3D12_HEAP_TYPE_DEFAULT,d,Shader);UINT64 size=0;g.device->GetCopyableFootprints(&d,0,1,0,&print,nullptr,nullptr,&size);upload=Make(g,D3D12_HEAP_TYPE_UPLOAD,Buffer(size),D3D12_RESOURCE_STATE_GENERIC_READ);}
    void Fill(float v){for(auto& row:value)for(auto& p:row)for(auto& c:p)c=v;}
    void Send(Gpu& g){unsigned char* data=nullptr;HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&data)),"map");for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)std::memcpy(data+y*print.Footprint.RowPitch+x*floats*4,value[y][x],floats*4);upload->Unmap(0,nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{texture.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},from{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};from.PlacedFootprint=print;g.Move(texture.Get(),Shader,D3D12_RESOURCE_STATE_COPY_DEST);g.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);g.Move(texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,Shader);}
};
}
int main(){
    ComPtr<ID3DBlob> code[2],errors;for(int n=0;n<2;++n)if(FAILED(D3DCompile(On12RestHoldShader,std::strlen(On12RestHoldShader),"rest",nullptr,nullptr,n?"PS":"VS",n?"ps_5_0":"vs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code[n],&errors))){
        std::printf("%s\n",errors?static_cast<const char*>(errors->GetBufferPointer()):"compile");return 1;}
    Gpu g;On12Graphics::Reconstruction::RestHold hold;HR(hold.Initialize(g.device.Get(),W,H,W,H,code[0]->GetBufferPointer(),code[0]->GetBufferSize(),code[1]->GetBufferPointer(),code[1]->GetBufferSize()),"initialize");
    Picture sdk(g,DXGI_FORMAT_R32G32B32A32_FLOAT,4),game(g,DXGI_FORMAT_R32G32B32A32_FLOAT,4),mask(g,DXGI_FORMAT_R32_FLOAT,1),motion(g,DXGI_FORMAT_R32G32_FLOAT,2);game.Fill(.5f);mask.Fill(0);motion.Fill(0);
    D3D12_RESOURCE_DESC held=hold.Output()->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};UINT64 size=0;g.device->GetCopyableFootprints(&held,0,1,0,&print,nullptr,nullptr,&size);auto readback=Make(g,D3D12_HEAP_TYPE_READBACK,Buffer(size),D3D12_RESOURCE_STATE_COPY_DEST);
    float out[H][W]{};unsigned frame=0;
    const auto step=[&]{const float noise=(frame&1)?.02f:-.02f;for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)for(float& c:sdk.value[y][x])c=game.value[y][x][0]+.1f+noise;
        for(auto* p:{&sdk,&game,&mask,&motion})p->Send(g);HR(hold.Record(g.list.Get(),frame%3,sdk.texture.Get(),game.texture.Get(),mask.texture.Get(),motion.texture.Get(),.25f,-.125f),"record");
        g.Move(hold.Output(),Shader,D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION from{hold.Output(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},to{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=print;g.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);g.Move(hold.Output(),D3D12_RESOURCE_STATE_COPY_SOURCE,Shader);
        g.Run();unsigned char* data=nullptr;HR(readback->Map(0,nullptr,reinterpret_cast<void**>(&data)),"read");for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x){std::uint32_t v=0;std::memcpy(&v,data+y*print.Footprint.RowPitch+x*4,4);out[y][x]=(v&1023)/1023.f;}readback->Unmap(0,nullptr);++frame;return noise;};
    const auto close=[](float a,float b,float e){return std::fabs(a-b)<=e;};
    float noise=step();Need(close(out[20][20],.6f+noise,.002f),"first frame is the upscaler's own");
    for(int n=0;n<90;++n)step();float low=1,high=0;for(int n=0;n<8;++n){step();low=(std::min)(low,out[20][20]);high=(std::max)(high,out[20][20]);}
    Need(high-low<.0025f&&close(low,.6f,.003f),"steady noise is gone and the mean is kept");
    for(UINT y=30;y<34;++y)for(UINT x=30;x<34;++x)for(float& c:game.value[y][x])c=.2f;  // a unit walks in
    noise=step();Need(close(out[31][31],.3f+noise,.002f)&&close(out[31][34],.6f+noise,.002f),"a changed picture passes in the same frame, with its border");Need(close(out[20][20],.6f,.003f),"pixels elsewhere stay held");
    mask.value[10][10][0]=.3f;motion.value[50][50][0]=.5f;noise=step();Need(close(out[10][10],.6f+noise,.002f),"particles pass");Need(close(out[50][50],.6f+noise,.002f),"moving pixels pass");
    hold.Invalidate();noise=step();Need(close(out[20][20],.6f+noise,.002f),"camera movement releases everything at once");
    Need(hold.Frames()==frame,"frame count");std::puts("{\"fixture\":\"rest-hold\",\"passed\":true}");return 0;
}

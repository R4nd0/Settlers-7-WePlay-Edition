// Still view pass on the software adapter: the change from jitter phase to jitter
// phase disappears into the mean of the cycle, any real change passes at once.
#include "on12_fsr_still.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
using Microsoft::WRL::ComPtr;
namespace {
void Need(bool okay,const char* what){if(!okay){std::printf("still view fixture: %s\n",what);std::exit(1);}}void HR(HRESULT hr,const char* what){Need(SUCCEEDED(hr),what);}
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
constexpr auto Shader=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
struct Picture {
    ComPtr<ID3D12Resource> texture,upload;D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};UINT floats;float value[H][W][4]{};
    Picture(Gpu& g,DXGI_FORMAT format,UINT channels):floats(channels){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=W;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Format=format;
        texture=Make(g,D3D12_HEAP_TYPE_DEFAULT,d,Shader);UINT64 size=0;g.device->GetCopyableFootprints(&d,0,1,0,&print,nullptr,nullptr,&size);upload=Make(g,D3D12_HEAP_TYPE_UPLOAD,Buffer(size),D3D12_RESOURCE_STATE_GENERIC_READ);}
    void Fill(float v){for(auto& row:value)for(auto& p:row)for(auto& c:p)c=v;}
    void Send(Gpu& g){unsigned char* data=nullptr;HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&data)),"map");for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)std::memcpy(data+y*print.Footprint.RowPitch+x*floats*4,value[y][x],floats*4);upload->Unmap(0,nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{texture.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},from{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};from.PlacedFootprint=print;g.Move(texture.Get(),Shader,D3D12_RESOURCE_STATE_COPY_DEST);g.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);g.Move(texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,Shader);}
};
// Fire at 2:3: colours that run through the picture, all of it marked as particles. The upscaled picture is
// grey, so everything comes from the pass. Its steps must not be larger where the nearest render pixel changes.
float Raster(Gpu& g){
    constexpr UINT Out=W*3/2,Phases=18,Frames=40;static_assert(Out*8%D3D12_TEXTURE_DATA_PITCH_ALIGNMENT==0,"half float rows");constexpr auto Written=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    On12Graphics::Reconstruction::FsrStill still;HR(still.Initialize(g.device.Get(),W,H,Out,Out,Phases),"initialize the raster check");
    Picture game(g,DXGI_FORMAT_R32G32B32A32_FLOAT,4),colour(g,DXGI_FORMAT_R32G32B32A32_FLOAT,4),motion(g,DXGI_FORMAT_R32G32_FLOAT,2),mask(g,DXGI_FORMAT_R32_FLOAT,1);motion.Fill(0);colour.Fill(0);mask.Fill(1);
    auto output=Make(g,D3D12_HEAP_TYPE_DEFAULT,still.Target()->GetDesc(),Written),readback=Make(g,D3D12_HEAP_TYPE_READBACK,Buffer(Out*8*Out),D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};print.Footprint={DXGI_FORMAT_R16G16B16A16_FLOAT,Out,Out,1,Out*8};
    const auto real=[](unsigned short v){return v?std::ldexp(1.f+static_cast<float>(v&1023)/1024,static_cast<int>((v>>10)&31)-15):0.f;};double border=0,inside=0;unsigned borders=0,insides=0;
    for(unsigned frame=0;frame<Frames;++frame){const float jx=((frame%Phases)*7%Phases+.5f)/Phases-.5f,jy=((frame%Phases)*11%Phases+.5f)/Phases-.5f;
        // The render pixel n shows the place n - jitter.
        for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)for(UINT c=0;c<4;++c)game.value[y][x][c]=.5f+.24f*std::sin(.55f*(x-jx)+.21f*(y-jy)+.7f*frame)+.24f*std::sin(.6f*(y-jy)-.17f*(x-jx)+1.1f*frame);
        for(Picture* p:{&game,&colour,&motion,&mask})p->Send(g);
        still.Record(g.list.Get(),game.texture.Get(),colour.texture.Get(),motion.texture.Get(),mask.texture.Get(),output.Get(),jx,jy,frame+1,0);
        g.Move(output.Get(),Written,D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION from{output.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},to{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=print;
        g.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);g.Move(output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,Written);g.Run();if(frame<Phases)continue;
        const unsigned short* texel=nullptr;HR(readback->Map(0,nullptr,reinterpret_cast<void**>(const_cast<unsigned short**>(&texel))),"read");
        for(UINT y=8;y<Out-8;++y)for(UINT x=8;x<Out-8;++x){const auto nearest=[&](UINT at){return std::floor((at+.5f)*W/Out+jx);};const double step=std::fabs(real(texel[(y*Out+x+1)*4])-real(texel[(y*Out+x)*4]));if(nearest(x)!=nearest(x+1)){border+=step;++borders;}else{inside+=step;++insides;}}
        readback->Unmap(0,nullptr);}
    return static_cast<float>((border/borders)/(inside/insides));
}
}
int main(){
    constexpr UINT Phases=8;constexpr auto Written=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    Gpu g;On12Graphics::Reconstruction::FsrStill still;HR(still.Initialize(g.device.Get(),W,H,W,H,Phases),"initialize");
    Picture game(g,DXGI_FORMAT_R32G32B32A32_FLOAT,4),colour(g,DXGI_FORMAT_R32G32B32A32_FLOAT,4),motion(g,DXGI_FORMAT_R32G32_FLOAT,2),mask(g,DXGI_FORMAT_R32_FLOAT,1);game.Fill(.5f);motion.Fill(0);mask.Fill(0);colour.Fill(0);
    auto d=still.Target()->GetDesc();auto output=Make(g,D3D12_HEAP_TYPE_DEFAULT,d,Written),upload=Make(g,D3D12_HEAP_TYPE_UPLOAD,Buffer(W*8*H),D3D12_RESOURCE_STATE_GENERIC_READ),readback=Make(g,D3D12_HEAP_TYPE_READBACK,Buffer(W*8*H),D3D12_RESOURCE_STATE_COPY_DEST);
    static_assert(W*8%D3D12_TEXTURE_DATA_PITCH_ALIGNMENT==0,"half float rows");D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};print.Footprint={DXGI_FORMAT_R16G16B16A16_FLOAT,W,H,1,W*8};
    const auto half=[](float v){int e=0;const float m=std::frexp(v,&e);return v>0?static_cast<unsigned short>(((e+14)<<10)+std::lround((m*2-1)*1024)):static_cast<unsigned short>(0);};
    const auto real=[](unsigned short v){return v?std::ldexp(1.f+static_cast<float>(v&1023)/1024,static_cast<int>(v>>10)-15):0.f;};
    float out[H][W]{};unsigned frame=0;float drift=0,cloud=0;std::array<float,3> taken{};const float ripple[Phases]{.05f,-.05f,.03f,-.04f,.02f,-.03f,.04f,-.02f};  // sum zero
    // The game's picture also changes with the phase; the upscaled one shows less of it.
    const auto step=[&](float raw=.2f){const unsigned phase=frame%Phases;auto shown=game;unsigned short* texel=nullptr;HR(upload->Map(0,nullptr,reinterpret_cast<void**>(&texel)),"map");
        for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)for(UINT c=0;c<4;++c){texel[(y*W+x)*4+c]=half((game.value[y][x][0]+.1f+((x+y)&1?-1:1)*ripple[phase])*(1-cloud*taken[0]));shown.value[y][x][c]+=ripple[phase]*raw*10;}upload->Unmap(0,nullptr);
        for(auto& row:colour.value)for(auto& p:row)p[3]=cloud;shown.Send(g);colour.Send(g);motion.Send(g);mask.Send(g);g.Move(still.Target(),Written,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION to{still.Target(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},from{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};from.PlacedFootprint=print;g.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        g.Move(still.Target(),D3D12_RESOURCE_STATE_COPY_DEST,Written);still.Record(g.list.Get(),shown.texture.Get(),colour.texture.Get(),motion.texture.Get(),mask.texture.Get(),output.Get(),phase/16.f,-(phase/32.f),frame+1,drift,taken);
        g.Move(output.Get(),Written,D3D12_RESOURCE_STATE_COPY_SOURCE);from={output.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};to={readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=print;g.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);g.Move(output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,Written);
        g.Run();HR(readback->Map(0,nullptr,reinterpret_cast<void**>(&texel)),"read");for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)out[y][x]=real(texel[(y*W+x)*4]);readback->Unmap(0,nullptr);++frame;return ripple[phase];};
    const auto close=[](float a,float b,float e){return std::fabs(a-b)<=e;};
    const auto range=[&](unsigned frames,UINT y,UINT x){float low=9,high=-9;for(unsigned n=0;n<frames;++n){step();low=(std::min)(low,out[y][x]);high=(std::max)(high,out[y][x]);}return high-low;};
    float noise=step();Need(close(out[20][20],.6f+noise,.002f),"the first frame is the upscaler's own");
    for(unsigned n=1;n<3*Phases;++n)step();Need(range(3*Phases,20,20)<.0015f&&close(out[20][20],.6f,.002f),"constant mean of the cycle");
    for(UINT y=30;y<34;++y)for(UINT x=30;x<34;++x)for(float& c:game.value[y][x])c=.2f;  // something appears and stays
    step();Need(out[31][31]<.36f,"a changed picture passes in the same frame");Need(close(out[20][20],.6f,.002f),"pixels elsewhere stay constant");
    for(unsigned n=0;n<5*Phases;++n)step();Need(range(2*Phases,31,31)<.0015f&&close(out[31][31],.3f,.003f),"the new picture becomes constant too");
    motion.value[50][50][0]=1;noise=step();Need(close(out[50][50],.6f+noise,.002f),"an object that moves shows the upscaler's own");motion.value[50][50][0]=0;
    mask.value[10][10][0]=1;for(unsigned n=0;n<5*Phases;++n)step();Need(range(2*Phases,10,10)<.0015f&&close(out[10][10],.5f,.003f),"a pixel without history shows the game's picture, calm as well");mask.value[10][10][0]=0;for(unsigned n=0;n<4*Phases;++n)step();
    // A cloud drifts in and out again: the picture follows in a straight line, never back, a little late, and is constant afterwards.
    {taken={.6f,.6f,.6f};const float slope=.0005f;float before=out[20][20],most=0,back=0,late=0;
        for(int way:{1,-1}){for(unsigned n=0;n<60*Phases;++n){cloud+=way*slope;step();const float gone=way*(before-out[20][20]);before=out[20][20];if(n>4*Phases){most=(std::max)(most,gone);back=(std::max)(back,-gone);late=(std::max)(late,std::fabs(out[20][20]-.6f*(1-cloud*.6f)));}}
            std::printf("cloud: step %.5f of %.5f, back %.5f, late %.5f\n",most,.6f*.6f*slope,back,late);Need(most<.0009f&&back<.0002f&&late<.6f*.6f*slope*2*Phases+.0015f,"a cloud is followed evenly");}
        cloud=.2f;for(unsigned n=0;n<4*Phases;++n)step();Need(range(2*Phases,20,20)<.0015f&&close(out[20][20],.6f*(1-.2f*.6f),.003f),"constant under a cloud that stands");
        motion.value[50][50][0]=1;noise=step();Need(close(out[50][50],(.6f+noise)*(1-.2f*.6f),.002f),"an object under a cloud");motion.value[50][50][0]=0;taken={};cloud=0;for(unsigned n=0;n<4*Phases;++n)step();}
    still.Restart();noise=step();Need(close(out[20][20],.6f+noise,.002f),"a new look starts at once");
    // The camera eases out: no comparison with the cycle before, a short mean instead.
    for(unsigned n=0;n<2*Phases;++n)step();drift=.1f;step();step();Need(close(out[20][20],.6f,.06f),"easing out stays near the picture");
    game.Fill(.3f);frame+=Phases;noise=step();Need(close(out[20][20],.4f+noise,.002f),"another view shows the upscaler's own");for(unsigned n=1;n<Phases;++n)step();
    game.Fill(.5f);frame+=Phases;noise=step();Need(close(out[20][20],.6f+noise,.002f),"a gap in the frames starts anew");
    // The camera starts to pan slowly out of a view that stood: far things move less than the limit for objects, and
    // must neither smear nor lag. Afterwards it stops, and the picture becomes constant again.
    {const auto pattern=[&](float at){for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x)for(float& c:game.value[y][x])c=.4f+.3f*std::sin(1.5f*(x-at));};
        float worst=0;for(unsigned stood:{Phases+Phases/2,2*Phases,5*Phases})for(const float speed:{.05f,.12f,.2f,.5f}){
            float at=0;still.Restart();drift=0;motion.Fill(0);pattern(at);for(unsigned n=0;n<stood;++n)step();
            drift=speed>.4f?.1f:speed*.6f;  // the last one is near ground: five times the camera's figure
            for(auto& row:motion.value)for(auto& p:row)p[0]=-speed;
            for(unsigned n=0;n<3*Phases;++n){at+=speed;pattern(at);noise=step();for(UINT y=8;y<H-8;++y)for(UINT x=8;x<W-8;++x)worst=(std::max)(worst,std::fabs(out[y][x]-game.value[y][x][0]-.1f));}
            drift=0;motion.Fill(0);for(unsigned n=0;n<5*Phases;++n)step();Need(range(2*Phases,20,20)<.0015f&&close(out[20][20],game.value[20][20][0]+.1f,.004f),"constant after a pan");}
        std::printf("slow pan: largest error %.4f\n",worst);Need(worst<.06f,"a slow pan out of a view that stood smears");
        // The game's camera eases out, a tenth less every frame. While it creeps, the picture must not start to flicker again.
        worst=0;for(const float ratio:{1.f,.2f}){float at=0,speed=.6f;still.Restart();motion.Fill(0);unsigned n=0;
            for(;speed>1e-6f;++n,speed*=.9f){at+=speed;drift=speed*ratio;for(auto& row:motion.value)for(auto& p:row)p[0]=-speed;pattern(at);step();
                if(speed*ratio<.002f)for(UINT y=8;y<H-8;++y)for(UINT x=8;x<W-8;++x)worst=(std::max)(worst,std::fabs(out[y][x]-game.value[y][x][0]-.1f));}
            drift=0;motion.Fill(0);for(n=0;n<5*Phases;++n)step();Need(range(2*Phases,20,20)<.0015f,"constant after easing out");}
        std::printf("easing out: largest error %.4f\n",worst);Need(worst<.02f,"the picture flickers while the camera eases out");game.Fill(.5f);}
    const float raster=Raster(g);std::printf("fire: steps at the borders of the render pixels %.3f times those inside\n",raster);Need(raster<1.1f,"no raster of the render pixels in fire");
    std::puts("{\"fixture\":\"fsr-still\",\"passed\":true}");return 0;
}

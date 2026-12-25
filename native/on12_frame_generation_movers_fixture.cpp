// The motion of small movers from the picture (on12_frame_generation_movers.hlsl), on
// the software device: a box that moves gets its displacement, everything the known
// motion explains stays untouched, and the first frame changes nothing.
#include "on12_reconstruction_link.h"
#include "on12_frame_generation_movers.h"
#include "on12_frame_generation_shrink.shader.h"
#include "on12_frame_generation_search.shader.h"
#include "on12_frame_generation_choose.shader.h"
#include <cstdio>
#include <functional>
#include <vector>
using namespace On12Graphics::Reconstruction;namespace L=Link;using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT W=192,H=128;constexpr auto Common=D3D12_RESOURCE_STATE_COMMON,Read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,Write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
struct Texture {ComPtr<ID3D12Resource> texture,buffer;D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};};
Texture Make(ID3D12Device* device,DXGI_FORMAT format,bool upload){Texture t;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=W;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.Format=format;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    auto heap=L::Heap(D3D12_HEAP_TYPE_DEFAULT);L::HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,Common,nullptr,IID_PPV_ARGS(&t.texture)),"texture");UINT64 bytes=0;device->GetCopyableFootprints(&d,0,1,0,&t.print,nullptr,nullptr,&bytes);
    D3D12_RESOURCE_DESC b{};b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=bytes;b.Height=b.DepthOrArraySize=b.MipLevels=1;b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;heap=L::Heap(upload?D3D12_HEAP_TYPE_UPLOAD:D3D12_HEAP_TYPE_READBACK);
    L::HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,upload?D3D12_RESOURCE_STATE_GENERIC_READ:D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&t.buffer)),"buffer");return t;}
void Copy(ID3D12GraphicsCommandList* list,Texture& t,bool upload){D3D12_TEXTURE_COPY_LOCATION b{},a{};b.pResource=t.buffer.Get();b.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;b.PlacedFootprint=t.print;a.pResource=t.texture.Get();list->CopyTextureRegion(upload?&a:&b,0,0,0,upload?&b:&a,nullptr);}
unsigned char Noise(int x,int y,unsigned salt){unsigned v=static_cast<unsigned>(x)*374761393u+static_cast<unsigned>(y)*668265263u+salt*2246822519u;v=(v^(v>>13))*1274126177u;return static_cast<unsigned char>(40+((v^(v>>16))&127));}
unsigned char Smooth(int x,int y,unsigned salt){int sum=0;for(int n=0;n<9;++n)sum+=Noise(x+n%3,y+n/3,salt);return static_cast<unsigned char>(sum/9);} // not alias-free noise: like a picture
}
int main(){try{
    ComPtr<IDXGIFactory4> factory;L::HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"factory");ComPtr<IDXGIAdapter> warp;L::HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"software adapter");
    ComPtr<ID3D12Device> device;L::HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"device");L::Queue queue(device.Get());
    MoverMotion movers;L::HR(movers.Initialize(device.Get(),W,H,{{g_Shrink,sizeof(g_Shrink)},{g_Search,sizeof(g_Search)},{g_Choose,sizeof(g_Choose)}}),"mover passes");
    Texture picture=Make(device.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,true),known=Make(device.Get(),DXGI_FORMAT_R16G16_FLOAT,true),motion=Make(device.Get(),DXGI_FORMAT_R16G16_FLOAT,false);
    // One frame: the ground is moved by `pan`, the box stands at `box`; `half` is the known x motion (half float). Returns x,y pairs in quarter pixels.
    const auto frame=[&](std::uint64_t sequence,int pan,int box,std::uint16_t half,bool reset){
        unsigned char* p=nullptr;picture.buffer->Map(0,nullptr,reinterpret_cast<void**>(&p));
        for(int y=0;y<static_cast<int>(H);++y)for(int x=0;x<static_cast<int>(W);++x){const bool in=x>=box&&x<box+24&&y>=40&&y<88;auto* c=p+static_cast<size_t>(y)*picture.print.Footprint.RowPitch+static_cast<size_t>(x)*4;for(unsigned n=0;n<3;++n)c[n]=in?static_cast<unsigned char>(80+Smooth(x-box,y,9+n)):Smooth(x-pan+1000,y,n);c[3]=255;}picture.buffer->Unmap(0,nullptr);
        known.buffer->Map(0,nullptr,reinterpret_cast<void**>(&p));for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x){auto* v=reinterpret_cast<std::uint16_t*>(p+static_cast<size_t>(y)*known.print.Footprint.RowPitch)+static_cast<size_t>(x)*2;v[0]=half;v[1]=0;}known.buffer->Unmap(0,nullptr);
        queue.Begin();auto* list=queue.list.Get();for(auto* t:{&picture,&known}){L::Barrier(list,t->texture.Get(),Common,D3D12_RESOURCE_STATE_COPY_DEST);Copy(list,*t,true);L::Barrier(list,t->texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,t==&known?D3D12_RESOURCE_STATE_COPY_SOURCE:Read);}
        L::Barrier(list,motion.texture.Get(),Common,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(motion.texture.Get(),known.texture.Get());L::Barrier(list,known.texture.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,Read);L::Barrier(list,motion.texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,Write);
        movers.Record(list,picture.texture.Get(),known.texture.Get(),motion.texture.Get(),sequence,reset);
        L::Barrier(list,motion.texture.Get(),Write,D3D12_RESOURCE_STATE_COPY_SOURCE);Copy(list,motion,false);L::Barrier(list,motion.texture.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,Common);for(auto* t:{&picture,&known})L::Barrier(list,t->texture.Get(),Read,Common);queue.Execute();queue.Drain();
        std::vector<std::uint16_t> out(static_cast<size_t>(W)*H*2);motion.buffer->Map(0,nullptr,reinterpret_cast<void**>(&p));for(UINT y=0;y<H;++y)memcpy(out.data()+static_cast<size_t>(y)*W*2,p+static_cast<size_t>(y)*motion.print.Footprint.RowPitch,W*4);motion.buffer->Unmap(0,nullptr);return out;};
    const auto value=[](std::uint16_t h){const int e=(h>>10)&31;const float m=e?std::ldexp(1.f+(h&1023)/1024.f,e-15):std::ldexp((h&1023)/1024.f,-14);return (h&0x8000)?-m:m;};
    // Share of the box with the displacement (dx,0), and pixels changed well outside it.
    const auto check=[&](const std::vector<std::uint16_t>& m,int box,float dx,std::uint16_t half,float& inside,unsigned& outside){unsigned good=0;outside=0;
        for(int y=0;y<static_cast<int>(H);++y)for(int x=0;x<static_cast<int>(W);++x){const auto* v=&m[(static_cast<size_t>(y)*W+static_cast<size_t>(x))*2];if(x>=box&&x<box+24&&y>=40&&y<88)good+=std::fabs(value(v[0])-dx)<.6f&&std::fabs(value(v[1]))<.6f;
            else if((x<box-16||x>=box+40||y<24||y>=104)&&x>8&&x<static_cast<int>(W)-8&&(v[0]!=half||v[1]!=0))++outside;}inside=good/(24.f*48);};
    float inside=0;unsigned outside=0;bool passed=true;const auto expect=[&](const char* what,bool good){printf("%s: %.2f of the box, %u outside%s\n",what,inside,outside,good?"":" FAILED");passed&=good;};
    check(frame(1,0,60,0,false),60,0,0,inside,outside);expect("first frame",outside==0&&inside==1);
    check(frame(2,0,65,0,false),65,-5,0,inside,outside);expect("mover",inside>.85f&&outside==0);
    check(frame(3,0,65,0,false),65,0,0,inside,outside);expect("mover at rest",inside==1&&outside==0);
    check(frame(4,3,71,0xC200/*-3*/,false),71,-6,0xC200,inside,outside);expect("mover under a camera pan",inside>.85f&&outside==0);
    check(frame(6,3,76,0,false),76,0,0,inside,outside);expect("gap in the sequence",inside==1&&outside==0);
    check(frame(7,3,81,0,true),81,0,0,inside,outside);expect("reset",inside==1&&outside==0);
    puts(passed?"mover motion ok":"mover motion FAILED");return passed?0:1;
}catch(const std::exception& e){printf("mover motion fixture: %s\n",e.what());return 2;}}

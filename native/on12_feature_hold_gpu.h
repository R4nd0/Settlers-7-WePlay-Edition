// Part of on12_spatial_hook.cpp in the GPU fixture build only: the held program exchange
// (docs/ON12-HOOK-CPU.md) through the installed device hooks, on the real D3D9On12 runtime.
// Authored programs and pictures only. Every picture with held programs is compared with the
// same draws where each exchange is taken back at once.
#pragma once
#include <cstdio>
#include <fstream>

namespace {
namespace FeatureHoldGpu {
using RemasterMaterial::Key;
unsigned checks=0;
#define S7_HOLD(x) do{++checks;if(!(x)){std::fprintf(stderr,"feature hold: check failed at %d\n",__LINE__);return __LINE__;}}while(false)

ComPtr<ID3DBlob> Compile(const std::string& text,const char* entry,const char* model){ComPtr<ID3DBlob> code,error;
    if(FAILED(D3DCompile(text.data(),text.size(),nullptr,nullptr,nullptr,entry,model,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error))&&error)std::fprintf(stderr,"%s\n",static_cast<const char*>(error->GetBufferPointer()));return code;}
// The program file of a feature: one pair, the same replacement as full and as light program.
bool Programs(const std::wstring& path,IDirect3DVertexShader9* vs,IDirect3DPixelShader9* ps,ID3DBlob* replacement){
    using namespace RemasterMaterial;FilePair pair{};FileProgram program{};FileHeader head{};
    if(!Identity(vs,pair.vertex)||!Identity(ps,pair.pixel))return false;pair.program=0;pair.group=1;
    program.offset=0;program.bytes=static_cast<std::uint32_t>(replacement->GetBufferSize());if(!Hash(replacement->GetBufferPointer(),program.bytes,program.hash))return false;
    std::vector<char> body(sizeof pair+2*sizeof program+program.bytes);std::memcpy(body.data(),&pair,sizeof pair);
    for(int n=0;n<2;++n)std::memcpy(body.data()+sizeof pair+n*sizeof program,&program,sizeof program);std::memcpy(body.data()+sizeof pair+2*sizeof program,replacement->GetBufferPointer(),program.bytes);
    std::memcpy(head.magic,"S7MATRL1",8);head.version=1;head.pairs=1;head.programs=2;head.bytes=static_cast<std::uint32_t>(body.size());if(!Hash(body.data(),body.size(),head.body))return false;
    std::ofstream out(path.c_str(),std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(&head),sizeof head);out.write(body.data(),static_cast<std::streamsize>(body.size()));return out.good();
}
bool Picture(const std::wstring& path,std::uint32_t size,DWORD colour){RemasterMaterial::TextureHeader head{};std::memcpy(head.magic,"S7ROCK01",8);head.size=size;size_t pixels=0;
    for(std::uint32_t side=size;side;side>>=1){pixels+=size_t(side)*side;++head.levels;}const std::vector<DWORD> all(pixels,colour);
    std::ofstream out(path.c_str(),std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(&head),sizeof head);out.write(reinterpret_cast<const char*>(all.data()),static_cast<std::streamsize>(pixels*4));return out.good();}

struct Stage {
    IDirect3DDevice9* d=nullptr;IDirect3DDevice9* raw=nullptr;ComPtr<IDirect3DVertexShader9> vertex;std::array<ComPtr<IDirect3DPixelShader9>,6> game;std::array<ComPtr<IDirect3DPixelShader9>,6> own;  // own: the object the runtime knows
    ComPtr<IDirect3DTexture9> pictures[2];ComPtr<IDirect3DVertexBuffer9> quads;bool at_once=false;
    static constexpr DWORD Format=D3DFVF_XYZ|D3DFVF_TEX1;struct Vertex{float x,y,z,u,v;};
    std::uint64_t* draws[5]{&materials.counters.draws,&roads.counters.draws,&cloth.counters.draws,&units.counters.draws,&farground.counters.draws};
    bool Same(int feature)const{ComPtr<IDirect3DPixelShader9> now;return SUCCEEDED(raw->GetPixelShader(&now))&&now==own[feature];}
    bool Draw(int quad){const bool good=SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,quad*4,2));if(at_once)Features::Restore();return good;}
    bool Bind(int feature){const float map[3][4]{{8,8,1000,1000},{.125f,.125f,.125f,.125f},{0,0,0,0}};if(FAILED(d->SetVertexShaderConstantF(66,map[0],1))||FAILED(d->SetVertexShaderConstantF(68,map[1],1))||FAILED(d->SetVertexShaderConstantF(72,map[2],1)))return false;
        static const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};const float tint[]{1,.9f,.8f,1};
        // A block created with D3DSBT_ALL in the scene keeps the scaled viewport, with and without held programs: set the full one.
        const D3DVIEWPORT9 full{0,0,output_width,output_height,0,1};if(FAILED(d->SetViewport(&full)))return false;
        return SUCCEEDED(d->SetRenderState(D3DRS_ZENABLE,FALSE))&&SUCCEEDED(d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE))&&SUCCEEDED(d->SetRenderState(D3DRS_COLORWRITEENABLE,15))&&SUCCEEDED(d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))
            &&SUCCEEDED(d->SetFVF(Format))&&SUCCEEDED(d->SetStreamSource(0,quads.Get(),0,sizeof(Vertex)))&&SUCCEEDED(d->SetVertexShader(vertex.Get()))&&SUCCEEDED(d->SetVertexShaderConstantF(12,identity,4))
            &&SUCCEEDED(d->SetPixelShader(game[feature].Get()))&&SUCCEEDED(d->SetPixelShaderConstantF(0,tint,1))&&SUCCEEDED(d->SetTexture(0,pictures[0].Get()))&&SUCCEEDED(d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP));
    }
    // Four draws of the same programs; a texture, a constant and a sampler, and a render state change between them.
    bool Four(int feature){const float other[]{.4f,1,.5f,1};
        return Bind(feature)&&Draw(0)&&SUCCEEDED(d->SetTexture(0,pictures[1].Get()))&&Draw(1)
            &&SUCCEEDED(d->SetPixelShaderConstantF(0,other,1))&&SUCCEEDED(d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP))&&SUCCEEDED(d->SetTexture(0,pictures[0].Get()))&&Draw(2)
            &&SUCCEEDED(d->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_BLUE))&&Draw(3)&&SUCCEEDED(d->SetRenderState(D3DRS_COLORWRITEENABLE,15));}
    bool Clear(){return SUCCEEDED(d->Clear(0,nullptr,D3DCLEAR_TARGET,0xff203040,1,0));}
    bool Read(std::vector<DWORD>& out){ComPtr<IDirect3DSurface9> target,copy;D3DSURFACE_DESC desc{};D3DLOCKED_RECT r{};
        if(FAILED(raw->GetRenderTarget(0,&target))||FAILED(target->GetDesc(&desc))||FAILED(raw->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr))
            ||FAILED(raw->GetRenderTargetData(target.Get(),copy.Get()))||FAILED(copy->LockRect(&r,nullptr,D3DLOCK_READONLY)))return false;
        out.resize(size_t(desc.Width)*desc.Height);for(UINT y=0;y<desc.Height;++y)std::memcpy(&out[size_t(y)*desc.Width],static_cast<const char*>(r.pBits)+size_t(y)*r.Pitch,desc.Width*4);return SUCCEEDED(copy->UnlockRect());}
    // One draw whose exchange stays: the runtime now has the replacement bound.
    bool Hold(int feature){at_once=false;return Bind(feature)&&Draw(0)&&Features::held&&!Same(feature);}
};

template<class Frame,class End> int Cost(Stage&,Frame&&,End&&);template<class Frame,class End> int Trace(Stage&,Frame&&,End&&);  // on12_hook_cost_gpu.h
int Run(IDirect3DDevice9* device,D3DPRESENT_PARAMETERS pp,IDirect3DVertexShader9* ui_vertex,IDirect3DPixelShader9* ui_pixel){
    Stage g;g.d=device;g.raw=context->NativeDevice();checks=0;
    wchar_t folder[MAX_PATH]{};S7_HOLD(GetCurrentDirectoryW(MAX_PATH,folder));directory=folder;
    const auto vs=Compile("float4x4 g_VSMainViewProjectionMatrix:register(c12);struct O{float4 p:POSITION;float2 t:TEXCOORD0;};O VS(float3 p:POSITION,float2 t:TEXCOORD0){O o;o.p=mul(g_VSMainViewProjectionMatrix,float4(p,1));o.t=t;return o;}","VS","vs_3_0");
    S7_HOLD(vs&&SUCCEEDED(device->CreateVertexShader(static_cast<const DWORD*>(vs->GetBufferPointer()),&g.vertex)));
    const struct{const char* sampler;unsigned first;const wchar_t* name;}part[5]{{"s12",216,L"materials"},{"s11",200,L"roads"},{nullptr,188,L"cloth"},{nullptr,204,L"units"},{"s11",196,L"farground"}};
    for(int n=0;n<6;++n){
        const std::string head="sampler s:register(s0);float4 tint:register(c0);float4 PS(float2 t:TEXCOORD0):COLOR{float4 c=tex2D(s,t*3)*tint*"+std::to_string(1-n*.06)+";";
        const auto code=Compile(head+"return c;}","PS","ps_3_0");S7_HOLD(code&&SUCCEEDED(device->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&g.game[n])));
        S7_HOLD(SUCCEEDED(device->SetPixelShader(g.game[n].Get()))&&SUCCEEDED(g.raw->GetPixelShader(&g.own[n])));if(n==5)break;
        // Uses the feature's own sampler and constant, so a lost binding shows in the picture.
        std::string text="float4 mine:register(c"+std::to_string(part[n].first)+");";if(part[n].sampler)text+=std::string("sampler own:register(")+part[n].sampler+");";
        text+=head+"return float4(c.bgr*.7+saturate(abs(mine.xyz))*.1"+(part[n].sampler?"+tex2D(own,t).rgb*.2":"")+",c.a);}";
        const auto replacement=Compile(text,"PS","ps_3_0");S7_HOLD(replacement);S7_HOLD(Programs(directory+L"\\hold-"+part[n].name+L".bin",g.vertex.Get(),g.game[n].Get(),replacement.Get()));
    }
    S7_HOLD(Picture(directory+L"\\hold-rock.bin",64,0xff40a0e0)&&Picture(directory+L"\\hold-road.bin",1024,0xffe06020)&&Picture(directory+L"\\hold-land.bin",64,0xff30d050));
    {const auto file=[&](const wchar_t* name){return directory+L"\\hold-"+name+L".bin";};
        RemasterMaterial::Settings m;m.groups=RemasterMaterial::Rock;S7_HOLD(materials.Open(file(L"materials"),file(L"rock"),m));material_opened=true;
        RemasterRoads::Settings r;r.enabled=true;S7_HOLD(roads.Open(file(L"roads"),file(L"road"),r));roads_opened=true;
        RemasterCloth::Settings c;c.groups=RemasterCloth::Glass;S7_HOLD(cloth.Open(file(L"cloth"),c));cloth_opened=true;
        S7_HOLD(units.Open(file(L"units"),RemasterUnits::Look(RemasterUnits::Full)));units_opened=true;
        RemasterFarGround::Settings f;f.level=RemasterFarGround::Full;S7_HOLD(farground.Open(file(L"farground"),file(L"land"),f));farground_opened=true;}
    for(int n=0;n<2;++n){S7_HOLD(SUCCEEDED(device->CreateTexture(8,8,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&g.pictures[n],nullptr)));D3DLOCKED_RECT r{};S7_HOLD(SUCCEEDED(g.pictures[n]->LockRect(0,&r,nullptr,0)));
        for(DWORD y=0;y<8;++y)for(DWORD x=0;x<8;++x)reinterpret_cast<DWORD*>(static_cast<char*>(r.pBits)+y*r.Pitch)[x]=0xff000000|(n?(x*31<<16|y*31<<8|0x60):(y*31<<16|0x90<<8|x*31));S7_HOLD(SUCCEEDED(g.pictures[n]->UnlockRect(0)));}
    {S7_HOLD(SUCCEEDED(device->CreateVertexBuffer(16*sizeof(Stage::Vertex),0,Stage::Format,D3DPOOL_MANAGED,&g.quads,nullptr)));Stage::Vertex* v=nullptr;S7_HOLD(SUCCEEDED(g.quads->Lock(0,0,reinterpret_cast<void**>(&v),0)));
        for(int q=0;q<4;++q)for(int c=0;c<4;++c){const float u=static_cast<float>(c&1),w=static_cast<float>(c>>1);*v++={(q&1?0.f:-1.f)+u,(q&2?0.f:-1.f)+w,.5f,u,w};}S7_HOLD(SUCCEEDED(g.quads->Unlock()));}
    const auto original_cache=draw_cache_enabled;draw_cache_enabled=true;InvalidateDrawState();
    const auto all=[&](bool on){roads_enabled=cloth_enabled=units_enabled=on?1u:0u;material_active=farground_active=on;Features::Command();};
    const auto frame=[&]{return SUCCEEDED(device->Present(nullptr,nullptr,nullptr,nullptr))&&SUCCEEDED(device->BeginScene());};
    const auto end=[&]{return SUCCEEDED(device->EndScene());};
    all(true);
    std::array<std::vector<DWORD>,5> wanted,plain;std::vector<DWORD> seen;
    // 1. Bound texture, constant, sampler and render state change between draws of held programs.
    for(int n=0;n<5;++n){
        S7_HOLD(frame()&&scene->Active());all(false);S7_HOLD(g.Clear()&&g.Four(n)&&g.Read(plain[n]));
        all(true);g.at_once=true;auto before=Features::reused;auto count=*g.draws[n];S7_HOLD(g.Clear()&&g.Four(n)&&g.Read(wanted[n]));S7_HOLD(Features::reused==before&&*g.draws[n]==count+4&&g.Same(n));
        S7_HOLD(wanted[n]!=plain[n]);
        g.at_once=false;before=Features::reused;count=*g.draws[n];S7_HOLD(g.Clear()&&g.Four(n));S7_HOLD(!g.Same(n));S7_HOLD(g.Read(seen)&&seen==wanted[n]);S7_HOLD(Features::reused==before+3&&*g.draws[n]==count+4);
        S7_HOLD(end());
    }
    // 2. One feature after another in one frame: samplers and constants that two of them share change hands.
    S7_HOLD(frame());for(int n:{0,1,4,1,4,2,3,0}){S7_HOLD(g.Clear()&&g.Four(n)&&g.Read(seen)&&seen==wanted[n]);}S7_HOLD(end());
    for(int n=0;n<5;++n){S7_HOLD(frame());
        // 3. The game asks for its program.
        {S7_HOLD(g.Hold(n));ComPtr<IDirect3DPixelShader9> now;S7_HOLD(SUCCEEDED(device->GetPixelShader(&now))&&now==g.game[n]&&g.Same(n));}
        // 4. State blocks: created, captured, recorded and applied while an exchange is held.
        {ComPtr<IDirect3DStateBlock9> block;S7_HOLD(g.Hold(n)&&SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL,&block)));S7_HOLD(SUCCEEDED(device->SetPixelShader(g.game[5].Get()))&&g.Same(5)&&SUCCEEDED(block->Apply())&&g.Same(n));
            S7_HOLD(g.Hold(n)&&SUCCEEDED(block->Capture()));S7_HOLD(SUCCEEDED(device->SetPixelShader(g.game[5].Get()))&&SUCCEEDED(block->Apply())&&g.Same(n));
            S7_HOLD(g.Hold(n)&&SUCCEEDED(block->Apply())&&g.Same(n));
            S7_HOLD(g.Clear()&&g.Four(n)&&g.Read(seen)&&seen==wanted[n]);
            ComPtr<IDirect3DStateBlock9> recorded;S7_HOLD(g.Hold(n)&&SUCCEEDED(device->BeginStateBlock()));S7_HOLD(SUCCEEDED(device->SetPixelShader(g.game[5].Get()))&&SUCCEEDED(device->EndStateBlock(&recorded))&&g.Same(n));
            S7_HOLD(g.Hold(n)&&SUCCEEDED(recorded->Apply())&&g.Same(5));}
        // 5. A draw from memory and a draw to another target get the game's program.
        {std::vector<DWORD> reference;const Stage::Vertex quad[]{{-1,-1,.5f,0,0},{1,-1,.5f,1,0},{-1,1,.5f,0,1},{1,1,.5f,1,1}};
            all(false);S7_HOLD(g.Clear()&&g.Bind(n)&&SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof quad[0]))&&g.Read(reference));all(true);
            S7_HOLD(g.Clear()&&g.Hold(n)&&SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof quad[0]))&&g.Same(n)&&g.Read(seen)&&seen==reference);
            ComPtr<IDirect3DSurface9> main,other;S7_HOLD(SUCCEEDED(device->GetRenderTarget(0,&main))&&SUCCEEDED(device->CreateRenderTarget(8,8,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&other,nullptr)));
            all(false);S7_HOLD(g.Bind(n)&&SUCCEEDED(device->SetRenderTarget(0,other.Get()))&&g.Clear()&&g.Draw(0)&&g.Read(reference)&&SUCCEEDED(device->SetRenderTarget(0,main.Get())));all(true);
            S7_HOLD(g.Clear()&&g.Hold(n)&&SUCCEEDED(device->SetRenderTarget(0,other.Get()))&&g.Clear()&&g.Draw(0)&&g.Same(n)&&g.Read(seen)&&seen==reference&&SUCCEEDED(device->SetRenderTarget(0,main.Get())));
            S7_HOLD(g.Draw(0)&&!g.Same(n));}
        // 6. The switch goes off, then the exchange of the next draw is the first one again.
        {S7_HOLD(g.Hold(n));all(false);S7_HOLD(g.Same(n)&&g.Draw(1)&&g.Same(n));all(true);S7_HOLD(g.Clear()&&g.Four(n)&&g.Read(seen)&&seen==wanted[n]);}
        // 7. The interface begins right after a held draw: its draw and what follows are the game's own.
        {const float projection[]{2.f/output_width,0,0,0,0,-2.f/output_height,0,0,0,0,1,0,0,0,0,1};const float point[]{3,3,0};
            S7_HOLD(g.Hold(n)&&SUCCEEDED(device->SetVertexShader(ui_vertex))&&g.Same(n)&&SUCCEEDED(device->SetPixelShader(ui_pixel))&&SUCCEEDED(device->SetVertexShaderConstantF(64,projection,4))&&SUCCEEDED(device->SetFVF(D3DFVF_XYZ)));
            S7_HOLD(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_POINTLIST,1,point,sizeof point))&&scene->Ui());const auto count=*g.draws[n];
            S7_HOLD(g.Bind(n)&&g.Draw(0)&&g.Same(n)&&*g.draws[n]==count);}
        // 8. Present ends the hold; the next frame starts with the game's program and the same picture.
        S7_HOLD(end()&&frame()&&g.Hold(n)&&end()&&SUCCEEDED(device->Present(nullptr,nullptr,nullptr,nullptr))&&g.Same(n));
        S7_HOLD(SUCCEEDED(device->BeginScene())&&g.Clear()&&g.Four(n)&&g.Read(seen)&&seen==wanted[n]);
        // 9. Reset while an exchange is held: nothing of it is left, and the picture is the same afterwards.
        S7_HOLD(g.Hold(n)&&end());const HRESULT reset=device->Reset(&pp);if(FAILED(reset))std::fprintf(stderr,"feature hold: reset %08lx failure %lu\n",reset,failure);S7_HOLD(SUCCEEDED(reset)&&!Features::held);
        S7_HOLD(frame()&&g.Clear()&&g.Four(n)&&g.Read(seen)&&seen==wanted[n]&&end());
    }
    // 10. Draws that keep a part of their pixels: held as well, with the range changing from draw to draw.
    {const auto parts=[&](int feature,std::initializer_list<DWORD> ranges){if(!g.Bind(feature))return false;int n=0;for(const DWORD range:ranges){dissolve_block.draw=range;if(!g.Draw(n++&3))return false;}dissolve_block.draw=0;return true;};
        const DWORD low=20<<8,high=20|64<<8;dissolve_active=true;
        for(int n=0;n<6;++n){std::vector<DWORD> reference;S7_HOLD(frame());
            g.at_once=true;S7_HOLD(g.Clear()&&parts(n,{low,low,high,0,high,0,low,0})&&g.Read(reference)&&g.Same(n));
            g.at_once=false;S7_HOLD(g.Clear()&&parts(n,{low,low,high,0,high,0,low,0})&&g.Read(seen)&&seen==reference);
            S7_HOLD(g.Clear()&&g.Four(n)&&g.Read(seen));if(n<5)S7_HOLD(seen==wanted[n]&&seen!=reference);
            // Behind a depth pass (test EQUAL) nothing is thinned and the exchange stays.
            if(n<5){S7_HOLD(g.Hold(n));const auto again=Features::reused,thinned=dissolve.counters.draws;S7_HOLD(SUCCEEDED(device->SetRenderState(D3DRS_ZFUNC,D3DCMP_EQUAL))&&SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,TRUE)));
                dissolve_block.draw=low;S7_HOLD(g.Draw(1)&&Features::reused==again+1&&dissolve.counters.draws==thinned);dissolve_block.draw=0;
                S7_HOLD(SUCCEEDED(device->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL))&&SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE)));}
            // The game asks, sets another program, applies a block: the thinned program is gone each time.
            dissolve_block.draw=low;S7_HOLD(g.Bind(n)&&g.Draw(0));{ComPtr<IDirect3DPixelShader9> now;S7_HOLD(SUCCEEDED(device->GetPixelShader(&now))&&now==g.game[n]&&g.Same(n)&&!DissolveFeature::range);}
            S7_HOLD(g.Draw(0)&&SUCCEEDED(device->SetPixelShader(g.game[5].Get()))&&g.Same(5)&&!DissolveFeature::range);
            {ComPtr<IDirect3DStateBlock9> block;S7_HOLD(g.Bind(n)&&g.Draw(0)&&SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL,&block))&&g.Same(n)&&g.Draw(0)&&SUCCEEDED(block->Apply())&&g.Same(n));}
            // Another target (depth pass, shadow map): the thinned program stays between draws, a whole draw ends it.
            {ComPtr<IDirect3DSurface9> main,other;S7_HOLD(SUCCEEDED(device->GetRenderTarget(0,&main))&&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&other,nullptr))&&SUCCEEDED(device->SetRenderTarget(0,other.Get())));
                g.at_once=true;S7_HOLD(g.Clear()&&parts(n,{low,low,high,0,high,0,low,0})&&g.Read(reference)&&g.Same(n));
                g.at_once=false;S7_HOLD(g.Clear()&&parts(n,{low,low,high,0,high,0,low,0})&&g.Same(n)&&g.Read(seen)&&seen==reference);
                dissolve_block.draw=low;S7_HOLD(g.Bind(n)&&g.Draw(0)&&!g.Same(n)&&DissolveFeature::range==low);dissolve_block.draw=high;S7_HOLD(g.Draw(1)&&DissolveFeature::range==high);
                S7_HOLD(SUCCEEDED(device->SetRenderTarget(0,main.Get()))&&g.Clear());dissolve_block.draw=0;S7_HOLD(g.Draw(0)&&!DissolveFeature::range);}
            dissolve_block.draw=low;S7_HOLD(g.Bind(n)&&g.Draw(0));dissolve_block.draw=0;S7_HOLD(end()&&SUCCEEDED(device->Present(nullptr,nullptr,nullptr,nullptr))&&g.Same(n)&&!DissolveFeature::range&&SUCCEEDED(device->BeginScene()));
            dissolve_block.draw=low;S7_HOLD(g.Bind(n)&&g.Draw(0));dissolve_block.draw=0;S7_HOLD(end());S7_HOLD(SUCCEEDED(device->Reset(&pp))&&!DissolveFeature::range&&!Features::held);}
        dissolve_active=false;S7_HOLD(!dissolve.counters.whole&&!dissolve.counters.failed);}
    S7_HOLD(!failure);
#ifndef S7_ON12_HOOK_COST_ONLY
    {const int line=Trace(g,frame,end);if(line)return line;}
#endif
    if(GetEnvironmentVariableW(L"S7_ON12_HOOK_COST",nullptr,0)){const int line=Cost(g,frame,end);if(line)return line;}
    // 11. Without the draw cache nothing is held.
    draw_cache_enabled=false;S7_HOLD(frame()&&g.Clear());const auto before=Features::reused;S7_HOLD(g.Four(0)&&g.Same(0)&&Features::reused==before&&g.Read(seen)&&seen==wanted[0]&&end());
    all(false);draw_cache_enabled=original_cache;S7_HOLD(SUCCEEDED(device->SetVertexShader(nullptr))&&SUCCEEDED(device->SetPixelShader(nullptr))&&SUCCEEDED(device->SetTexture(0,nullptr))&&SUCCEEDED(device->SetStreamSource(0,nullptr,0,0)));
    Features::Release(context->NativeDevice());materials.Close();roads.Close();cloth.Close();units.Close();farground.Close();material_opened=roads_opened=cloth_opened=units_opened=farground_opened=false;directory.clear();
    return 0;
}
}
}

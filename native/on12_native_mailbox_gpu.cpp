// Invisible ordered metadata marker; this probe never enables motion rendering.
#include "on12_native_mailbox.h"
#include "on12_native_mailbox_link.h"
#include "water_on12_identity.h"
#include <d3d9.h>
#include <d3d9on12.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <vector>
#include <cstdio>

using Microsoft::WRL::ComPtr;
namespace {
unsigned checks=0;bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"mailbox GPU check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
LRESULT CALLBACK Proc(HWND window,UINT message,WPARAM w,LPARAM l){return DefWindowProcW(window,message,w,l);}
bool Read(IDirect3DDevice9* device,std::vector<DWORD>& output){
    ComPtr<IDirect3DSurface9> target,copy;D3DSURFACE_DESC description{};
    if(FAILED(device->GetRenderTarget(0,&target))||FAILED(target->GetDesc(&description))
        ||FAILED(device->CreateOffscreenPlainSurface(64,64,description.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr))||FAILED(device->GetRenderTargetData(target.Get(),copy.Get())))return false;
    D3DLOCKED_RECT lock{};if(FAILED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)))return false;output.resize(64*64);
    for(UINT y=0;y<64;++y)std::memcpy(output.data()+y*64,static_cast<const unsigned char*>(lock.pBits)+y*lock.Pitch,64*4);
    return SUCCEEDED(copy->UnlockRect());
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2||wcslen(argv[1])!=64)return 1;std::string expected;
    for(UINT n=0;n<64;++n){const auto c=argv[1][n];if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')))return 1;expected+=static_cast<char>(c);}
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=Proc;wc.lpszClassName=L"WePlayMailboxFixture";REQUIRE(RegisterClassW(&wc));
    HWND window=CreateWindowW(wc.lpszClassName,L"On12 mailbox fixture",WS_OVERLAPPEDWINDOW,0,0,96,96,nullptr,nullptr,wc.hInstance,nullptr);REQUIRE(window);
    HMODULE module=LoadLibraryW(L"d3d9.dll");REQUIRE(module);using Create=IDirect3D9*(WINAPI*)(UINT);auto create=reinterpret_cast<Create>(GetProcAddress(module,"Direct3DCreate9"));REQUIRE(create);
    ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));REQUIRE(api);
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.hDeviceWindow=window;pp.BackBufferWidth=pp.BackBufferHeight=64;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> wrapped,device;REQUIRE(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&wrapped)));
    const auto runtime=GetModuleHandleW(L"d3d9on12.dll");REQUIRE(WaterOn12Identity::Module(runtime,expected.c_str())&&WaterOn12Identity::Module(GetModuleHandleW(L"dxwrapper.dll"),WaterOn12Identity::Wrapper));
    using Call=DWORD(WINAPI*)(void*);const auto registration=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxRegister"));
    const auto queue_metadata=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxQueue")),query=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxQuery"));
    const auto query_geometry=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxGeometry"));REQUIRE(registration&&queue_metadata&&query&&query_geometry);
    ComPtr<IDirect3DDevice9On12> bridge;ComPtr<ID3D12Device> native;REQUIRE(SUCCEEDED(wrapped.As(&bridge))&&SUCCEEDED(bridge.As(&device))&&SUCCEEDED(bridge->GetD3D12Device(IID_PPV_ARGS(&native))));
    ComPtr<ID3D12CommandQueue> queue;D3D12_COMMAND_QUEUE_DESC qd{};qd.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;REQUIRE(SUCCEEDED(native->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue))));
    ComPtr<IDirect3DSurface9> mailbox;REQUIRE(SUCCEEDED(device->CreateRenderTarget(1,1,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&mailbox,nullptr)));
    ComPtr<ID3D12Resource> resource;REQUIRE(SUCCEEDED(bridge->UnwrapUnderlyingResource(mailbox.Get(),queue.Get(),IID_PPV_ARGS(&resource)))&&SUCCEEDED(bridge->ReturnUnderlyingResource(mailbox.Get(),0,nullptr,nullptr)));
    On12NativeMailbox::Registration config;config.device12=reinterpret_cast<std::uintptr_t>(native.Get());config.resource12=reinterpret_cast<std::uintptr_t>(resource.Get());config.cookie=0x53774d424f583031ull;
    REQUIRE(registration(&config)==On12NativeMailbox::Accepted);
    On12NativeMailbox::Query stats;stats.device12=config.device12;stats.resource12=config.resource12;stats.cookie=config.cookie;
    REQUIRE(query(&stats)==1&&stats.queued==0&&stats.consumed==0&&!stats.rendering_enabled);
    D3DMATRIX identity{};identity._11=identity._22=identity._33=identity._44=1;
    REQUIRE(SUCCEEDED(device->SetTransform(D3DTS_WORLD,&identity))&&SUCCEEDED(device->SetTransform(D3DTS_VIEW,&identity))&&SUCCEEDED(device->SetTransform(D3DTS_PROJECTION,&identity)));
    REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_LIGHTING,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE))&&SUCCEEDED(device->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE)));
    struct Vertex {float x,y,z;DWORD color;};const Vertex vertices[]{{-.75f,-.65f,.5f,0xff4488cc},{.7f,-.55f,.5f,0xff4488cc},{.05f,.75f,.5f,0xff4488cc}};
    auto draw=[&](const On12NativeMailbox::Message* marker){
        if(FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0xff010203,1,0))||FAILED(device->BeginScene()))return false;
        HRESULT marked=S_OK;if(marker){RECT rectangle{0,0,1,1};marked=device->ColorFill(mailbox.Get(),&rectangle,marker->token);}
        const auto rendered=device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,1,vertices,sizeof(Vertex));const auto ended=device->EndScene();return SUCCEEDED(marked)&&SUCCEEDED(rendered)&&SUCCEEDED(ended);
    };
    std::vector<DWORD> baseline,actual;REQUIRE(draw(nullptr)&&Read(device.Get(),baseline));
    UINT covered=0;for(const auto pixel:baseline)if(pixel!=0xff010203)++covered;REQUIRE(covered>200);
    for(UINT n=0;n<4;++n){
        On12NativeMailbox::Message message;message.device12=config.device12;message.resource12=config.resource12;message.cookie=config.cookie;message.sequence=n+1;message.frame=100+n;message.object=1000+n;
        REQUIRE(queue_metadata(&message)==On12NativeMailbox::Accepted&&message.token);
        REQUIRE(query(&stats)==1&&stats.consumed==n); // Queueing alone cannot consume or render.
        REQUIRE(draw(&message)&&Read(device.Get(),actual)&&actual==baseline);
        REQUIRE(query(&stats)==1&&stats.queued==n+1&&stats.received==n+1&&stats.consumed==n+1&&stats.last_sequence==n+1&&stats.last_frame==100+n&&stats.last_object==1000+n&&!stats.rendering_enabled);
    }
    On12NativeMailbox::GeometryQuery geometry;geometry.device12=config.device12;geometry.resource12=config.resource12;geometry.cookie=config.cookie;
    const auto up_query=query_geometry(&geometry);
    std::fprintf(stderr,"UP native geometry: query=%lu sequence=%llu streams=%lu unsupported=%lu vb=(%llu,%llu,%llu,%lu)\n",up_query,geometry.sequence,geometry.geometry.streams,geometry.geometry.unsupported,
        geometry.geometry.vertices[0].lifetime,geometry.geometry.vertices[0].version,geometry.geometry.vertices[0].bytes,geometry.geometry.vertices[0].unsupported);
    REQUIRE(up_query==1&&geometry.sequence==4); // Native UP upload representation is runtime-dependent; the API name is no proof.
    ComPtr<IDirect3DVertexBuffer9> vb;ComPtr<IDirect3DIndexBuffer9> ib;
    REQUIRE(SUCCEEDED(device->CreateVertexBuffer(sizeof(vertices),0,D3DFVF_XYZ|D3DFVF_DIFFUSE,D3DPOOL_DEFAULT,&vb,nullptr))
        &&SUCCEEDED(device->CreateIndexBuffer(6,0,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&ib,nullptr)));
    auto fill_vertex=[&](IDirect3DVertexBuffer9* buffer,DWORD flags){void* data=nullptr;if(FAILED(buffer->Lock(0,sizeof(vertices),&data,flags)))return false;
        std::memcpy(data,vertices,sizeof(vertices));return SUCCEEDED(buffer->Unlock());};
    auto fill_index=[&]{void* data=nullptr;if(FAILED(ib->Lock(0,6,&data,0)))return false;const WORD indices[]{0,1,2};std::memcpy(data,indices,sizeof(indices));return SUCCEEDED(ib->Unlock());};
    REQUIRE(fill_vertex(vb.Get(),0)&&fill_index()&&SUCCEEDED(device->SetStreamSource(0,vb.Get(),0,sizeof(Vertex)))&&SUCCEEDED(device->SetIndices(ib.Get())));
    UINT draw_sequence=4;
    auto draw_buffer=[&]{
        On12NativeMailbox::Message message;message.device12=config.device12;message.resource12=config.resource12;message.cookie=config.cookie;
        message.sequence=++draw_sequence;message.frame=200+draw_sequence;message.object=2000+draw_sequence;
        if(queue_metadata(&message)!=On12NativeMailbox::Accepted||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0xff010203,1,0))||FAILED(device->BeginScene()))return false;
        RECT rectangle{0,0,1,1};const auto marker=device->ColorFill(mailbox.Get(),&rectangle,message.token);
        const auto rendered=device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1);const auto ended=device->EndScene();geometry.sequence=0;
        return SUCCEEDED(marker)&&SUCCEEDED(rendered)&&SUCCEEDED(ended)&&Read(device.Get(),actual)&&actual==baseline&&query_geometry(&geometry)==1&&geometry.sequence==draw_sequence;
    };
    const bool buffer_draw=draw_buffer();std::fprintf(stderr,"VB native geometry: draw=%d streams=%lu unsupported=%lu vb=(%llu,%llu,%llu,%lu) ib=(%llu,%llu,%llu,%lu)\n",buffer_draw?1:0,geometry.geometry.streams,geometry.geometry.unsupported,
        geometry.geometry.vertices[0].lifetime,geometry.geometry.vertices[0].version,geometry.geometry.vertices[0].bytes,geometry.geometry.vertices[0].unsupported,
        geometry.geometry.index.lifetime,geometry.geometry.index.version,geometry.geometry.index.bytes,geometry.geometry.index.unsupported);
    REQUIRE(buffer_draw&&!geometry.geometry.unsupported&&geometry.geometry.streams==1);
    REQUIRE(geometry.geometry.draw.vertices==3&&geometry.geometry.draw.indices==3&&geometry.geometry.draw.primitive==D3DPT_TRIANGLELIST&&geometry.geometry.draw.instances==1);
    const auto original_geometry=geometry.geometry;
    REQUIRE(original_geometry.vertices[0].lifetime&&original_geometry.vertices[0].version&&original_geometry.vertices[0].bytes==sizeof(vertices)
        &&original_geometry.vertices[0].stride==sizeof(Vertex)&&original_geometry.index.lifetime&&original_geometry.index.version&&original_geometry.index.bytes==6&&original_geometry.index.stride==2);
    REQUIRE(draw_buffer()&&geometry.geometry.vertices[0].version==original_geometry.vertices[0].version&&geometry.geometry.index.version==original_geometry.index.version);
    REQUIRE(fill_vertex(vb.Get(),0)&&draw_buffer()&&geometry.geometry.vertices[0].lifetime==original_geometry.vertices[0].lifetime
        &&geometry.geometry.vertices[0].version>original_geometry.vertices[0].version&&geometry.geometry.index.version==original_geometry.index.version);
    REQUIRE(fill_index()&&draw_buffer()&&geometry.geometry.index.version>original_geometry.index.version);
    ComPtr<IDirect3DVertexBuffer9> replacement;REQUIRE(SUCCEEDED(device->CreateVertexBuffer(sizeof(vertices),D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY,D3DFVF_XYZ|D3DFVF_DIFFUSE,D3DPOOL_DEFAULT,&replacement,nullptr))
        &&fill_vertex(replacement.Get(),D3DLOCK_DISCARD)&&SUCCEEDED(device->SetStreamSource(0,replacement.Get(),0,sizeof(Vertex)))&&draw_buffer());
    const auto dynamic_geometry=geometry.geometry;
    REQUIRE(!dynamic_geometry.unsupported&&dynamic_geometry.vertices[0].lifetime!=original_geometry.vertices[0].lifetime);
    REQUIRE(fill_vertex(replacement.Get(),D3DLOCK_DISCARD)&&draw_buffer()&&geometry.geometry.vertices[0].lifetime==dynamic_geometry.vertices[0].lifetime
        &&geometry.geometry.vertices[0].version>dynamic_geometry.vertices[0].version);
    // Resolve the current input signature after the pipeline/declaration change.
    // Slot 3 remains bound in all three draws, but only the middle draw reads it.
    const char shader_source[]="struct O{float4 p:POSITION;float4 c:COLOR0;};O VS(float3 p:POSITION,float4 c:COLOR0){O o;o.p=float4(p,1);o.c=c;return o;}float4 PS(O i):COLOR0{return i.c;}";
    ComPtr<ID3DBlob> vertex_code,pixel_code,errors;ComPtr<IDirect3DVertexShader9> shader;ComPtr<IDirect3DPixelShader9> pixel;
    REQUIRE(SUCCEEDED(D3DCompile(shader_source,sizeof(shader_source)-1,nullptr,nullptr,nullptr,"VS","vs_3_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&vertex_code,&errors))
        &&SUCCEEDED(D3DCompile(shader_source,sizeof(shader_source)-1,nullptr,nullptr,nullptr,"PS","ps_3_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&pixel_code,&errors))
        &&SUCCEEDED(device->CreateVertexShader(static_cast<const DWORD*>(vertex_code->GetBufferPointer()),&shader))
        &&SUCCEEDED(device->CreatePixelShader(static_cast<const DWORD*>(pixel_code->GetBufferPointer()),&pixel)));
    const D3DVERTEXELEMENT9 stream0[]{{0,0,D3DDECLTYPE_FLOAT3,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},{0,12,D3DDECLTYPE_D3DCOLOR,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
    const D3DVERTEXELEMENT9 stream3[]{{0,0,D3DDECLTYPE_FLOAT3,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},{3,12,D3DDECLTYPE_D3DCOLOR,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> layout0,layout3;
    REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(stream0,&layout0))&&SUCCEEDED(device->CreateVertexDeclaration(stream3,&layout3))
        &&SUCCEEDED(device->SetVertexShader(shader.Get()))&&SUCCEEDED(device->SetPixelShader(pixel.Get()))&&SUCCEEDED(device->SetStreamSource(3,vb.Get(),0,sizeof(Vertex))));
    REQUIRE(SUCCEEDED(device->SetVertexDeclaration(layout0.Get()))&&draw_buffer()&&geometry.geometry.used_mask==1&&!geometry.geometry.unsupported);
    const auto layout0_id=geometry.geometry.layout;REQUIRE(layout0_id);
    REQUIRE(SUCCEEDED(device->SetVertexDeclaration(layout3.Get()))&&draw_buffer()&&geometry.geometry.used_mask==9&&!geometry.geometry.unsupported&&geometry.geometry.layout!=layout0_id);
    REQUIRE(SUCCEEDED(device->SetVertexDeclaration(layout0.Get()))&&draw_buffer()&&geometry.geometry.used_mask==1&&!geometry.geometry.unsupported&&geometry.geometry.layout==layout0_id);
    REQUIRE(SUCCEEDED(device->SetVertexShader(nullptr))&&SUCCEEDED(device->SetPixelShader(nullptr))&&SUCCEEDED(device->SetStreamSource(3,nullptr,0,0))&&SUCCEEDED(device->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE)));
    shader.Reset();pixel.Reset();layout0.Reset();layout3.Reset();
    REQUIRE(SUCCEEDED(device->SetStreamSource(0,nullptr,0,0))&&SUCCEEDED(device->SetIndices(nullptr)));replacement.Reset();vb.Reset();ib.Reset();
    config.flags=1;REQUIRE(registration(&config)==On12NativeMailbox::Accepted&&query(&stats)==0);
    On12Graphics::NativeMailboxLink link;REQUIRE(SUCCEEDED(link.Initialize(device.Get(),runtime))&&link.Ready());
    REQUIRE(SUCCEEDED(link.Mark(500))&&draw(nullptr)&&Read(device.Get(),actual)&&actual==baseline);
    REQUIRE(SUCCEEDED(link.Snapshot())&&link.Last().queued==1&&link.Last().received==1&&link.Last().consumed==1&&link.Last().last_frame==500);
    REQUIRE(SUCCEEDED(link.Shutdown())&&!link.Ready()&&link.Last().consumed==1);
    std::printf("{\"passed\":true,\"checks\":%u,\"synthetic_only\":true,\"ordered_driver_metadata\":true,\"colorfill_inside_scene\":true,\"current_image_unchanged\":true,\"buffer_versions_verified\":true,\"dynamic_discard_verified\":true,\"current_shader_streams_verified\":true,\"producer_thread\":%lu,\"consumer_thread\":%lu,\"rendering_enabled\":false}\n",checks,static_cast<unsigned long>(stats.producer),static_cast<unsigned long>(stats.consumer));
    resource.Reset();mailbox.Reset();queue.Reset();native.Reset();device.Reset();bridge.Reset();wrapped.Reset();api.Reset();DestroyWindow(window);return 0;
}

// Authored geometry only: current bytecode plus previous bones/wind/world data.
#include "water_on12_identity.h"
#include "on12_pose_history.h"
#include "on12_motion_assets.h"
#include "on12_motion_binding.h"
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
#include "on12_native_motion_client.h"
#endif
#include <d3d9.h>
#include <d3d9on12.h>
#include <wrl/client.h>
#include <array>
#include <vector>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <d3dcompiler.h>
#include <limits>

using Microsoft::WRL::ComPtr;
namespace {
unsigned checks=0;
bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"motion GPU check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
LRESULT CALLBACK Proc(HWND window,UINT message,WPARAM w,LPARAM l){return DefWindowProcW(window,message,w,l);}
std::vector<DWORD> Program(const wchar_t* name){FILE* file=nullptr;if(_wfopen_s(&file,name,L"rb")||!file)return{};
    std::fseek(file,0,SEEK_END);const long size=std::ftell(file);std::rewind(file);std::vector<DWORD> code;
    if(size>=16&&size<=65536&&size%4==0){code.resize(static_cast<size_t>(size)/4);if(std::fread(code.data(),1,size,file)!=static_cast<size_t>(size))code.clear();}
    std::fclose(file);return code;
}
template<class T> bool Read(IDirect3DDevice9* device,IDirect3DSurface9* surface,D3DFORMAT format,std::vector<T>& output){
    ComPtr<IDirect3DSurface9> copy;if(FAILED(device->CreateOffscreenPlainSurface(64,64,format,D3DPOOL_SYSTEMMEM,&copy,nullptr))||FAILED(device->GetRenderTargetData(surface,copy.Get())))return false;
    D3DLOCKED_RECT lock{};if(FAILED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)))return false;output.resize(64*64);
    for(UINT y=0;y<64;++y)std::memcpy(output.data()+y*64,static_cast<const unsigned char*>(lock.pBits)+y*lock.Pitch,64*sizeof(T));return SUCCEEDED(copy->UnlockRect());
}
using V4=std::array<float,4>;using Bank=std::array<V4,256>;
void Identity(Bank& bank,UINT start){for(UINT col=0;col<4;++col){bank[start+col]={};bank[start+col][col]=1;}}
void Bones(Bank& bank,float shift,float angle){
    for(UINT bone=0;bone<2;++bone){const float a=bone?angle:0;const float c=std::cos(a),s=std::sin(a);
        bank[80+bone*3]={c,-s,0,shift*(bone?1:-1)};bank[81+bone*3]={s,c,0,shift*0.3f};bank[82+bone*3]={0,0,1,0};}
}
struct Vertex{float x,y,z,w,bone;};
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2||wcslen(argv[1])!=64)return 1;std::string expected;
    for(UINT i=0;i<64;++i){const auto c=argv[1][i];if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')))return 1;expected+=static_cast<char>(c);}
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=Proc;wc.lpszClassName=L"WePlayMotionFixture";REQUIRE(RegisterClassW(&wc));
    HWND window=CreateWindowW(wc.lpszClassName,L"On12 motion fixture",WS_OVERLAPPEDWINDOW,0,0,96,96,nullptr,nullptr,wc.hInstance,nullptr);REQUIRE(window);
    HMODULE module=LoadLibraryW(L"d3d9.dll");REQUIRE(module);using Create=IDirect3D9*(WINAPI*)(UINT);const auto create=reinterpret_cast<Create>(GetProcAddress(module,"Direct3DCreate9"));REQUIRE(create);
    ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));REQUIRE(api);
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.hDeviceWindow=window;pp.BackBufferWidth=pp.BackBufferHeight=64;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> wrapped,device;REQUIRE(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&wrapped)));
    REQUIRE(WaterOn12Identity::Module(GetModuleHandleW(L"dxwrapper.dll"),WaterOn12Identity::Wrapper)&&WaterOn12Identity::Module(GetModuleHandleW(L"d3d9on12.dll"),expected.c_str()));
    ComPtr<IDirect3DDevice9On12> bridge;REQUIRE(SUCCEEDED(wrapped.As(&bridge))&&SUCCEEDED(bridge.As(&device)));
    const auto original_vertex=Program(L"current.vs.bin"),original_pixel=Program(L"color.ps.bin"),asset_bytes=Program(L"motion-assets.bin");
    std::string vertex_key,pixel_key;On12Graphics::MotionShaderAssets assets;
    REQUIRE(!original_vertex.empty()&&!original_pixel.empty()&&!asset_bytes.empty()
        &&WaterOn12Identity::Hash(original_vertex.data(),static_cast<ULONG>(original_vertex.size()*4),vertex_key)
        &&WaterOn12Identity::Hash(original_pixel.data(),static_cast<ULONG>(original_pixel.size()*4),pixel_key)
        &&assets.Load(asset_bytes.data(),asset_bytes.size()*4));
    const auto* motion_asset=assets.Find(vertex_key,pixel_key);REQUIRE(motion_asset);
    std::array<ComPtr<IDirect3DVertexShader9>,3> vertex;
    const wchar_t* files[]{L"current.vs.bin",L"combined.vs.bin",L"reference.vs.bin"};
    for(UINT i=0;i<3;++i){if(i==1)continue;const auto code=Program(files[i]);REQUIRE(!code.empty()&&SUCCEEDED(device->CreateVertexShader(code.data(),&vertex[i])));}
    std::array<ComPtr<IDirect3DPixelShader9>,4> pixel;
    const wchar_t* pixel_files[]{L"color.ps.bin",L"previous.ps.bin",L"combined.ps.bin",L"motion-reference.ps.bin"};
    for(UINT i=0;i<4;++i){if(i==2)continue;const auto code=Program(pixel_files[i]);REQUIRE(!code.empty()&&SUCCEEDED(device->CreatePixelShader(code.data(),&pixel[i])));}
    On12Graphics::MotionShaderBindings bindings;const On12Graphics::MotionShaderBinding* binding=nullptr;
    REQUIRE(SUCCEEDED(bindings.Initialize(device.Get(),asset_bytes.data(),asset_bytes.size()*4)));
    REQUIRE(bindings.Resolve(vertex[0].Get(),pixel[0].Get(),binding)==S_OK&&binding);
    vertex[1]=binding->vertex;pixel[2]=binding->pixel;const auto* first_binding=binding;
    REQUIRE(bindings.Resolve(vertex[0].Get(),pixel[0].Get(),binding)==S_OK&&binding==first_binding&&bindings.Stats().created_pairs==1&&bindings.Stats().hits==1);
    REQUIRE(binding->target==motion_asset->target&&binding->raster==motion_asset->raster&&binding->confidence==motion_asset->confidence&&binding->previous_sampler==3);
    std::array<DWORD,3> motion_layout{};FILE* layout_file=nullptr;REQUIRE(!_wfopen_s(&layout_file,L"motion-layout.bin",L"rb")&&layout_file);
    const auto layout_bytes=std::fread(motion_layout.data(),1,sizeof(motion_layout),layout_file);const auto layout_end=std::fgetc(layout_file);std::fclose(layout_file);
    REQUIRE(layout_bytes==sizeof(motion_layout)&&layout_end==EOF&&motion_layout[0]==1&&motion_layout[1]<224&&motion_layout[2]<224);
    REQUIRE(motion_layout[0]==motion_asset->target&&motion_layout[1]==motion_asset->raster&&motion_layout[2]==motion_asset->confidence&&motion_asset->previous_sampler==3);
#ifdef S7_NATIVE_DRIVER_MOTION_DEPTH_TARGET
    constexpr D3DFORMAT color_format=D3DFMT_R32F;
#else
    constexpr D3DFORMAT color_format=D3DFMT_A8R8G8B8;
#endif
    ComPtr<IDirect3DSurface9> color,positions,motion_target;REQUIRE(SUCCEEDED(device->CreateRenderTarget(64,64,color_format,D3DMULTISAMPLE_NONE,0,FALSE,&color,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A32B32G32R32F,D3DMULTISAMPLE_NONE,0,FALSE,&positions,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A32B32G32R32F,D3DMULTISAMPLE_NONE,0,FALSE,&motion_target,nullptr)));
    ComPtr<IDirect3DTexture9> previous;
    REQUIRE(SUCCEEDED(device->CreateTexture(288,1,1,D3DUSAGE_DYNAMIC,D3DFMT_A32B32G32R32F,D3DPOOL_DEFAULT,&previous,nullptr)));
    REQUIRE(SUCCEEDED(device->SetTexture(D3DVERTEXTEXTURESAMPLER3,previous.Get())));
    for(auto state:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER})REQUIRE(SUCCEEDED(device->SetSamplerState(D3DVERTEXTEXTURESAMPLER3,state,D3DTEXF_POINT)));
    REQUIRE(SUCCEEDED(device->SetSamplerState(D3DVERTEXTEXTURESAMPLER3,D3DSAMP_MIPFILTER,D3DTEXF_NONE)));
    for(auto state:{D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV})REQUIRE(SUCCEEDED(device->SetSamplerState(D3DVERTEXTEXTURESAMPLER3,state,D3DTADDRESS_CLAMP)));
    const D3DVERTEXELEMENT9 declaration[]{{0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},{0,16,D3DDECLTYPE_FLOAT1,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> layout;REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(declaration,&layout))&&SUCCEEDED(device->SetVertexDeclaration(layout.Get())));
    REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE))&&SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE)));
    const Vertex triangles[]{{-.75f,-.65f,1.2f,1,0},{.7f,-.55f,1.4f,1,1},{.05f,.75f,1.1f,1,1}};
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
    ComPtr<IDirect3DVertexBuffer9> native_vertices;void* native_vertex_data=nullptr;
    REQUIRE(SUCCEEDED(device->CreateVertexBuffer(sizeof(triangles),0,0,D3DPOOL_DEFAULT,&native_vertices,nullptr))
        &&SUCCEEDED(native_vertices->Lock(0,sizeof(triangles),&native_vertex_data,0)));
    std::memcpy(native_vertex_data,triangles,sizeof(triangles));REQUIRE(SUCCEEDED(native_vertices->Unlock())&&SUCCEEDED(device->SetStreamSource(0,native_vertices.Get(),0,sizeof(Vertex))));
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
    ComPtr<IDirect3DIndexBuffer9> native_indices;void* native_index_data=nullptr;const WORD native_index_values[]{0,1,2};
    REQUIRE(SUCCEEDED(device->CreateIndexBuffer(sizeof(native_index_values),0,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&native_indices,nullptr))
        &&SUCCEEDED(native_indices->Lock(0,sizeof(native_index_values),&native_index_data,0)));
    std::memcpy(native_index_data,native_index_values,sizeof(native_index_values));REQUIRE(SUCCEEDED(native_indices->Unlock())&&SUCCEEDED(device->SetIndices(native_indices.Get())));
#endif
    On12Graphics::NativeMotionClient native_motion;On12NativeMailbox::Geometry native_geometry;On12Graphics::PackedShaderPose native_previous{};
    const auto native_asset_bytes=Program(L"motion-native-assets.bin");REQUIRE(!native_asset_bytes.empty());
    REQUIRE(SUCCEEDED(native_motion.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),native_asset_bytes.data(),native_asset_bytes.size()*4,motion_target.Get())));
    bool native_probe=false,native_geometry_ready=false,native_legacy_drawn=false,native_legacy_v2_drawn=false;float native_confidence=0;UINT native_frames=0;
#endif
    auto draw=[&](UINT vs,UINT ps,IDirect3DSurface9* target,bool mrt=false,int alpha=-1){
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
        if(mrt){vs=0;ps=0;if(!native_geometry_ready){if(FAILED(native_motion.Geometry(native_geometry)))return false;native_geometry_ready=true;}}
#endif
        if(FAILED(device->SetRenderState(D3DRS_ALPHATESTENABLE,alpha>=0?TRUE:FALSE))||FAILED(device->SetRenderState(D3DRS_ALPHAFUNC,alpha>=0?static_cast<DWORD>(alpha):D3DCMP_ALWAYS))||FAILED(device->SetRenderState(D3DRS_ALPHAREF,128))
            ||FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,target))
#ifndef S7_NATIVE_DRIVER_MOTION_GPU
            ||(mrt&&FAILED(device->SetRenderTarget(1,motion_target.Get())))
#endif
            ||FAILED(device->SetVertexShader(vertex[vs].Get()))||FAILED(device->SetPixelShader(pixel[ps].Get()))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
        HRESULT queued=S_OK;if(!native_probe&&vs==0&&ps==0){queued=native_motion.Probe(1);native_probe=true;}
        if(mrt){const DWORD legacy=native_confidence>0?(!native_legacy_drawn?1:!native_legacy_v2_drawn?2:0):0;
            queued=native_motion.Draw(++native_frames+1,1,native_geometry,native_previous,On12Graphics::AllPoseProofs,.25f,-.375f,native_confidence,legacy);
            if(SUCCEEDED(queued)&&legacy==1)native_legacy_drawn=true;if(SUCCEEDED(queued)&&legacy==2)native_legacy_v2_drawn=true;}
        const auto hr=SUCCEEDED(queued)?
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
            device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1)
#else
            device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1)
#endif
            :queued;
        const auto ended=device->EndScene();return SUCCEEDED(hr)&&SUCCEEDED(ended);
#else
        const auto hr=device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,1,triangles,sizeof(Vertex));const auto ended=device->EndScene();return SUCCEEDED(hr)&&SUCCEEDED(ended);
#endif
    };
    unsigned total_pixels=0,changed_previous=0,motion_pixels=0;float maximum_error=0,maximum_motion_error=0,maximum_static_motion=0;std::vector<V4> baseline;
    constexpr float jx=.25f,jy=-.375f;
    On12Graphics::PoseHistory poses(1);
    for(UINT test=0;test<6;++test){Bank current{};Identity(current,12);Identity(current,68);current[14][2]=.3f;current[71][0]=.05f;
        Bones(current,.02f,.04f);current[43]={.08f,0,0,0};current[63]={.4f,0,0,0};
        if(test==4){current[12][0]=1.1f;current[13][1]=1.2f;current[14]={0,0,.9f,1};current[15]={0,0,-.1f,0};}
        Bank before=current;
        if(test>=1){before[71][0]=-.15f;before[71][1]=.06f;}
        if(test>=2)Bones(before,-.07f,.18f);
        if(test>=3){before[43][0]=.14f;before[63][0]=1.15f;}
        if(test==4){before[12][0]=1.05f;before[15][0]=-.06f;}
        if(test==5)before[15][3]=-1;
        const auto logical_current=current;
        for(UINT c=0;c<4;++c){current[12+c][0]+=2*jx/64*current[12+c][3];current[12+c][1]-=2*jy/64*current[12+c][3];}
        REQUIRE(SUCCEEDED(device->SetVertexShaderConstantF(0,current[0].data(),256)));
        REQUIRE(SUCCEEDED(device->SetVertexShaderConstantF(232,before[12].data(),4))&&SUCCEEDED(device->SetVertexShaderConstantF(236,before[68].data(),4))
            &&SUCCEEDED(device->SetVertexShaderConstantF(240,before[80].data(),6))&&SUCCEEDED(device->SetVertexShaderConstantF(246,before[43].data(),1))&&SUCCEEDED(device->SetVertexShaderConstantF(247,before[63].data(),1)));
        On12Graphics::ShaderPose prior_pose,current_pose;std::memcpy(prior_pose.floats.data(),before.data(),sizeof(before));std::memcpy(current_pose.floats.data(),logical_current.data(),sizeof(logical_current));
        const On12Graphics::PoseKey pose_key{1,1,1,1};
        REQUIRE(poses.Begin(1,test+1)&&poses.Observe(pose_key,prior_pose,On12Graphics::AllPoseProofs).status==On12Graphics::PoseStatus::FirstSeen&&poses.Commit());
        REQUIRE(poses.Begin(2,test+1));const auto prior_result=poses.Observe(pose_key,current_pose,On12Graphics::AllPoseProofs);
        REQUIRE(prior_result.status==On12Graphics::PoseStatus::Previous&&prior_result.previous);
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
        native_previous=*prior_result.previous;
#endif
        D3DLOCKED_RECT lock{};
        REQUIRE(SUCCEEDED(previous->LockRect(0,&lock,nullptr,D3DLOCK_DISCARD)));std::memcpy(lock.pBits,prior_result.previous->data(),sizeof(*prior_result.previous));REQUIRE(SUCCEEDED(previous->UnlockRect(0)));
        std::vector<DWORD> original,combined;REQUIRE(draw(0,0,color.Get())&&Read(device.Get(),color.Get(),color_format,original));
        REQUIRE(draw(1,0,color.Get())&&Read(device.Get(),color.Get(),color_format,combined)&&combined==original);
        std::vector<V4> actual,reference;REQUIRE(draw(1,1,positions.Get())&&Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,actual));
        REQUIRE(draw(2,1,positions.Get())&&Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,reference));
        UINT covered=0;
        for(UINT i=0;i<64*64;++i){if(reference[i][3]>0)++covered;
            for(UINT c=0;c<4;++c){const float error=std::fabs(actual[i][c]-reference[i][c]);maximum_error=(std::max)(maximum_error,error);REQUIRE(std::isfinite(actual[i][c])&&error<.0002f);}
            if(test>0&&test<4&&reference[i][3]>0&&std::fabs(actual[i][0]-baseline[i][0])>.001f)++changed_previous;
        }if(test<5)REQUIRE(covered>200);total_pixels+=covered;if(test==0)baseline=actual;
        for(UINT mode=0;mode<3;++mode){const V4 raster{32,-32,jx,jy},confidence{mode==0?0.0f:mode==1?1.0f:.5f,0,0,0};
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
            native_confidence=confidence[0];
#endif
            REQUIRE(SUCCEEDED(device->SetPixelShaderConstantF(motion_layout[1],raster.data(),1))&&SUCCEEDED(device->SetPixelShaderConstantF(motion_layout[2],confidence.data(),1))
                &&SUCCEEDED(device->SetPixelShaderConstantF(200,raster.data(),1))&&SUCCEEDED(device->SetPixelShaderConstantF(201,confidence.data(),1)));
            for(int alpha=D3DCMP_NEVER;alpha<=D3DCMP_ALWAYS;++alpha){
            std::vector<DWORD> alpha_original,preserved;
            REQUIRE(draw(0,0,color.Get(),false,alpha)&&Read(device.Get(),color.Get(),color_format,alpha_original));
            REQUIRE(draw(1,2,color.Get(),true,alpha));
            REQUIRE(Read(device.Get(),color.Get(),color_format,preserved)&&preserved==alpha_original);
            std::vector<V4> measured,expected_motion;REQUIRE(Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,measured));
            REQUIRE(draw(2,3,positions.Get())&&Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,expected_motion));
            for(UINT i=0;i<64*64;++i){if(measured[i][3]>0)++motion_pixels;
                for(UINT c=0;c<4;++c){const float expected_value=alpha_original[i]==0?0:expected_motion[i][c];const float error=std::fabs(measured[i][c]-expected_value);maximum_motion_error=(std::max)(maximum_motion_error,error);
                    if(!std::isfinite(measured[i][c])||error>=.0002f){std::fprintf(stderr,"motion mismatch case=%u mode=%u alpha=%d pixel=%u channel=%u measured=%.9f expected=%.9f\n",test,mode,alpha,i,c,measured[i][c],expected_value);
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
                        On12NativeMotion::Statistics diagnostic;const auto queried=native_motion.Snapshot(diagnostic);std::fprintf(stderr,"native motion stats query=%08lx applied=%llu restored=%llu rejected=%llu failures=%llu result=%08lx owner=%lu\n",queried,diagnostic.applied,diagnostic.restored,diagnostic.rejected,diagnostic.failures,diagnostic.result,diagnostic.owner);
#endif
                    }
                    REQUIRE(std::isfinite(measured[i][c])&&error<.0002f);
                    if(mode==0||test==5||alpha_original[i]==0)REQUIRE(measured[i][c]==0);
                }
                if(test==0&&mode>0&&measured[i][3]>0){maximum_static_motion=(std::max)(maximum_static_motion,(std::max)(std::fabs(measured[i][0]),std::fabs(measured[i][1])));
                    if(maximum_static_motion>=.0002f)std::fprintf(stderr,"static motion pixel=(%u,%u) actual=(%.9f,%.9f) reference=(%.9f,%.9f) jitter=(%.9f,%.9f)\n",i%64,i/64,measured[i][0],measured[i][1],expected_motion[i][0],expected_motion[i][1],jx,jy);
                    REQUIRE(maximum_static_motion<.0002f);}
            }
            }
        }
        REQUIRE(poses.Commit());
    }
    REQUIRE(changed_previous>200&&motion_pixels>200);
#ifdef S7_NATIVE_DRIVER_MOTION_GPU
    // Re-upload identical bytes: identity stays, content version must change.
    // The old pose packet must be rejected even though the color image matches.
    std::vector<DWORD> current_before,current_after;REQUIRE(draw(0,0,color.Get())&&Read(device.Get(),color.Get(),color_format,current_before));
    REQUIRE(SUCCEEDED(native_vertices->Lock(0,sizeof(triangles),&native_vertex_data,0)));std::memcpy(native_vertex_data,triangles,sizeof(triangles));REQUIRE(SUCCEEDED(native_vertices->Unlock()));
    native_previous[15*4+3]=1;native_confidence=1;
    REQUIRE(draw(1,2,color.Get(),true)&&Read(device.Get(),color.Get(),color_format,current_after)&&current_before==current_after);
    std::vector<V4> rejected;REQUIRE(Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,rejected));for(const auto& sample:rejected)for(const auto value:sample)REQUIRE(value==0);
    UINT expected_rejected=1;
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
    REQUIRE(SUCCEEDED(native_motion.Geometry(native_geometry))&&SUCCEEDED(native_indices->Lock(0,sizeof(native_index_values),&native_index_data,0)));
    std::memcpy(native_index_data,native_index_values,sizeof(native_index_values));REQUIRE(SUCCEEDED(native_indices->Unlock()));
    REQUIRE(draw(1,2,color.Get(),true)&&Read(device.Get(),color.Get(),color_format,current_after)&&current_before==current_after);
    REQUIRE(Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,rejected));for(const auto& sample:rejected)for(const auto value:sample)REQUIRE(value==0);expected_rejected=2;
#endif
    On12NativeMotion::Statistics native_stats;REQUIRE(SUCCEEDED(native_motion.Snapshot(native_stats))&&native_stats.applied==144&&native_stats.restored==144&&native_stats.rejected==expected_rejected&&!native_stats.failures);
    REQUIRE(native_legacy_drawn&&native_legacy_v2_drawn);
    const auto pose_bank=[&](float translation,float bone,float wind){Bank bank{};Identity(bank,12);Identity(bank,68);bank[14][2]=.3f;bank[71][0]=translation;
        Bones(bank,bone,wind);bank[43]={.08f,0,0,0};bank[63]={wind,0,0,0};return bank;};
    const auto upload_bank=[&](const Bank& logical){auto physical=logical;for(UINT c=0;c<4;++c){physical[12+c][0]+=2*jx/64*physical[12+c][3];physical[12+c][1]-=2*jy/64*physical[12+c][3];}
        const std::array<int,64> ints{};const std::array<BOOL,16> bools{};return SUCCEEDED(device->SetVertexShaderConstantF(0,physical[0].data(),256))
            &&SUCCEEDED(device->SetVertexShaderConstantI(0,ints.data(),16))&&SUCCEEDED(device->SetVertexShaderConstantB(0,bools.data(),16));};
    UINT automatic_cleared_frame=0;
    IDirect3DPixelShader9* automatic_pixel=pixel[0].Get();
    const auto auto_draw=[&](UINT frame,UINT epoch,UINT object,const Bank& logical,const Bank& physical_source){
        On12Graphics::ShaderPose pose;std::memcpy(pose.floats.data(),logical.data(),sizeof(logical));
        if(!upload_bank(physical_source)||FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,color.Get()))
            ||FAILED(device->SetVertexShader(vertex[0].Get()))||FAILED(device->SetPixelShader(automatic_pixel))||FAILED(device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE)))return false;
        if(automatic_cleared_frame!=frame){if(FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0)))return false;automatic_cleared_frame=frame;}
        if(FAILED(device->BeginScene()))return false;
        const auto queued=native_motion.Current(frame,epoch,object,pose,12,jx,jy);
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
        const auto rendered=SUCCEEDED(queued)?device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1):queued;
#else
        const auto rendered=SUCCEEDED(queued)?device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1):queued;
#endif
        const auto ended=device->EndScene();return SUCCEEDED(rendered)&&SUCCEEDED(ended);
    };
    std::vector<V4> automatic_pixels;
    const auto finish_auto=[&](UINT frame,UINT epoch,bool valid){if(FAILED(native_motion.Finish(frame,epoch)))return false;
        On12NativeMotion::HistoryStatistics stats;const auto waited=native_motion.WaitHistory(stats);
        if(FAILED(waited)){std::fprintf(stderr,"auto completion failed frame=%u result=%08lx completed=%llu history_owner=%lu producer=%lu\n",frame,waited,stats.committed+stats.aborted,stats.owner,GetCurrentThreadId());
                On12NativeMotion::Statistics motion;if(SUCCEEDED(native_motion.Snapshot(motion)))std::fprintf(stderr,"motion owner=%lu result=%08lx frame=%llu failures=%llu\n",motion.owner,motion.result,motion.last_frame,motion.failures);
                On12NativeMailbox::Query delivery;if(SUCCEEDED(native_motion.Delivery(delivery)))std::fprintf(stderr,"delivery queued=%llu received=%llu consumed=%llu dropped=%llu producer=%lu receiver=%lu consumer=%lu\n",delivery.queued,delivery.received,delivery.consumed,delivery.dropped,delivery.producer,delivery.receiver,delivery.consumer);
                return false;}
        if(!Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,automatic_pixels))return false;
        if((stats.frame_valid!=0)!=valid||stats.ready_frame!=(valid?frame:0)){std::fprintf(stderr,"auto frame=%u valid=%lu ready=%llu first=%llu previous=%llu unsupported=%llu conflicts=%llu result=%08lx\n",frame,stats.frame_valid,stats.ready_frame,stats.first,stats.previous,stats.unsupported,stats.conflicts,stats.result);
            On12NativeMailbox::Query delivery;if(SUCCEEDED(native_motion.Delivery(delivery)))std::fprintf(stderr,"delivery queued=%llu received=%llu consumed=%llu dropped=%llu producer=%lu receiver=%lu consumer=%lu\n",delivery.queued,delivery.received,delivery.consumed,delivery.dropped,delivery.producer,delivery.receiver,delivery.consumer);
            return false;}return !valid||stats.fence_value!=0;};
    const auto zero_auto=[&]{for(const auto& sample:automatic_pixels)for(const auto value:sample)if(value!=0)return false;return true;};
    const auto reference_auto=[&](const Bank& before){
        const V4 raster{32,-32,jx,jy},confidence{1,0,0,0};
        if(FAILED(device->SetVertexShaderConstantF(232,before[12].data(),4))||FAILED(device->SetVertexShaderConstantF(236,before[68].data(),4))
            ||FAILED(device->SetVertexShaderConstantF(240,before[80].data(),6))||FAILED(device->SetVertexShaderConstantF(246,before[43].data(),1))||FAILED(device->SetVertexShaderConstantF(247,before[63].data(),1))
            ||FAILED(device->SetPixelShaderConstantF(200,raster.data(),1))||FAILED(device->SetPixelShaderConstantF(201,confidence.data(),1)))return false;
        std::vector<V4> expected;if(!draw(2,3,positions.Get())||!Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,expected))return false;
        UINT coverage=0;for(size_t n=0;n<expected.size();++n){if(expected[n][3]>0)++coverage;for(UINT c=0;c<4;++c)if(std::fabs(automatic_pixels[n][c]-expected[n][c])>=.0002f){
            std::fprintf(stderr,"auto reference pixel=%zu channel=%u actual=%.9f expected=%.9f\n",n,c,automatic_pixels[n][c],expected[n][c]);return false;}}return coverage>200;
    };
    const auto auto_a=pose_bank(-.1f,-.04f,.2f),auto_b=pose_bank(.02f,.01f,.4f),auto_c=pose_bank(.17f,.06f,.8f),auto_d=pose_bank(.21f,.08f,1.1f);
    const V4 saved_raster{.125f,.25f,.375f,.5f},saved_confidence{.625f,.75f,.875f,1};
    REQUIRE(SUCCEEDED(device->SetPixelShaderConstantF(motion_layout[1],saved_raster.data(),1))
        &&SUCCEEDED(device->SetPixelShaderConstantF(motion_layout[2],saved_confidence.data(),1)));
    REQUIRE(auto_draw(1001,1,101,auto_a,auto_a)&&finish_auto(1001,1,true)&&zero_auto());
    // Querying D3D9's logical constants cannot detect a leak in the native DDI
    // banks. A subsequent GPU draw must see the exact saved scratch registers.
    const char probe_vertex_source[]="float4 Main(float4 p:POSITION0):POSITION0{return p;}";
    char probe_pixel_source[256]{};std::snprintf(probe_pixel_source,sizeof(probe_pixel_source),
        "float4 A:register(c%u);float4 B:register(c%u);float4 Main(float2 p:VPOS):COLOR0{return p.x<32?A:B;}",motion_layout[1],motion_layout[2]);
    ComPtr<ID3DBlob> probe_vertex_code,probe_pixel_code,probe_errors;
    REQUIRE(SUCCEEDED(D3DCompile(probe_vertex_source,sizeof(probe_vertex_source)-1,nullptr,nullptr,nullptr,"Main","vs_3_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&probe_vertex_code,&probe_errors)));
    probe_errors.Reset();REQUIRE(SUCCEEDED(D3DCompile(probe_pixel_source,std::strlen(probe_pixel_source),nullptr,nullptr,nullptr,"Main","ps_3_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&probe_pixel_code,&probe_errors)));
    ComPtr<IDirect3DVertexShader9> probe_vertex;ComPtr<IDirect3DPixelShader9> probe_pixel;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(static_cast<const DWORD*>(probe_vertex_code->GetBufferPointer()),&probe_vertex))
        &&SUCCEEDED(device->CreatePixelShader(static_cast<const DWORD*>(probe_pixel_code->GetBufferPointer()),&probe_pixel)));
    const Vertex quad[]{{-1,1,0,1,0},{1,1,0,1,0},{-1,-1,0,1,0},{1,-1,0,1,0}};
    REQUIRE(SUCCEEDED(device->SetRenderTarget(0,positions.Get()))&&SUCCEEDED(device->SetVertexShader(probe_vertex.Get()))
        &&SUCCEEDED(device->SetPixelShader(probe_pixel.Get()))&&SUCCEEDED(device->BeginScene())
        &&SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex)))&&SUCCEEDED(device->EndScene()));
    std::vector<V4> restored_constants;REQUIRE(Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,restored_constants));
    for(UINT y=0;y<64;++y)for(UINT x=0;x<64;++x)REQUIRE(restored_constants[y*64+x]==(x<32?saved_raster:saved_confidence));
    REQUIRE(SUCCEEDED(device->SetStreamSource(0,native_vertices.Get(),0,sizeof(Vertex))));
    std::fprintf(stderr,"native scratch constants: 4096 GPU pixels match exact pre-replay values\n");
    REQUIRE(auto_draw(1002,1,202,auto_b,auto_b)&&finish_auto(1002,1,true)&&zero_auto());
    REQUIRE(auto_draw(1003,1,202,auto_c,auto_c)&&finish_auto(1003,1,true)&&reference_auto(auto_b));
    REQUIRE(SUCCEEDED(native_vertices->Lock(0,sizeof(triangles),&native_vertex_data,0)));std::memcpy(native_vertex_data,triangles,sizeof(triangles));REQUIRE(SUCCEEDED(native_vertices->Unlock()));
    REQUIRE(auto_draw(1004,1,202,auto_d,auto_d)&&finish_auto(1004,1,true)&&zero_auto());
    REQUIRE(auto_draw(1005,1,202,auto_c,auto_c)&&finish_auto(1005,1,true)&&reference_auto(auto_d));
    REQUIRE(auto_draw(1006,2,202,auto_c,auto_c)&&finish_auto(1006,2,true)&&zero_auto());
    REQUIRE(auto_draw(1007,2,202,auto_c,auto_d)&&finish_auto(1007,2,false)&&zero_auto());
    REQUIRE(auto_draw(1008,2,202,auto_d,auto_d)&&finish_auto(1008,2,true)&&zero_auto());
    REQUIRE(auto_draw(1009,2,202,auto_d,auto_d)&&auto_draw(1009,2,202,auto_c,auto_c)&&finish_auto(1009,2,false));
    REQUIRE(auto_draw(1010,2,202,auto_c,auto_c)&&draw(0,0,color.Get())&&finish_auto(1010,2,false));
    On12NativeMotion::HistoryStatistics automatic_stats;REQUIRE(SUCCEEDED(native_motion.History(automatic_stats))&&automatic_stats.committed==7&&automatic_stats.aborted==3&&automatic_stats.previous>=2&&automatic_stats.conflicts==1);
    REQUIRE(automatic_stats.unsupported_reasons[static_cast<UINT>(On12NativeMotion::UnsupportedReason::HistoryRejected)]>=2);
    REQUIRE(automatic_stats.unsupported_sample.frame==1007&&automatic_stats.unsupported_sample.reasons==On12NativeMotion::ReasonBit(On12NativeMotion::UnsupportedReason::HistoryRejected));
    REQUIRE(SUCCEEDED(native_motion.Shutdown()));
    // A new channel on the same device must acknowledge its own final marker,
    // with fresh counters rather than inheriting the previous channel report.
    REQUIRE(SUCCEEDED(native_motion.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),native_asset_bytes.data(),native_asset_bytes.size()*4,motion_target.Get())));
    REQUIRE(auto_draw(2001,3,202,auto_a,auto_a)&&finish_auto(2001,3,true)&&zero_auto());
    REQUIRE(SUCCEEDED(native_motion.History(automatic_stats))&&automatic_stats.committed==1&&automatic_stats.aborted==0&&automatic_stats.completed_frame==2001&&automatic_stats.completed_sequence);
    // More draws than the mailbox capacity, with no intervening readback.
    // Every duplicate pose must reach the native owner before the final marker.
    REQUIRE(auto_draw(2002,3,202,auto_a,auto_a));
    constexpr UINT burst_draws=On12NativeMailbox::MaxQueuedMessages+512;
    On12Graphics::ShaderPose burst_pose;std::memcpy(burst_pose.floats.data(),auto_a.data(),sizeof(auto_a));
    REQUIRE(SUCCEEDED(device->BeginScene()));
    for(UINT n=1;n<burst_draws;++n){REQUIRE(SUCCEEDED(native_motion.Current(2002,3,202,burst_pose,12,jx,jy)));
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
        REQUIRE(SUCCEEDED(device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1)));
#else
        REQUIRE(SUCCEEDED(device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1)));
#endif
    }
    REQUIRE(SUCCEEDED(device->EndScene()));
    REQUIRE(finish_auto(2002,3,true));
    REQUIRE(SUCCEEDED(native_motion.History(automatic_stats))&&automatic_stats.committed==2&&automatic_stats.aborted==0&&automatic_stats.previous==burst_draws);
    On12NativeMailbox::Query burst_delivery;REQUIRE(SUCCEEDED(native_motion.Delivery(burst_delivery))&&burst_delivery.queued==burst_delivery.received&&burst_delivery.received==burst_delivery.consumed&&!burst_delivery.dropped);
    std::fprintf(stderr,"automatic burst: draws=%u stalls=%llu wait_ms=%llu\n",burst_draws,native_motion.SubmissionStalls(),native_motion.SubmissionWaitMilliseconds());
#ifdef S7_NATIVE_DRIVER_MOTION_DEPTH_TARGET
    // Preserve the original colour draw, its alpha test and its blend equation.
    // The additional attachment accumulates coverage with independent MAX.
    ComPtr<IDirect3DSurface9> reactive_colour,reactive_mask,reactive_other;
    REQUIRE(SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&reactive_colour,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_R32F,D3DMULTISAMPLE_NONE,0,FALSE,&reactive_mask,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&reactive_other,nullptr)));
    REQUIRE(SUCCEEDED(native_motion.InitializeReactive(reactive_mask.Get(),reactive_colour.Get())));
    std::string reactive_vk,reactive_pk;REQUIRE(On12Graphics::ExecutableShaderKey(original_vertex.data(),original_vertex.size()*4,reactive_vk)
        &&On12Graphics::ExecutableShaderKey(original_pixel.data(),original_pixel.size()*4,reactive_pk));
    const auto raw_key=[](const std::string& text){std::array<unsigned char,32> result{};const auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
        for(size_t n=0;n<32;++n)result[n]=static_cast<unsigned char>(digit(text[n*2])*16+digit(text[n*2+1]));return result;};
    const auto reactive_vertex=raw_key(reactive_vk);auto reactive_pixel=raw_key(reactive_pk);
    IDirect3DPixelShader9* reactive_shader=pixel[0].Get();DWORD reactive_background=0;
    UINT reactive_cases=0,reactive_pixels=0;UINT reactive_frame=3000;
    const auto coverage_draw=[&](UINT frame,int alpha,UINT mode,bool submit,UINT invalid=0){
        if(FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,invalid==3?reactive_other.Get():reactive_colour.Get()))
            ||FAILED(device->SetVertexShader(vertex[0].Get()))||FAILED(device->SetPixelShader(reactive_shader))
            ||FAILED(device->SetRenderState(D3DRS_ALPHATESTENABLE,TRUE))||FAILED(device->SetRenderState(D3DRS_ALPHAFUNC,alpha))
            ||FAILED(device->SetRenderState(D3DRS_ALPHAREF,128))||FAILED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,mode?TRUE:FALSE))
            ||FAILED(device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA))||FAILED(device->SetRenderState(D3DRS_DESTBLEND,mode==2?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA))
            ||FAILED(device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,mode==3?TRUE:FALSE))
            ||FAILED(device->SetRenderState(D3DRS_SRCBLENDALPHA,D3DBLEND_ZERO))||FAILED(device->SetRenderState(D3DRS_DESTBLENDALPHA,D3DBLEND_ONE))
            ||FAILED(device->SetRenderState(D3DRS_BLENDOPALPHA,D3DBLENDOP_ADD))
            ||FAILED(device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,reactive_background,1,0))||FAILED(device->BeginScene()))return false;
        for(UINT n=0;n<2;++n){auto pk=reactive_pixel;if(invalid==1)pk[0]^=1;
            if(submit&&FAILED(native_motion.ReactiveDraw(frame+(invalid==2?1:0),3,reactive_vertex,pk,mode==0)))return false;
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
            if(FAILED(device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1)))return false;
#else
            if(FAILED(device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1)))return false;
#endif
        }
        return SUCCEEDED(device->EndScene());
    };
    for(UINT mode=0;mode<4;++mode)for(int alpha=D3DCMP_NEVER;alpha<=D3DCMP_ALWAYS;++alpha){
        ++reactive_frame;REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&auto_draw(reactive_frame,3,202,auto_a,auto_a));
        std::vector<DWORD> reactive_reference,preserved;std::vector<float> mask;
        REQUIRE(coverage_draw(reactive_frame,alpha,mode,false)&&Read(device.Get(),reactive_colour.Get(),D3DFMT_A8R8G8B8,reactive_reference));
        REQUIRE(coverage_draw(reactive_frame,alpha,mode,true)&&finish_auto(reactive_frame,3,true));
        REQUIRE(Read(device.Get(),reactive_colour.Get(),D3DFMT_A8R8G8B8,preserved)&&preserved==reactive_reference&&Read(device.Get(),reactive_mask.Get(),D3DFMT_R32F,mask));
        for(size_t n=0;n<mask.size();++n){REQUIRE(std::isfinite(mask[n])&&mask[n]==(reactive_reference[n]?1.f:0.f));if(mask[n])++reactive_pixels;}
        ++reactive_cases;
    }
    REQUIRE(reactive_cases==32&&reactive_pixels>1000);
    for(UINT invalid=1;invalid<=3;++invalid){++reactive_frame;REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&auto_draw(reactive_frame,3,202,auto_a,auto_a));
        // Complete the preceding automatic draw before comparing CPU counters.
        std::vector<DWORD> completed_depth;REQUIRE(Read(device.Get(),color.Get(),color_format,completed_depth));
        On12NativeMotion::Statistics before,after;REQUIRE(SUCCEEDED(native_motion.Snapshot(before)));
        REQUIRE(coverage_draw(reactive_frame,D3DCMP_ALWAYS,1,true,invalid)&&finish_auto(reactive_frame,3,false));
        REQUIRE(SUCCEEDED(native_motion.Snapshot(after))&&after.applied==before.applied&&after.rejected==before.rejected+2&&!after.failures);
    }
    REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE)));
    std::fprintf(stderr,"native reactive: cases=%u pixels=%u original colour identical; wrong shader/frame/colour resource rejected\n",reactive_cases,reactive_pixels);
    constexpr char zero_source[]="float4 Value:register(c202);float4 Main():COLOR0{return Value;}";
    ComPtr<ID3DBlob> zero_program,zero_error;REQUIRE(SUCCEEDED(D3DCompile(zero_source,sizeof(zero_source)-1,nullptr,nullptr,nullptr,"Main","ps_3_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_IEEE_STRICTNESS,0,&zero_program,&zero_error)));
    ComPtr<IDirect3DPixelShader9> zero_shader;REQUIRE(SUCCEEDED(device->CreatePixelShader(static_cast<const DWORD*>(zero_program->GetBufferPointer()),&zero_shader)));
    std::string zero_key;REQUIRE(On12Graphics::ExecutableShaderKey(zero_program->GetBufferPointer(),zero_program->GetBufferSize(),zero_key));
    reactive_shader=zero_shader.Get();reactive_pixel=raw_key(zero_key);reactive_background=0x99406080;
    std::vector<float> covered;UINT zero_cases=0,zero_pixels=0;
    const float nan=(std::numeric_limits<float>::quiet_NaN)(),inf=(std::numeric_limits<float>::infinity)();
    const V4 zero_values[]{{.7f,.2f,.4f,1},{.7f,.2f,.4f,0},{.7f,.2f,.4f,-0.f},{.7f,.2f,.4f,1.f/255},{.7f,.2f,.4f,.5f},
        {.7f,.2f,.4f,-1},{.7f,.2f,.4f,nan},{.7f,.2f,.4f,inf},{nan,.2f,.4f,0},{inf,.2f,.4f,0}};
    for(UINT mode:{1u,2u,3u,0u})for(const auto& value:zero_values){
        ++reactive_frame;REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&auto_draw(reactive_frame,3,202,auto_a,auto_a));
        REQUIRE(SUCCEEDED(device->SetPixelShaderConstantF(202,value.data(),1)));
        std::vector<DWORD> reference,preserved;std::vector<float> mask;
        REQUIRE(coverage_draw(reactive_frame,D3DCMP_ALWAYS,mode,false)&&Read(device.Get(),reactive_colour.Get(),D3DFMT_A8R8G8B8,reference));
        REQUIRE(coverage_draw(reactive_frame,D3DCMP_ALWAYS,mode,true)&&finish_auto(reactive_frame,3,true));
        REQUIRE(Read(device.Get(),reactive_colour.Get(),D3DFMT_A8R8G8B8,preserved)&&reference==preserved&&Read(device.Get(),reactive_mask.Get(),D3DFMT_R32F,mask));
        if(covered.empty())covered=mask;
        const bool skip=(mode==1||mode==3)&&value[3]==0&&std::isfinite(value[0])&&std::isfinite(value[1])&&std::isfinite(value[2]);
        for(size_t n=0;n<mask.size();++n){REQUIRE(mask[n]==(skip?0:covered[n]));if(skip&&covered[n])++zero_pixels;}
        ++zero_cases;
    }
    REQUIRE(zero_cases==40&&zero_pixels>1000);std::fprintf(stderr,"zero-alpha reactive: cases=%u recovered_pixels=%u original RGBA identical; visible/additive/explicit/nonfinite remain reactive\n",zero_cases,zero_pixels);
    reactive_shader=pixel[0].Get();reactive_pixel=raw_key(reactive_pk);reactive_background=0;
    REQUIRE(SUCCEEDED(native_motion.BindReactiveColour(reactive_other.Get())));
    REQUIRE(auto_draw(3100,3,202,auto_a,auto_a)&&coverage_draw(3100,D3DCMP_ALWAYS,1,true,3)&&finish_auto(3100,3,true));
    std::vector<float> rebound_mask;REQUIRE(Read(device.Get(),reactive_mask.Get(),D3DFMT_R32F,rebound_mask));UINT rebound_pixels=0;
    for(const auto value:rebound_mask){REQUIRE(value==0||value==1);if(value==1)++rebound_pixels;}REQUIRE(rebound_pixels>200);
    // Graded coverage (GradedReactive, water 64, particle scale 64/255): an
    // alpha-blended draw writes saturate(|a|)*scale, an additive SRCALPHA/ONE
    // draw saturate(max|rgb|*|a|)*scale; non-finite colour is the cap (scale) unless alpha is 0.
    REQUIRE(SUCCEEDED(native_motion.BindReactiveColour(reactive_colour.Get())));reactive_frame=3200;
    reactive_shader=zero_shader.Get();reactive_pixel=raw_key(zero_key);reactive_background=0x99406080;
    {const DWORD grade=On12NativeMotion::GradedReactive|64u|(64u<<8);const float scale=64.f/255.f;UINT graded_cases=0;
        const auto graded_draw=[&](UINT frame,UINT mode,bool test){
            if(FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,reactive_colour.Get()))||FAILED(device->SetVertexShader(vertex[0].Get()))||FAILED(device->SetPixelShader(reactive_shader))
                ||FAILED(device->SetRenderState(D3DRS_ALPHATESTENABLE,test?TRUE:FALSE))||FAILED(device->SetRenderState(D3DRS_ALPHAFUNC,D3DCMP_GREATEREQUAL))||FAILED(device->SetRenderState(D3DRS_ALPHAREF,128))||FAILED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE))||FAILED(device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA))
                ||FAILED(device->SetRenderState(D3DRS_DESTBLEND,mode==2?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA))||FAILED(device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE))
                ||FAILED(device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,reactive_background,1,0))||FAILED(device->BeginScene()))return false;
            if(FAILED(native_motion.ReactiveDraw(frame,3,reactive_vertex,reactive_pixel,false,grade)))return false;
            if(FAILED(device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1)))return false;return SUCCEEDED(device->EndScene());};
        // An application may set the register the generated program defines;
        // the program's own def values must still win (D3D9 semantics).
        const V4 garbage{-7.f,123.f,-0.5f,2.f};REQUIRE(SUCCEEDED(device->SetPixelShaderConstantF(223,garbage.data(),1)));
        for(bool test:{false,true})for(UINT mode:{1u,2u})for(const auto& value:zero_values){
            ++reactive_frame;REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&auto_draw(reactive_frame,3,202,auto_a,auto_a));
            REQUIRE(SUCCEEDED(device->SetPixelShaderConstantF(202,value.data(),1)));std::vector<float> mask;
            REQUIRE(graded_draw(reactive_frame,mode,test)&&finish_auto(reactive_frame,3,true)&&Read(device.Get(),reactive_mask.Get(),D3DFMT_R32F,mask));
            const bool finite=std::isfinite(value[0])&&std::isfinite(value[1])&&std::isfinite(value[2]);
            const float a=std::fabs(value[3]),rgb=(std::max)({std::fabs(value[0]),std::fabs(value[1]),std::fabs(value[2])});
            const float base=mode==1?a:rgb*a;float want=!finite?(value[3]==0?0.f:scale):(std::isnan(base)?-1.f:(std::min)(1.f,(std::max)(0.f,base))*scale);
            // Alpha test (GREATEREQUAL 128/255) discards the draw before coverage.
            if(test&&!(value[3]*255.f>=127.5f))want=std::isnan(value[3])?-1.f:0.f;
            if(test&&std::fabs(value[3]*255.f-128.f)<1.f)want=-1.f;  // reference quantisation is implementation-defined
            float seen=-2.f;size_t covered_pixels=0;for(size_t n=0;n<mask.size();++n)if(covered[n]){++covered_pixels;if(seen==-2.f)seen=mask[n];}
            std::fprintf(stderr,"graded test=%d mode=%u value=(%g,%g,%g,%g) expected=%g seen=%g covered=%zu\n",test?1:0,mode,value[0],value[1],value[2],value[3],want,seen,covered_pixels);
            if(want>=0)REQUIRE(std::fabs(seen-want)<1e-3f);
            ++graded_cases;}
        std::fprintf(stderr,"graded reactive: cases=%u\n",graded_cases);}
#endif
    // No application object token: retain the native rendered placement,
    // including geometry lifetime/content and the exact material/program.
    REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE)));
    const auto surface_a=pose_bank(.25f,-.04f,.2f),surface_b=pose_bank(.25f,.01f,.4f),surface_c=pose_bank(.5f,.06f,.8f),surface_d=pose_bank(.5f,.08f,1.1f);
    REQUIRE(auto_draw(4001,4,0,surface_a,surface_a)&&finish_auto(4001,4,true)&&zero_auto());
    REQUIRE(auto_draw(4002,4,0,surface_b,surface_b)&&finish_auto(4002,4,true)&&reference_auto(surface_a));
    REQUIRE(auto_draw(4003,4,0,surface_c,surface_c)&&finish_auto(4003,4,true)&&zero_auto());
    REQUIRE(auto_draw(4004,4,0,surface_d,surface_d)&&finish_auto(4004,4,true)&&reference_auto(surface_c));
    auto surface_camera=surface_d;surface_camera[15][0]=.08f;
    REQUIRE(auto_draw(4005,4,0,surface_camera,surface_camera)&&finish_auto(4005,4,true)&&reference_auto(surface_d));
    REQUIRE(SUCCEEDED(native_vertices->Lock(0,sizeof(triangles),&native_vertex_data,0)));std::memcpy(native_vertex_data,triangles,sizeof(triangles));REQUIRE(SUCCEEDED(native_vertices->Unlock()));
    REQUIRE(auto_draw(4006,4,0,surface_camera,surface_camera)&&finish_auto(4006,4,true)&&zero_auto());
    REQUIRE(auto_draw(4010,4,0,surface_a,surface_a)&&auto_draw(4010,4,0,surface_c,surface_c)&&finish_auto(4010,4,true)&&zero_auto());
    On12NativeMotion::HistoryStatistics placements_before,placements_after;REQUIRE(SUCCEEDED(native_motion.History(placements_before)));
    REQUIRE(auto_draw(4011,4,0,surface_b,surface_b)&&auto_draw(4011,4,0,surface_d,surface_d)&&finish_auto(4011,4,true));
    REQUIRE(SUCCEEDED(native_motion.History(placements_after))&&placements_after.previous==placements_before.previous+2&&placements_after.conflicts==placements_before.conflicts);
    REQUIRE(auto_draw(4012,4,0,surface_a,surface_a)&&auto_draw(4012,4,0,surface_b,surface_b)&&finish_auto(4012,4,false));
    REQUIRE(SUCCEEDED(native_motion.History(placements_after))&&placements_after.conflicts==placements_before.conflicts+1);
    REQUIRE(auto_draw(4013,4,0,surface_b,surface_b)&&finish_auto(4013,4,true)&&zero_auto());
    // Sustained publication without per-frame texture readback, event polling
    // or sleeps. Exact final-marker acknowledgement is required every frame.
    On12NativeMotion::HistoryStatistics upload_before,upload_after;REQUIRE(SUCCEEDED(native_motion.History(upload_before)));
    for(UINT frame=5001;frame<=5032;++frame){REQUIRE(auto_draw(frame,5,0,surface_a,surface_a));On12NativeMotion::HistoryStatistics published;
        const auto ordered=native_motion.FinishOrdered(frame,5,published);
        if(ordered!=S_OK)std::fprintf(stderr,"ordered history frame=%u result=%08lx completed=%llu ready=%llu\n",frame,ordered,published.completed_frame,published.ready_frame);
        REQUIRE(ordered==S_OK&&published.frame_valid&&published.ready_frame==frame&&published.completed_frame==frame&&published.completed_sequence);}
    REQUIRE(SUCCEEDED(native_motion.History(upload_after))&&upload_after.version==6&&upload_after.qpc_frequency);
    REQUIRE(upload_after.pose_upload_reuses>=upload_before.pose_upload_reuses+30&&upload_after.pose_uploads<=upload_before.pose_uploads+2);
    std::fprintf(stderr,"pose texture reuse: uploads=%llu reused=%llu upload_ms=%.3f motion_ms=%.3f reactive_ms=%.3f resolve_ms=%.3f restore_ms=%.3f\n",
        upload_after.pose_uploads,upload_after.pose_upload_reuses,upload_after.pose_upload_ticks*1000.0/upload_after.qpc_frequency,
        upload_after.motion_ticks*1000.0/upload_after.qpc_frequency,upload_after.reactive_ticks*1000.0/upload_after.qpc_frequency,
        upload_after.resolve_ticks*1000.0/upload_after.qpc_frequency,upload_after.restore_ticks*1000.0/upload_after.qpc_frequency);
    // Changing poses must remain ordered even when the CPU gets ahead of the
    // GPU. No intervening texture readback can hide an upload lifetime error.
    On12NativeMotion::HistoryStatistics streaming_before,streaming_after;REQUIRE(SUCCEEDED(native_motion.History(streaming_before)));
    Bank streaming_previous{};
    for(UINT n=0;n<32;++n){const auto current=pose_bank(.01f+n*.001f,-.02f+n*.0005f,.3f+n*.01f);
        if(n==30)streaming_previous=current;
        REQUIRE(auto_draw(6001+n,6,303,current,current));On12NativeMotion::HistoryStatistics published;
        REQUIRE(native_motion.FinishOrdered(6001+n,6,published)==S_OK&&published.frame_valid&&published.ready_frame==6001+n);}
    REQUIRE(SUCCEEDED(native_motion.History(streaming_after))&&streaming_after.pose_uploads>=streaming_before.pose_uploads+30);
    REQUIRE(Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,automatic_pixels)&&reference_auto(streaming_previous));
    std::fprintf(stderr,"streamed changing poses: uploads=%llu upload_ms=%.3f motion_ms=%.3f final motion matched independent reference\n",
        streaming_after.pose_uploads-streaming_before.pose_uploads,(streaming_after.pose_upload_ticks-streaming_before.pose_upload_ticks)*1000.0/streaming_after.qpc_frequency,
        (streaming_after.motion_ticks-streaming_before.motion_ticks)*1000.0/streaming_after.qpc_frequency);
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
    REQUIRE(SUCCEEDED(native_motion.Shutdown()));
    REQUIRE(SUCCEEDED(native_motion.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),native_asset_bytes.data(),native_asset_bytes.size()*4,motion_target.Get())));
    REQUIRE(SUCCEEDED(device->SetStreamSourceFreq(0,D3DSTREAMSOURCE_INDEXEDDATA|2)));
    REQUIRE(auto_draw(7001,7,404,auto_a,auto_a)&&finish_auto(7001,7,true)&&zero_auto());
    On12NativeMotion::HistoryStatistics repeated_instances;REQUIRE(SUCCEEDED(native_motion.History(repeated_instances))&&repeated_instances.unsupported==0&&repeated_instances.first==1);
    REQUIRE(SUCCEEDED(device->SetStreamSourceFreq(0,1)));
    REQUIRE(auto_draw(7002,7,404,auto_a,auto_a)&&finish_auto(7002,7,true)&&zero_auto());
    REQUIRE(SUCCEEDED(native_motion.Shutdown()));
    const auto instance_assets=Program(L"instancing-native-assets.bin"),instance_vs=Program(L"instancing.vs.bin"),instance_ref=Program(L"instancing-reference.vs.bin");
    const auto instance_ps=Program(L"instancing-color.ps.bin"),instance_motion_ps=Program(L"instancing-motion-reference.ps.bin");
    ComPtr<IDirect3DVertexShader9> instance_vertex,instance_reference;ComPtr<IDirect3DPixelShader9> instance_pixel,instance_reference_pixel;
    REQUIRE(!instance_assets.empty()&&!instance_vs.empty()&&!instance_ref.empty()&&!instance_ps.empty()&&!instance_motion_ps.empty());
    REQUIRE(SUCCEEDED(device->CreateVertexShader(instance_vs.data(),&instance_vertex))&&SUCCEEDED(device->CreateVertexShader(instance_ref.data(),&instance_reference))
        &&SUCCEEDED(device->CreatePixelShader(instance_ps.data(),&instance_pixel))&&SUCCEEDED(device->CreatePixelShader(instance_motion_ps.data(),&instance_reference_pixel)));
    const D3DVERTEXELEMENT9 instance_elements[]{{0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,1},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> instance_layout;ComPtr<IDirect3DVertexBuffer9> instance_buffer;
    std::array<std::array<float,2>,6> offsets{{{{-.4f,-.1f}},{{.4f,.1f}},{{0,.35f}},{{-.4f,-.1f}},{{.4f,.1f}},{{0,.35f}}}};void* instance_data=nullptr;
    REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(instance_elements,&instance_layout))&&SUCCEEDED(device->SetVertexDeclaration(instance_layout.Get())));
    REQUIRE(SUCCEEDED(device->CreateVertexBuffer(sizeof(offsets),D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&instance_buffer,nullptr))
        &&SUCCEEDED(instance_buffer->Lock(0,sizeof(offsets),&instance_data,D3DLOCK_DISCARD)));
    std::memcpy(instance_data,offsets.data(),sizeof(offsets));REQUIRE(SUCCEEDED(instance_buffer->Unlock()));
    REQUIRE(SUCCEEDED(device->SetStreamSource(1,instance_buffer.Get(),0,sizeof(offsets[0]))));
    REQUIRE(SUCCEEDED(native_motion.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),instance_assets.data(),instance_assets.size()*4,motion_target.Get())));
    const auto instance_draw=[&](UINT frame,const Bank& current,const Bank* before,UINT rate=1,UINT instances=2,UINT offset=0){
        if(FAILED(device->SetStreamSource(1,instance_buffer.Get(),offset,sizeof(offsets[0])))||FAILED(device->SetStreamSourceFreq(0,D3DSTREAMSOURCE_INDEXEDDATA|instances))
            ||FAILED(device->SetStreamSourceFreq(1,D3DSTREAMSOURCE_INSTANCEDATA|rate))||!upload_bank(current))return false;
        const auto render=[&](IDirect3DSurface9* target,IDirect3DVertexShader9* vs,IDirect3DPixelShader9* ps,bool automatic){
            if(FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,target))||FAILED(device->SetVertexShader(vs))||FAILED(device->SetPixelShader(ps))
                ||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
            On12Graphics::ShaderPose pose;std::memcpy(pose.floats.data(),current.data(),sizeof(current));
            HRESULT hr=automatic?native_motion.Current(frame,8,505,pose,12,jx,jy):S_OK;
            if(SUCCEEDED(hr))hr=device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1);
            const auto end=device->EndScene();return SUCCEEDED(hr)&&SUCCEEDED(end);};
        std::vector<DWORD> original,preserved;if(!render(color.Get(),instance_vertex.Get(),instance_pixel.Get(),false)||!Read(device.Get(),color.Get(),color_format,original)
            ||!render(color.Get(),instance_vertex.Get(),instance_pixel.Get(),true))return false;
        std::vector<V4> diagnostic_pixels;On12NativeMailbox::Geometry diagnostic_geometry;
        if(!Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,diagnostic_pixels)||FAILED(native_motion.Geometry(diagnostic_geometry)))return false;
        std::fprintf(stderr,"instance input frame=%u content=%llu version=%llu offset=%lu bytes=%llu hits=%llu attempts=%llu mask=%lu step=%lu span=%lu unsupported=%lu\n",frame,diagnostic_geometry.instance_contents[1],
            diagnostic_geometry.vertices[1].version,diagnostic_geometry.vertices[1].offset,diagnostic_geometry.instance_capture_bytes,diagnostic_geometry.instance_cache_hits,
            diagnostic_geometry.instance_capture_attempts,diagnostic_geometry.instance_mask,diagnostic_geometry.instance_step_rates[1],diagnostic_geometry.stream_element_bytes[1],diagnostic_geometry.unsupported);
        if(FAILED(native_motion.Finish(frame,8)))return false;
        On12NativeMotion::HistoryStatistics observed;if(FAILED(native_motion.WaitHistory(observed))||!observed.frame_valid||observed.ready_frame!=frame
            ||!Read(device.Get(),motion_target.Get(),D3DFMT_A32B32G32R32F,automatic_pixels)||!Read(device.Get(),color.Get(),color_format,preserved)||original!=preserved)return false;
        if(!before)return zero_auto();
        const V4 raster{32,-32,jx,jy},confidence{1,0,0,0};
        if(FAILED(device->SetVertexShaderConstantF(232,(*before)[12].data(),4))||FAILED(device->SetVertexShaderConstantF(236,(*before)[68].data(),4))
            ||FAILED(device->SetPixelShaderConstantF(200,raster.data(),1))||FAILED(device->SetPixelShaderConstantF(201,confidence.data(),1)))return false;
        std::vector<V4> expected;if(!render(positions.Get(),instance_reference.Get(),instance_reference_pixel.Get(),false)||!Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,expected))return false;
        UINT covered=0;for(size_t n=0;n<expected.size();++n){if(expected[n][3]>0)++covered;for(UINT c=0;c<4;++c)if(!std::isfinite(automatic_pixels[n][c])||std::fabs(automatic_pixels[n][c]-expected[n][c])>=.0002f){
            std::fprintf(stderr,"instance reference mismatch frame=%u pixel=%zu channel=%u actual=%.9f expected=%.9f first=%llu prior=%llu rejected=%llu capture_bytes=%llu hits=%llu\n",frame,n,c,automatic_pixels[n][c],expected[n][c],observed.first,observed.previous,observed.unsupported,observed.instance_capture_bytes,observed.instance_cache_hits);return false;}}
        return covered>100;};
    REQUIRE(instance_draw(8001,auto_a,nullptr)&&instance_draw(8002,auto_b,&auto_a));
    REQUIRE(SUCCEEDED(instance_buffer->Lock(0,sizeof(offsets),&instance_data,D3DLOCK_DISCARD)));
    std::memcpy(instance_data,offsets.data(),sizeof(offsets));REQUIRE(SUCCEEDED(instance_buffer->Unlock()));
    REQUIRE(instance_draw(8003,auto_c,&auto_b)&&instance_draw(8004,auto_d,&auto_c,1,2,24));
    offsets[3][0]+=.1f;REQUIRE(SUCCEEDED(instance_buffer->Lock(0,sizeof(offsets),&instance_data,D3DLOCK_DISCARD)));
    std::memcpy(instance_data,offsets.data(),sizeof(offsets));REQUIRE(SUCCEEDED(instance_buffer->Unlock()));
    REQUIRE(instance_draw(8005,auto_a,nullptr,1,2,24)&&instance_draw(8006,auto_b,&auto_a,1,2,24));
    offsets[0][0]+=.1f;REQUIRE(SUCCEEDED(instance_buffer->Lock(0,sizeof(offsets),&instance_data,D3DLOCK_DISCARD)));
    std::memcpy(instance_data,offsets.data(),sizeof(offsets));REQUIRE(SUCCEEDED(instance_buffer->Unlock()));
    REQUIRE(instance_draw(8007,auto_c,&auto_b,1,2,24));
    REQUIRE(instance_draw(8008,auto_d,nullptr,2,2,24)&&instance_draw(8009,auto_a,&auto_d,2,2,24));
    REQUIRE(instance_draw(8010,auto_b,nullptr,1,3,24)&&instance_draw(8011,auto_c,&auto_b,1,3,24));
    REQUIRE(instance_draw(8012,auto_d,nullptr,1,4,24));
    On12NativeMotion::HistoryStatistics instance_stats;REQUIRE(SUCCEEDED(native_motion.History(instance_stats))&&instance_stats.committed==12&&instance_stats.unsupported==1
        &&instance_stats.unsupported_reasons[static_cast<UINT>(On12NativeMotion::UnsupportedReason::GeometryBuffers)]==1);
    REQUIRE(instance_stats.instance_capture_bytes>0&&instance_stats.instance_cache_hits>0);
    REQUIRE(instance_stats.pose_uploads==0&&instance_stats.pose_upload_reuses==0&&instance_stats.pose_upload_ticks==0);
    std::fprintf(stderr,"literal previous pose constants: 12 instanced frames matched independent motion reference; zero pose texture uploads\n");
    std::fprintf(stderr,"instanced history: equal rewritten/relocated ranges reused, relevant data/step/count changes reset; bounds rejected; capture bytes=%llu hits=%llu ticks=%llu\n",
        instance_stats.instance_capture_bytes,instance_stats.instance_cache_hits,instance_stats.instance_capture_ticks);
    REQUIRE(SUCCEEDED(device->SetStreamSourceFreq(0,1))&&SUCCEEDED(device->SetStreamSourceFreq(1,1))&&SUCCEEDED(device->SetStreamSource(1,nullptr,0,0)));
#endif
    // Autogen textures have a native RTV solely for generating hidden mips.
    // Track their sampled content and explicitly version writes to rendered
    // atlases. Verify current clipping/color independently as well.
    REQUIRE(SUCCEEDED(native_motion.Shutdown())&&SUCCEEDED(device->SetVertexDeclaration(layout.Get()))
        &&SUCCEEDED(device->SetStreamSource(0,native_vertices.Get(),0,sizeof(Vertex))));
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
    REQUIRE(SUCCEEDED(device->SetIndices(native_indices.Get())));
#endif
    const auto sampled_code=Program(L"sampled-color.ps.bin"),sampled_assets=Program(L"sampled-native-assets.bin");
    ComPtr<IDirect3DPixelShader9> sampled_shader;
    REQUIRE(!sampled_code.empty()&&!sampled_assets.empty()&&SUCCEEDED(device->CreatePixelShader(sampled_code.data(),&sampled_shader)));
    REQUIRE(SUCCEEDED(native_motion.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),sampled_assets.data(),sampled_assets.size()*4,motion_target.Get())));
    automatic_pixel=sampled_shader.Get();
    ComPtr<IDirect3DTexture9> noise,rendered_noise,rendered_autogen;
    REQUIRE(device->CreateTexture(64,64,0,D3DUSAGE_AUTOGENMIPMAP,D3DFMT_L8,D3DPOOL_MANAGED,&noise,nullptr)==S_OK);
    REQUIRE(SUCCEEDED(device->CreateTexture(64,64,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&rendered_noise,nullptr)));
    REQUIRE(device->CreateTexture(64,64,0,D3DUSAGE_RENDERTARGET|D3DUSAGE_AUTOGENMIPMAP,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&rendered_autogen,nullptr)==S_OK);
    for(auto* texture:{rendered_noise.Get(),rendered_autogen.Get()}){ComPtr<IDirect3DSurface9> surface;
        REQUIRE(SUCCEEDED(texture->GetSurfaceLevel(0,&surface))&&SUCCEEDED(device->ColorFill(surface.Get(),nullptr,0xffffffff)));}
    const auto fill_noise=[&](unsigned char bright){D3DLOCKED_RECT lock{};if(FAILED(noise->LockRect(0,&lock,nullptr,0)))return false;
        for(UINT y=0;y<64;++y)for(UINT x=0;x<64;++x)static_cast<unsigned char*>(lock.pBits)[y*lock.Pitch+x]=((x/4+y/4)%2)?bright:0;
        return SUCCEEDED(noise->UnlockRect(0));};
    REQUIRE(fill_noise(255)&&SUCCEEDED(device->SetTexture(7,noise.Get())));
    for(auto filter:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,D3DSAMP_MIPFILTER})REQUIRE(SUCCEEDED(device->SetSamplerState(7,filter,D3DTEXF_POINT)));
    REQUIRE(SUCCEEDED(device->SetSamplerState(7,D3DSAMP_SRGBTEXTURE,FALSE)));
    UINT sampled_frame=9000;
    const auto sampled_draw=[&](bool history,bool unsupported=false){
        // Draw the original program without the motion attachment first.
        if(!upload_bank(auto_a)||FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,color.Get()))
            ||FAILED(device->SetVertexShader(vertex[0].Get()))||FAILED(device->SetPixelShader(sampled_shader.Get()))
            ||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
        const auto drawn=device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1);
#else
        const auto drawn=device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1);
#endif
        if(FAILED(drawn)||FAILED(device->EndScene()))return false;
        std::vector<DWORD> original,preserved;if(!Read(device.Get(),color.Get(),color_format,original))return false;
        On12NativeMotion::HistoryStatistics before,after;if(FAILED(native_motion.History(before)))return false;
        if(!auto_draw(++sampled_frame,9,707,auto_a,auto_a)||!finish_auto(sampled_frame,9,true)
            ||!Read(device.Get(),color.Get(),color_format,preserved)||original!=preserved||FAILED(native_motion.History(after)))return false;
        if(after.unsupported!=before.unsupported+(unsupported?1:0)
            ||after.unsupported_reasons[static_cast<UINT>(On12NativeMotion::UnsupportedReason::PixelTextures)]!=before.unsupported_reasons[static_cast<UINT>(On12NativeMotion::UnsupportedReason::PixelTextures)]+(unsupported?1:0))return false;
        UINT covered=0;for(size_t n=0;n<automatic_pixels.size();++n){const bool valid=history&&original[n]!=0;
            for(UINT c=0;c<4;++c)if(!std::isfinite(automatic_pixels[n][c]))return false;
            if(valid){++covered;if(automatic_pixels[n][3]!=1||std::fabs(automatic_pixels[n][0])>.0002f||std::fabs(automatic_pixels[n][1])>.0002f)return false;}
            else for(const auto value:automatic_pixels[n])if(value!=0)return false;}
        return !history||covered>100;
    };
    REQUIRE(sampled_draw(false)&&sampled_draw(true));
    REQUIRE(fill_noise(224)&&sampled_draw(false)&&sampled_draw(true));
    REQUIRE(SUCCEEDED(noise->SetAutoGenFilterType(D3DTEXF_POINT)));
    noise->GenerateMipSubLevels();REQUIRE(sampled_draw(false)&&sampled_draw(true));
    REQUIRE(SUCCEEDED(device->SetSamplerState(7,D3DSAMP_SRGBTEXTURE,TRUE))&&sampled_draw(false)&&sampled_draw(true));
    REQUIRE(SUCCEEDED(device->SetSamplerState(7,D3DSAMP_MINFILTER,D3DTEXF_LINEAR))&&sampled_draw(false)&&sampled_draw(true));
    REQUIRE(SUCCEEDED(device->SetSamplerState(7,D3DSAMP_SRGBTEXTURE,FALSE)));
    for(auto* atlas:{rendered_noise.Get(),rendered_autogen.Get()}){
        REQUIRE(SUCCEEDED(device->SetTexture(7,atlas))&&sampled_draw(false)&&sampled_draw(true));
        ComPtr<IDirect3DSurface9> surface;REQUIRE(SUCCEEDED(atlas->GetSurfaceLevel(0,&surface)));
        REQUIRE(SUCCEEDED(device->SetTexture(7,nullptr))&&SUCCEEDED(device->ColorFill(surface.Get(),nullptr,0xffdfdfdf))
            &&SUCCEEDED(device->SetTexture(7,atlas))&&sampled_draw(false)&&sampled_draw(true));
        REQUIRE(SUCCEEDED(device->SetTexture(7,nullptr))&&draw(0,0,surface.Get())
            &&SUCCEEDED(device->SetTexture(7,atlas))&&sampled_draw(false)&&sampled_draw(true));
    }
    // Copies must invalidate the destination independently of draw/clear.
    ComPtr<IDirect3DSurface9> atlas_source,atlas_destination;
    REQUIRE(SUCCEEDED(rendered_noise->GetSurfaceLevel(0,&atlas_source))&&SUCCEEDED(rendered_autogen->GetSurfaceLevel(0,&atlas_destination)));
    REQUIRE(SUCCEEDED(device->SetTexture(7,nullptr))&&SUCCEEDED(device->StretchRect(atlas_source.Get(),nullptr,atlas_destination.Get(),nullptr,D3DTEXF_NONE))
        &&SUCCEEDED(device->SetTexture(7,rendered_autogen.Get()))&&sampled_draw(false)&&sampled_draw(true));
    // Returning an externally exposed atlas does not restore content proof.
    ComPtr<ID3D12Device> exposed_device;ComPtr<ID3D12CommandQueue> exposed_queue;ComPtr<ID3D12Resource> exposed_resource;D3D12_COMMAND_QUEUE_DESC queue_description{};
    REQUIRE(SUCCEEDED(device->SetTexture(7,nullptr))&&SUCCEEDED(bridge->GetD3D12Device(IID_PPV_ARGS(&exposed_device)))
        &&SUCCEEDED(exposed_device->CreateCommandQueue(&queue_description,IID_PPV_ARGS(&exposed_queue)))
        &&SUCCEEDED(bridge->UnwrapUnderlyingResource(rendered_autogen.Get(),exposed_queue.Get(),IID_PPV_ARGS(&exposed_resource)))
        &&SUCCEEDED(bridge->ReturnUnderlyingResource(rendered_autogen.Get(),0,nullptr,nullptr))
        &&SUCCEEDED(device->SetTexture(7,rendered_autogen.Get()))&&sampled_draw(false,true)&&sampled_draw(false,true));
    REQUIRE(SUCCEEDED(device->SetTexture(7,nullptr))&&sampled_draw(false,true));
    REQUIRE(SUCCEEDED(device->SetTexture(7,noise.Get()))&&sampled_draw(false)&&sampled_draw(true));
    REQUIRE(SUCCEEDED(device->SetTexture(7,nullptr)));
    std::fprintf(stderr,"sampled texture history: original clipping/color exact; CPU writes/mips/sRGB/filter and rendered atlas clear/draw/copy reset; exposed atlas/null rejected\n");
    REQUIRE(SUCCEEDED(native_motion.Shutdown()));
    const auto alpha_code=Program(L"alpha-color.ps.bin"),alpha_assets=Program(L"alpha-native-assets.bin"),alpha_reference_code=Program(L"alpha-motion-reference.ps.bin");
    ComPtr<IDirect3DPixelShader9> alpha_shader,alpha_reference;
    REQUIRE(!alpha_code.empty()&&!alpha_assets.empty()&&!alpha_reference_code.empty()&&SUCCEEDED(device->CreatePixelShader(alpha_code.data(),&alpha_shader))
        &&SUCCEEDED(device->CreatePixelShader(alpha_reference_code.data(),&alpha_reference)));
    REQUIRE(SUCCEEDED(native_motion.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),alpha_assets.data(),alpha_assets.size()*4,motion_target.Get())));
    automatic_pixel=alpha_shader.Get();ComPtr<IDirect3DTexture9> atlas,atlas_before;ComPtr<IDirect3DSurface9> atlas_surface,atlas_before_surface;
    REQUIRE(device->CreateTexture(64,64,0,D3DUSAGE_RENDERTARGET|D3DUSAGE_AUTOGENMIPMAP,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&atlas,nullptr)==S_OK
        &&device->CreateTexture(64,64,0,D3DUSAGE_RENDERTARGET|D3DUSAGE_AUTOGENMIPMAP,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&atlas_before,nullptr)==S_OK);
    REQUIRE(SUCCEEDED(atlas->GetSurfaceLevel(0,&atlas_surface))&&SUCCEEDED(atlas_before->GetSurfaceLevel(0,&atlas_before_surface)));
    const auto paint=[&](bool rgb){for(LONG y=0;y<8;++y)for(LONG x=0;x<8;++x){const RECT rectangle{x*8,y*8,x*8+8,y*8+8};
        const DWORD a=((x+y)%3)?255u:0u;if(FAILED(device->ColorFill(atlas_surface.Get(),&rectangle,(a<<24)|(rgb?0x00d02030:0x0010b0c0))))return false;}return true;};
    const auto save_alpha=[&]{return SUCCEEDED(device->SetTexture(0,nullptr))&&SUCCEEDED(device->SetTexture(14,nullptr))
        &&SUCCEEDED(device->StretchRect(atlas_surface.Get(),nullptr,atlas_before_surface.Get(),nullptr,D3DTEXF_NONE));};
    REQUIRE(paint(false)&&save_alpha());
    for(UINT slot:{0u,14u})for(auto setting:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,D3DSAMP_MIPFILTER})REQUIRE(SUCCEEDED(device->SetSamplerState(slot,setting,D3DTEXF_POINT)));
    const auto restore_code=Program(L"alpha-restore.ps.bin");ComPtr<IDirect3DPixelShader9> restore_shader;
    REQUIRE(!restore_code.empty()&&SUCCEEDED(device->CreatePixelShader(restore_code.data(),&restore_shader))&&SUCCEEDED(device->SetTexture(15,noise.Get())));
    const std::pair<D3DSAMPLERSTATETYPE,DWORD> sentinel_states[]{{D3DSAMP_ADDRESSU,D3DTADDRESS_BORDER},{D3DSAMP_ADDRESSV,D3DTADDRESS_BORDER},
        {D3DSAMP_MINFILTER,D3DTEXF_LINEAR},{D3DSAMP_MAGFILTER,D3DTEXF_POINT},{D3DSAMP_MIPFILTER,D3DTEXF_LINEAR},
        {D3DSAMP_MIPMAPLODBIAS,0x3f800000},{D3DSAMP_BORDERCOLOR,0xff30a0c0},{D3DSAMP_SRGBTEXTURE,1}};
    for(const auto& setting:sentinel_states)REQUIRE(SUCCEEDED(device->SetSamplerState(15,setting.first,setting.second)));
    std::vector<DWORD> sentinel_pixels;
    const auto restored_alpha_state=[&]{ComPtr<IDirect3DBaseTexture9> saved;if(FAILED(device->GetTexture(15,&saved))||saved.Get()!=noise.Get())return false;
        for(const auto& setting:sentinel_states){DWORD value=0;if(FAILED(device->GetSamplerState(15,setting.first,&value))||value!=setting.second)return false;}
        if(!upload_bank(auto_a)||FAILED(device->SetVertexShader(vertex[0].Get()))||FAILED(device->SetPixelShader(restore_shader.Get()))
            ||FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,color.Get()))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
        const auto rendered=device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1);
#else
        const auto rendered=device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1);
#endif
        if(FAILED(rendered)||FAILED(device->EndScene()))return false;std::vector<DWORD> pixels;if(!Read(device.Get(),color.Get(),color_format,pixels))return false;
        if(sentinel_pixels.empty()){sentinel_pixels=pixels;return std::count_if(pixels.begin(),pixels.end(),[](DWORD p){return p!=0;})>100;}return pixels==sentinel_pixels;
    };
    REQUIRE(restored_alpha_state());
    const auto alpha_check=[&](UINT frame,const Bank& logical,const Bank& before,bool geometry_ready,bool material_ready,UINT epoch=10){
        if(FAILED(device->SetTexture(0,atlas.Get()))||FAILED(device->SetTexture(14,atlas_before.Get()))||!upload_bank(logical)
            ||FAILED(device->SetVertexShader(vertex[0].Get()))||FAILED(device->SetPixelShader(alpha_shader.Get()))
            ||FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,color.Get()))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
        const auto plain=device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1);
#else
        const auto plain=device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1);
#endif
        if(FAILED(plain)||FAILED(device->EndScene()))return false;std::vector<DWORD> original,preserved;
        if(!Read(device.Get(),color.Get(),color_format,original)||!auto_draw(frame,epoch,707,logical,logical)||!finish_auto(frame,epoch,true)
            ||!Read(device.Get(),color.Get(),color_format,preserved)||original!=preserved)return false;
        const V4 raster{32,-32,jx,jy},confidence{geometry_ready?1.f:0.f,0,0,0},material{material_ready?1.f:0.f,0,0,0};
        if(FAILED(device->SetVertexShaderConstantF(232,before[12].data(),4))||FAILED(device->SetVertexShaderConstantF(236,before[68].data(),4))
            ||FAILED(device->SetVertexShaderConstantF(240,before[80].data(),6))||FAILED(device->SetVertexShaderConstantF(246,before[43].data(),1))||FAILED(device->SetVertexShaderConstantF(247,before[63].data(),1))
            ||FAILED(device->SetPixelShaderConstantF(200,raster.data(),1))||FAILED(device->SetPixelShaderConstantF(201,confidence.data(),1))||FAILED(device->SetPixelShaderConstantF(202,material.data(),1))
            ||FAILED(device->SetVertexShader(vertex[2].Get()))||FAILED(device->SetPixelShader(alpha_reference.Get()))
            ||FAILED(device->SetRenderTarget(0,positions.Get()))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
        const auto reference_draw=device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,3,0,1);
#else
        const auto reference_draw=device->DrawPrimitive(D3DPT_TRIANGLELIST,0,1);
#endif
        if(FAILED(reference_draw)||FAILED(device->EndScene()))return false;std::vector<V4> expected;
        if(!Read(device.Get(),positions.Get(),D3DFMT_A32B32G32R32F,expected))return false;
        UINT eligible=0;for(size_t n=0;n<expected.size();++n){if(expected[n][3]>0)++eligible;for(UINT c=0;c<4;++c)if(!std::isfinite(automatic_pixels[n][c])||std::fabs(automatic_pixels[n][c]-expected[n][c])>.0002f){
            std::fprintf(stderr,"native alpha snapshot mismatch frame=%u pixel=%zu channel=%u actual=%.9g expected=%.9g\n",frame,n,c,automatic_pixels[n][c],expected[n][c]);return false;}}
        return (!geometry_ready||!material_ready||eligible>100)&&restored_alpha_state();
    };
    REQUIRE(alpha_check(10001,auto_a,auto_a,false,false));REQUIRE(paint(true)&&alpha_check(10002,auto_a,auto_a,true,true));
    REQUIRE(save_alpha());const RECT changed_alpha{24,24,32,40};REQUIRE(SUCCEEDED(device->SetTexture(0,nullptr))&&SUCCEEDED(device->ColorFill(atlas_surface.Get(),&changed_alpha,0xff804010)));
    REQUIRE(alpha_check(10003,auto_a,auto_a,true,true)&&save_alpha());
    const RECT late_alpha{32,24,40,40};REQUIRE(SUCCEEDED(device->SetTexture(0,nullptr))&&SUCCEEDED(device->ColorFill(atlas_surface.Get(),&late_alpha,0x00804010)));
    REQUIRE(alpha_check(10004,auto_a,auto_a,true,true)&&save_alpha());
    REQUIRE(alpha_check(10005,auto_b,auto_a,true,false)&&save_alpha());
    REQUIRE(alpha_check(10006,auto_b,auto_b,true,true));
    REQUIRE(alpha_check(10008,auto_b,auto_b,false,false));
    REQUIRE(save_alpha()&&alpha_check(10009,auto_b,auto_b,false,false,11)&&alpha_check(10010,auto_b,auto_b,true,true,11));
    REQUIRE(SUCCEEDED(device->SetTexture(0,nullptr))&&SUCCEEDED(bridge->UnwrapUnderlyingResource(atlas.Get(),exposed_queue.Get(),IID_PPV_ARGS(&exposed_resource)))
        &&SUCCEEDED(bridge->ReturnUnderlyingResource(atlas.Get(),0,nullptr,nullptr))&&alpha_check(10011,auto_b,auto_b,false,false,11));
    REQUIRE(SUCCEEDED(device->SetTexture(0,nullptr))&&SUCCEEDED(device->SetTexture(14,nullptr))&&SUCCEEDED(device->SetTexture(15,nullptr)));
    std::fprintf(stderr,"native alpha snapshots: RGB-only rewrite reused, local alpha and late writes matched independent image, UV changes gated, skipped frame/epoch reset/external exposure rejected; original color and saved sampler15 draw exact\n");
    std::fprintf(stderr,"native placement history: no application token, bones/wind/camera reference matched; moved placement/buffer version reset and ambiguous pose rejected\n");
    REQUIRE(SUCCEEDED(native_motion.Shutdown()));
    std::fprintf(stderr,"native driver motion: applied=%llu restored=%llu owner=%lu\n",native_stats.applied,native_stats.restored,native_stats.owner);
    std::printf("{\"native_driver_motion\":true,\"stale_geometry_rejected\":true,\"automatic_history_verified\":true,");
    std::printf("\"native_surface_history_verified\":true,");
    std::printf("\"ordered_history_publication\":true,");
    std::printf("\"pose_upload_reuse_verified\":true,");
    std::printf("\"streamed_pose_updates_verified\":true,");
    std::printf("\"unsupported_reasons_verified\":true,");
    std::printf("\"legacy_motion_packet_verified\":true,");
    std::printf("\"sampled_autogen_history_verified\":true,");
    std::printf("\"rendered_texture_history_verified\":true,");
    std::printf("\"native_alpha_snapshot_verified\":true,");
#ifdef S7_NATIVE_DRIVER_MOTION_INDEXED
    std::printf("\"instanced_motion_verified\":true,");
    std::printf("\"direct_pose_constants_verified\":true,");
    std::printf("\"instance_range_identity_verified\":true,");
#endif
#ifdef S7_NATIVE_DRIVER_MOTION_DEPTH_TARGET
    std::printf("\"reactive_mask_verified\":true,\"reactive_colour_unchanged\":true,\"reactive_cases\":%u,\"reactive_pixels\":%u,",reactive_cases,reactive_pixels);
    std::printf("\"zero_alpha_reactive_verified\":true,\"zero_alpha_cases\":%u,\"zero_alpha_recovered_pixels\":%u,",zero_cases,zero_pixels);
#endif
#else
    std::printf("{");
#endif
    std::printf("\"passed\":true,\"checks\":%u,\"synthetic_only\":true,\"current_image_unchanged\":true,\"previous_reference_matched\":true,\"bone_wind_rigid_perspective\":true,\"motion_pixels_matched\":true,\"static_jitter_excluded\":true,\"invalid_previous_rejected\":true,\"alpha_discard_preserved\":true,\"all_alpha_functions_preserved\":true,\"cases\":6,\"covered_pixels\":%u,\"motion_pixels\":%u,\"changed_previous_pixels\":%u,\"maximum_error\":%.9f,\"maximum_motion_error\":%.9f,\"maximum_static_motion\":%.9f}\n",checks,total_pixels,motion_pixels,changed_previous,maximum_error,maximum_motion_error,maximum_static_motion);
    device->SetTexture(D3DVERTEXTEXTURESAMPLER3,nullptr);device->SetVertexShader(nullptr);device->SetPixelShader(nullptr);previous.Reset();motion_target.Reset();positions.Reset();color.Reset();layout.Reset();
    REQUIRE(SUCCEEDED(bindings.Shutdown()));
    for(auto& item:vertex)item.Reset();for(auto& item:pixel)item.Reset();device.Reset();bridge.Reset();wrapped.Reset();api.Reset();DestroyWindow(window);return 0;
}

#include "on12_reconstruction_depth_pass.h"
#include "on12_reconstruction_depth_cases.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <climits>
#include <thread>
#include <limits>
#include <d3d12sdklayers.h>
using Microsoft::WRL::ComPtr;
using namespace On12Graphics::Reconstruction;
namespace {
unsigned checks=0;double maximum_error=0;unsigned covered_pixels=0;
bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"reconstruction depth GPU check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
std::vector<unsigned char> Read(const wchar_t* path){FILE* file=nullptr;if(_wfopen_s(&file,path,L"rb")||!file)return{};
    std::fseek(file,0,SEEK_END);const long length=std::ftell(file);std::rewind(file);std::vector<unsigned char> bytes;
    if(length>0&&length<2*1024*1024){bytes.resize(static_cast<size_t>(length));if(std::fread(bytes.data(),1,bytes.size(),file)!=bytes.size())bytes.clear();}std::fclose(file);return bytes;}
D3D12_HEAP_PROPERTIES Heap(D3D12_HEAP_TYPE type){D3D12_HEAP_PROPERTIES p{};p.Type=type;p.CreationNodeMask=p.VisibleNodeMask=1;return p;}
D3D12_RESOURCE_DESC Buffer(UINT64 size){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;return d;}
D3D12_RESOURCE_DESC Texture(DXGI_FORMAT format){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=64;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=format;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;return d;}
void Barrier(ID3D12GraphicsCommandList* list,ID3D12Resource* resource,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};list->ResourceBarrier(1,&b);}
int ReferencePipeline(ID3D12Device* device,ID3D12RootSignature** signature,ID3D12PipelineState** state){
    D3D12_ROOT_PARAMETER root{};root.ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;root.Constants={0,0,32};root.ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_ROOT_SIGNATURE_DESC desc{};desc.NumParameters=1;desc.pParameters=&root;ComPtr<ID3DBlob> blob,error;
    REQUIRE(SUCCEEDED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error))&&SUCCEEDED(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(signature))));
    const auto vs=Read(L"reference-vs.bin"),ps=Read(L"reference-ps.bin");REQUIRE(!vs.empty()&&!ps.empty());D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature=*signature;p.VS={vs.data(),vs.size()};p.PS={ps.data(),ps.size()};p.SampleMask=UINT_MAX;
    for(auto& blend:p.BlendState.RenderTarget){blend.SrcBlend=blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlend=blend.DestBlendAlpha=D3D12_BLEND_ZERO;
        blend.BlendOp=blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;blend.LogicOp=D3D12_LOGIC_OP_NOOP;blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;}
    p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;p.RasterizerState.DepthClipEnable=TRUE;
    p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;
    p.DepthStencilState.StencilReadMask=p.DepthStencilState.StencilWriteMask=255;
    p.DepthStencilState.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_COMPARISON_FUNC_ALWAYS};p.DepthStencilState.BackFace=p.DepthStencilState.FrontFace;
    p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;p.NumRenderTargets=2;p.RTVFormats[0]=p.RTVFormats[1]=DXGI_FORMAT_R32_FLOAT;p.SampleDesc.Count=1;
    REQUIRE(SUCCEEDED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(state))));return 0;
}
struct Case {DepthFixture::Matrix matrix;float scale=0;};
int Run(ID3D12Device* device,DepthPass& pass,ID3D12RootSignature* signature,ID3D12PipelineState* reference,const Case& test,unsigned ordinal){
    DepthProjection projection;REQUIRE(BuildDepth(test.matrix,test.scale,64,64,projection));const auto& p=projection.parameters;
    struct Constants{DepthFixture::Matrix matrix;std::array<std::array<float,4>,3> world;std::array<float,4> depth;};static_assert(sizeof(Constants)==128,"Reference constants ABI");
    Constants constants{};constants.matrix=test.matrix;constants.depth[0]=test.scale;
    const double distance=projection.near_plane*4;const double ndc[3][3]{{-.9,-.8,1},{0,.9,1.4},{.9,-.8,2}};
    for(unsigned n=0;n<3;++n)REQUIRE(DepthFixture::World(test.matrix,ndc[n][0]*distance*ndc[n][2],ndc[n][1]*distance*ndc[n][2],distance*ndc[n][2],constants.world[n]));
    ComPtr<ID3D12CommandQueue> queue;D3D12_COMMAND_QUEUE_DESC q{};REQUIRE(SUCCEEDED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;
    REQUIRE(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)))&&SUCCEEDED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list))));
    ComPtr<ID3D12QueryHeap> query;D3D12_QUERY_HEAP_DESC query_desc{};query_desc.Type=D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS;query_desc.Count=1;
    REQUIRE(SUCCEEDED(device->CreateQueryHeap(&query_desc,IID_PPV_ARGS(&query))));ComPtr<ID3D12Resource> query_readback;const auto query_heap=Heap(D3D12_HEAP_TYPE_READBACK);const auto query_buffer=Buffer(sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS));
    REQUIRE(SUCCEEDED(device->CreateCommittedResource(&query_heap,D3D12_HEAP_FLAG_NONE,&query_buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&query_readback))));
    D3D12_DESCRIPTOR_HEAP_DESC rd{};rd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rd.NumDescriptors=4;ComPtr<ID3D12DescriptorHeap> rtv;
    REQUIRE(SUCCEEDED(device->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&rtv))));const auto step=device->GetDescriptorHandleIncrementSize(rd.Type);
    D3D12_DESCRIPTOR_HEAP_DESC sd{};sd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;sd.NumDescriptors=1;sd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> srv;REQUIRE(SUCCEEDED(device->CreateDescriptorHeap(&sd,IID_PPV_ARGS(&srv))));
    std::array<ComPtr<ID3D12Resource>,4> textures,readback;std::array<D3D12_CPU_DESCRIPTOR_HANDLE,4> handles{};std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT,4> footprints{};
    for(unsigned n=0;n<4;++n){const auto d=Texture(n==3?DXGI_FORMAT_R8_UNORM:DXGI_FORMAT_R32_FLOAT);auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);
        REQUIRE(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&textures[n]))));
        handles[n]=rtv->GetCPUDescriptorHandleForHeapStart();handles[n].ptr+=static_cast<SIZE_T>(n)*step;device->CreateRenderTargetView(textures[n].Get(),nullptr,handles[n]);
        UINT64 bytes=0;device->GetCopyableFootprints(&d,0,1,0,&footprints[n],nullptr,nullptr,&bytes);const auto buffer=Buffer(bytes);heap=Heap(D3D12_HEAP_TYPE_READBACK);
        REQUIRE(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback[n]))));}
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=DXGI_FORMAT_R32_FLOAT;view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;view.Texture2D.MipLevels=1;
    device->CreateShaderResourceView(textures[0].Get(),&view,srv->GetCPUDescriptorHandleForHeapStart());
    const float clear[]{0,0,0,0};list->ClearRenderTargetView(handles[0],clear,0,nullptr);list->ClearRenderTargetView(handles[1],clear,0,nullptr);
    D3D12_VIEWPORT vp{0,0,64,64,0,1};D3D12_RECT sc{0,0,64,64};list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
    list->SetPipelineState(reference);list->SetGraphicsRootSignature(signature);list->SetGraphicsRoot32BitConstants(0,32,&constants,0);list->OMSetRenderTargets(2,handles.data(),FALSE,nullptr);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->BeginQuery(query.Get(),D3D12_QUERY_TYPE_PIPELINE_STATISTICS,0);list->DrawInstanced(3,1,0,0);list->EndQuery(query.Get(),D3D12_QUERY_TYPE_PIPELINE_STATISTICS,0);
    list->ResolveQueryData(query.Get(),D3D12_QUERY_TYPE_PIPELINE_STATISTICS,0,1,query_readback.Get(),0);
    // The first raster row is outside the reference triangle. Inject malformed
    // source values there so the shader must return finite far depth + mask 0.
    const float invalid_depth[]{0,1,-1,(std::numeric_limits<float>::quiet_NaN)(),(std::numeric_limits<float>::infinity)(),
        -(std::numeric_limits<float>::infinity)(),static_cast<float>(projection.near_plane*.1/p.scale),static_cast<float>(projection.near_plane*.01/p.scale)};
    ComPtr<ID3D12Resource> invalid_upload;const auto upload_heap=Heap(D3D12_HEAP_TYPE_UPLOAD);const auto upload_desc=Buffer(256);
    REQUIRE(SUCCEEDED(device->CreateCommittedResource(&upload_heap,D3D12_HEAP_FLAG_NONE,&upload_desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&invalid_upload))));
    void* invalid_mapped=nullptr;D3D12_RANGE empty{};REQUIRE(SUCCEEDED(invalid_upload->Map(0,&empty,&invalid_mapped)));
    std::memcpy(invalid_mapped,invalid_depth,sizeof(invalid_depth));invalid_upload->Unmap(0,nullptr);
    Barrier(list.Get(),textures[0].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION bad_from{};bad_from.pResource=invalid_upload.Get();bad_from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;bad_from.PlacedFootprint.Footprint={DXGI_FORMAT_R32_FLOAT,8,1,1,256};
    D3D12_TEXTURE_COPY_LOCATION bad_to{};bad_to.pResource=textures[0].Get();bad_to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&bad_to,0,0,0,&bad_from,nullptr);
    Barrier(list.Get(),textures[0].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2> output{handles[2],handles[3]};auto invalid=p;invalid.reserved=1;
    REQUIRE(pass.Record(list.Get(),srv.Get(),output,invalid)==E_INVALIDARG);
    HRESULT wrong_owner=S_OK;std::thread foreign([&]{wrong_owner=pass.Record(list.Get(),srv.Get(),output,p);});foreign.join();REQUIRE(wrong_owner==RPC_E_WRONG_THREAD);
    REQUIRE(SUCCEEDED(pass.Record(list.Get(),srv.Get(),output,p)));
    for(unsigned n=0;n<4;++n){Barrier(list.Get(),textures[n].Get(),n?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from{};from.pResource=textures[n].Get();from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION to{};to.pResource=readback[n].Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;to.PlacedFootprint=footprints[n];list->CopyTextureRegion(&to,0,0,0,&from,nullptr);}
    REQUIRE(SUCCEEDED(list->Close()));ID3D12CommandList* commands[]{list.Get()};queue->ExecuteCommandLists(1,commands);
    ComPtr<ID3D12Fence> fence;REQUIRE(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))&&SUCCEEDED(queue->Signal(fence.Get(),1)));
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);REQUIRE(event);REQUIRE(SUCCEEDED(fence->SetEventOnCompletion(1,event)));const auto wait=WaitForSingleObject(event,10000);CloseHandle(event);REQUIRE(wait==WAIT_OBJECT_0);
    std::array<std::vector<float>,3> pixels;std::vector<unsigned char> mask(4096);
    for(unsigned n=0;n<4;++n){void* mapped=nullptr;REQUIRE(SUCCEEDED(readback[n]->Map(0,nullptr,&mapped)));if(n<3)pixels[n].resize(4096);
        for(UINT y=0;y<64;++y){const auto* row=static_cast<const unsigned char*>(mapped)+footprints[n].Offset+y*footprints[n].Footprint.RowPitch;
            if(n==3)std::memcpy(mask.data()+y*64,row,64);else std::memcpy(pixels[n].data()+y*64,row,64*4);}readback[n]->Unmap(0,nullptr);}
    unsigned covered=0;for(unsigned i=0;i<4096;++i){REQUIRE(std::isfinite(pixels[2][i])&&pixels[2][i]>=0&&pixels[2][i]<=1);
        if(i>=8&&pixels[0][i]>0){++covered;const auto error=std::fabs(static_cast<double>(pixels[1][i])-pixels[2][i]);maximum_error=(std::max)(maximum_error,error);
            if(error>2e-5)std::fprintf(stderr,"depth raster mismatch case=%u pixel=%u expected=%.9g actual=%.9g error=%.9g\n",ordinal,i,pixels[1][i],pixels[2][i],error);
            REQUIRE(mask[i]==255&&error<=2e-5);}else REQUIRE(mask[i]==0&&pixels[2][i]==p.clear);}
    if(covered<=1000){const auto range=std::minmax_element(pixels[0].begin()+8,pixels[0].end());
        std::fprintf(stderr,"depth coverage case=%u pixels=%u source_min=%.9g source_max=%.9g scale=%.9g near=%.9g a=%.9g b=%.9g\n",ordinal,covered,*range.first,*range.second,p.scale,projection.near_plane,p.a,p.b);
        for(const auto& world:constants.world){const auto clip=DepthFixture::Clip(test.matrix,world);std::fprintf(stderr,"reference clip=%.9g %.9g %.9g %.9g\n",clip[0],clip[1],clip[2],clip[3]);}
        void* stats_data=nullptr;if(SUCCEEDED(query_readback->Map(0,nullptr,&stats_data))){D3D12_QUERY_DATA_PIPELINE_STATISTICS stats{};std::memcpy(&stats,stats_data,sizeof(stats));query_readback->Unmap(0,nullptr);
            std::fprintf(stderr,"reference stats vertices=%llu primitives=%llu vs=%llu clip_in=%llu clip_out=%llu ps=%llu\n",stats.IAVertices,stats.IAPrimitives,stats.VSInvocations,stats.CInvocations,stats.CPrimitives,stats.PSInvocations);}
        const auto zr=std::minmax_element(pixels[1].begin(),pixels[1].end());std::fprintf(stderr,"reference device range %.9g %.9g\n",*zr.first,*zr.second);
        ComPtr<ID3D12InfoQueue> info;if(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&info))))for(UINT64 n=0;n<(std::min)(info->GetNumStoredMessages(),UINT64{16});++n){SIZE_T bytes=0;info->GetMessage(n,nullptr,&bytes);std::vector<unsigned char> storage(bytes);
            auto* message=reinterpret_cast<D3D12_MESSAGE*>(storage.data());if(SUCCEEDED(info->GetMessage(n,message,&bytes)))std::fprintf(stderr,"D3D12: %s\n",message->pDescription);}}
    REQUIRE(covered>1000);covered_pixels+=covered;return 0;
}
}
int wmain(int argc,wchar_t** argv){
    if((argc!=2&&argc!=3)||wcscmp(argv[1],L"--gpu"))return 2;
    std::vector<Case> cases;for(bool reversed:{false,true})for(bool infinite:{false,true})for(double near_z:{.1,100.})for(double yaw:{0.,.6})
        cases.push_back({DepthFixture::Camera(near_z,near_z*10000,reversed,infinite,yaw,.003,near_z*30),static_cast<float>(near_z*20000)});
    bool actual_camera=false;if(argc==3){const auto bytes=Read(argv[2]);REQUIRE(bytes.size()==68);Case test;std::memcpy(test.matrix.data(),bytes.data(),64);std::memcpy(&test.scale,bytes.data()+64,4);cases.push_back(test);actual_camera=true;}
    const auto vs=Read(L"depth-vs.bin"),ps=Read(L"depth-ps.bin");REQUIRE(!vs.empty()&&!ps.empty());ComPtr<ID3D12Device> device;
    ComPtr<ID3D12Debug> debug;if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))debug->EnableDebugLayer();
    REQUIRE(SUCCEEDED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))));DepthPass pass;REQUIRE(SUCCEEDED(pass.Initialize(device.Get(),vs.data(),vs.size(),ps.data(),ps.size())));
    ComPtr<ID3D12RootSignature> signature;ComPtr<ID3D12PipelineState> reference;REQUIRE(ReferencePipeline(device.Get(),&signature,&reference)==0);
    for(unsigned n=0;n<cases.size();++n)REQUIRE(Run(device.Get(),pass,signature.Get(),reference.Get(),cases[n],n)==0);
    std::printf("{\"passed\":true,\"checks\":%u,\"synthetic_only\":true,\"x64\":%s,\"cases\":%zu,\"covered_pixels\":%u,\"raster_depth_reference\":true,\"invalid_depth_inputs_rejected\":true,\"actual_camera\":%s,\"maximum_error\":%.9g,\"sdk_executed\":false}\n",checks,sizeof(void*)==8?"true":"false",cases.size(),covered_pixels,actual_camera?"true":"false",maximum_error);return 0;
}

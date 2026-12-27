// x64 probe: AMD FSR frame generation swap chain on a window owned by another
// (x86) process. Renders a horizontally moving bar with matching motion
// vectors and depth, presents through the FFX frame-generation swap chain and
// reports the provider and the real present count (DXGI frame statistics).
// Usage: fg_swapchain_probe.exe <hwnd> <frames> <loader-path> [nofg] [luid=<adapter>]
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#pragma warning(push,0)
#include <api/include/ffx_api.h>
#include <api/include/ffx_api_types.h>
#include <api/include/dx12/ffx_api_dx12.h>
#include <framegeneration/include/ffx_framegeneration.h>
#include <framegeneration/include/dx12/ffx_api_framegeneration_dx12.h>
#pragma warning(pop)
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"user32.lib")
using Microsoft::WRL::ComPtr;
namespace {
PfnFfxCreateContext Create;PfnFfxDestroyContext Destroy;PfnFfxConfigure Configure;PfnFfxQuery Query;PfnFfxDispatch Dispatch;
ffxReturnCode_t Generate(ffxDispatchDescFrameGeneration* params,void* context){return Dispatch(reinterpret_cast<ffxContext*>(context),&params->header);}
constexpr UINT W=640,H=360;
}
int wmain(int argc,wchar_t** argv){
    if(argc<4)return 2;HWND window=reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argv[1],nullptr,10)));
    const unsigned frames=static_cast<unsigned>(_wtoi(argv[2]));bool fg=true;unsigned long long luid=0;
    for(int n=4;n<argc;++n){if(!wcscmp(argv[n],L"nofg"))fg=false;else if(!wcsncmp(argv[n],L"luid=",5))luid=_wcstoui64(argv[n]+5,nullptr,10);else return 2;}
    HMODULE loader=LoadLibraryExW(argv[3],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);if(!loader){std::printf("{\"error\":\"loader\"}\n");return 3;}
    Create=reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(loader,"ffxCreateContext"));Destroy=reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(loader,"ffxDestroyContext"));
    Configure=reinterpret_cast<PfnFfxConfigure>(GetProcAddress(loader,"ffxConfigure"));Query=reinterpret_cast<PfnFfxQuery>(GetProcAddress(loader,"ffxQuery"));Dispatch=reinterpret_cast<PfnFfxDispatch>(GetProcAddress(loader,"ffxDispatch"));
    if(!Create||!Destroy||!Configure||!Query||!Dispatch)return 4;
    ComPtr<IDXGIFactory4> factory;ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;
    if(FAILED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))))return 5;ComPtr<IDXGIAdapter> adapter;
    if(luid&&FAILED(factory->EnumAdapterByLuid(LUID{static_cast<DWORD>(luid),static_cast<LONG>(luid>>32)},IID_PPV_ARGS(&adapter))))return 5;
    if(FAILED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device))))return 5;
    D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;if(FAILED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))))return 6;
    // Frame-generation swap chain for the foreign window.
    DXGI_SWAP_CHAIN_DESC1 d{};d.Width=W;d.Height=H;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=3;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.Flags=DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    ComPtr<IDXGISwapChain4> swap;ffxContext swap_context=nullptr;
    ffxCreateContextDescFrameGenerationSwapChainForHwndDX12 sc{};sc.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12;
    IDXGISwapChain4* raw_swap=nullptr;sc.swapchain=&raw_swap;sc.hwnd=window;sc.desc=&d;sc.fullscreenDesc=nullptr;sc.dxgiFactory=factory.Get();sc.gameQueue=queue.Get();
    ffxCreateContextDescFrameGenerationSwapChainVersionDX12 scv{};scv.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_DX12;scv.version=FFX_FRAMEGENERATION_SWAPCHAIN_DX12_VERSION;sc.header.pNext=&scv.header;
    const ffxReturnCode_t swap_result=Create(&swap_context,&sc.header,nullptr);swap.Attach(raw_swap);
    if(swap_result!=FFX_API_RETURN_OK||!swap){std::printf("{\"swapchain_result\":%u}\n",swap_result);return 7;}
    ffxQueryGetProviderVersion swap_version{};swap_version.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;Query(&swap_context,&swap_version.header);
    // Frame-generation context.
    ffxContext fg_context=nullptr;ffxCreateContextDescFrameGeneration c{};c.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;c.flags=0;c.displaySize={W,H};c.maxRenderSize={W,H};c.backBufferFormat=FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
    ffxCreateBackendDX12Desc b{};b.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;b.device=device.Get();c.header.pNext=&b.header;
    ffxCreateContextDescFrameGenerationVersion cv{};cv.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;cv.version=FFX_FRAMEGENERATION_VERSION;b.header.pNext=&cv.header;
    const ffxReturnCode_t fg_result=Create(&fg_context,&c.header,nullptr);
    ffxQueryGetProviderVersion fg_version{};fg_version.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;if(fg_context)Query(&fg_context,&fg_version.header);
    if(fg_result!=FFX_API_RETURN_OK){std::printf("{\"fg_result\":%u}\n",fg_result);return 8;}
    // Render resources: back buffers (RTV), depth (R32F) and motion vectors (R16G16F).
    ComPtr<ID3D12DescriptorHeap> rtv_heap;D3D12_DESCRIPTOR_HEAP_DESC h{};h.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;h.NumDescriptors=5;device->CreateDescriptorHeap(&h,IID_PPV_ARGS(&rtv_heap));
    const UINT step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);auto rtv=[&](UINT n){auto x=rtv_heap->GetCPUDescriptorHandleForHeapStart();x.ptr+=n*step;return x;};
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;ComPtr<ID3D12Resource> depth,motion;
    auto target=[&](DXGI_FORMAT format,ComPtr<ID3D12Resource>& out,UINT slot){D3D12_RESOURCE_DESC r{};r.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;r.Width=W;r.Height=H;r.DepthOrArraySize=1;r.MipLevels=1;r.Format=format;r.SampleDesc.Count=1;r.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv2{};cv2.Format=format;device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,D3D12_RESOURCE_STATE_RENDER_TARGET,&cv2,IID_PPV_ARGS(&out));device->CreateRenderTargetView(out.Get(),nullptr,rtv(slot));};
    target(DXGI_FORMAT_R32_FLOAT,depth,3);target(DXGI_FORMAT_R16G16_FLOAT,motion,4);
    ComPtr<ID3D12CommandAllocator> allocator[3];ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;UINT64 fence_value=0,allocator_value[3]{};HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    for(auto& a:allocator)device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&a));
    device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator[0].Get(),nullptr,IID_PPV_ARGS(&list));list->Close();device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence));
    // Configure frame generation on the swap chain.
    ffxConfigureDescFrameGeneration cfg{};cfg.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;cfg.swapChain=swap.Get();cfg.frameGenerationCallback=Generate;cfg.frameGenerationCallbackUserContext=&fg_context;
    cfg.frameGenerationEnabled=fg;cfg.allowAsyncWorkloads=false;cfg.generationRect={0,0,static_cast<int>(W),static_cast<int>(H)};
    ffxReturnCode_t configure_result=FFX_API_RETURN_OK,prepare_result=FFX_API_RETURN_OK;HRESULT present_hr=S_OK;
    const float speed=4.f;  // pixels per rendered frame
    LARGE_INTEGER qpf{},t0{},t1{};QueryPerformanceFrequency(&qpf);UINT stats_first=0;DXGI_FRAME_STATISTICS first_stats{},last_stats{};
    for(unsigned f=0;f<frames&&SUCCEEDED(present_hr);++f){
        cfg.frameID=f+1;configure_result=Configure(&fg_context,&cfg.header);if(configure_result!=FFX_API_RETURN_OK)break;
        const UINT slot=f%3;if(fence->GetCompletedValue()<allocator_value[slot]){fence->SetEventOnCompletion(allocator_value[slot],event);WaitForSingleObject(event,1000);}
        allocator[slot]->Reset();list->Reset(allocator[slot].Get(),nullptr);
        const UINT index=swap->GetCurrentBackBufferIndex();ComPtr<ID3D12Resource> back;swap->GetBuffer(index,IID_PPV_ARGS(&back));device->CreateRenderTargetView(back.Get(),nullptr,rtv(index));
        D3D12_RESOURCE_BARRIER br{};br.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;br.Transition.pResource=back.Get();br.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;br.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;list->ResourceBarrier(1,&br);
        const float bg[4]{.1f,.12f,.2f,1},bar[4]{.95f,.8f,.2f,1};list->ClearRenderTargetView(rtv(index),bg,0,nullptr);
        const LONG x=static_cast<LONG>(static_cast<unsigned>(f*speed)%(W-60));D3D12_RECT bar_rect{x,100,x+60,260};list->ClearRenderTargetView(rtv(index),bar,1,&bar_rect);
        const float far_depth[4]{0,0,0,0},bar_depth[4]{.5f,0,0,0};list->ClearRenderTargetView(rtv(3),far_depth,0,nullptr);list->ClearRenderTargetView(rtv(3),bar_depth,1,&bar_rect);
        // Motion vectors point to the previous position, in UV units (scale = render size).
        const float still[4]{0,0,0,0},moving[4]{-speed/W,0,0,0};list->ClearRenderTargetView(rtv(4),still,0,nullptr);list->ClearRenderTargetView(rtv(4),moving,1,&bar_rect);
        D3D12_RESOURCE_BARRIER inputs[2]{};for(int n=0;n<2;++n){inputs[n].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;inputs[n].Transition.pResource=n?motion.Get():depth.Get();inputs[n].Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET;inputs[n].Transition.StateAfter=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;}
        list->ResourceBarrier(2,inputs);
        ffxDispatchDescFrameGenerationPrepareV2 p{};p.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;p.frameID=f+1;p.commandList=list.Get();p.renderSize={W,H};p.jitterOffset={0,0};p.motionVectorScale={static_cast<float>(W),static_cast<float>(H)};
        p.frameTimeDelta=16.7f;p.reset=f==0;p.cameraNear=1.f;p.cameraFar=1000.f;p.cameraFovAngleVertical=1.f;p.viewSpaceToMetersFactor=1.f;
        p.depth=ffxApiGetResourceDX12(depth.Get(),FFX_API_RESOURCE_STATE_COMPUTE_READ);p.motionVectors=ffxApiGetResourceDX12(motion.Get(),FFX_API_RESOURCE_STATE_COMPUTE_READ);
        p.cameraUp[1]=1;p.cameraRight[0]=1;p.cameraForward[2]=1;
        prepare_result=Dispatch(&fg_context,&p.header);
        for(auto& i:inputs)std::swap(i.Transition.StateBefore,i.Transition.StateAfter);list->ResourceBarrier(2,inputs);
        br.Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET;br.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;list->ResourceBarrier(1,&br);list->Close();
        ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);queue->Signal(fence.Get(),++fence_value);allocator_value[slot]=fence_value;
        if(f==60){QueryPerformanceCounter(&t0);swap->GetFrameStatistics(&first_stats);stats_first=1;}
        present_hr=swap->Present(1,0);
        if(prepare_result!=FFX_API_RETURN_OK)break;
    }
    QueryPerformanceCounter(&t1);const HRESULT stats_hr=swap->GetFrameStatistics(&last_stats);
    fence->SetEventOnCompletion(fence_value,event);WaitForSingleObject(event,2000);
    const double seconds=stats_first?static_cast<double>(t1.QuadPart-t0.QuadPart)/qpf.QuadPart:0;
    std::printf("{\"swapchain_provider\":\"%s\",\"fg_provider\":\"%s\",\"configure\":%u,\"prepare\":%u,\"present\":\"0x%08lx\",\"stats\":\"0x%08lx\",\"real_presents\":%u,\"seconds\":%.3f,\"rendered\":%u,\"fg\":%s}\n",
        swap_version.versionName?swap_version.versionName:"?",fg_version.versionName?fg_version.versionName:"?",configure_result,prepare_result,static_cast<unsigned long>(present_hr),static_cast<unsigned long>(stats_hr),
        last_stats.PresentCount-first_stats.PresentCount,seconds,frames>60?frames-61:0,fg?"true":"false");
    cfg.frameGenerationEnabled=false;cfg.frameID=frames+1;Configure(&fg_context,&cfg.header);
    Destroy(&fg_context,nullptr);swap.Reset();Destroy(&swap_context,nullptr);CloseHandle(event);return 0;
}

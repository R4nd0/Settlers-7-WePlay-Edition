// x64 presenter for the cross-process present probe: creates a D3D12 flip
// swap chain for a window owned by another (x86) process and presents solid
// colours. Usage: fg_present_probe.exe <hwnd> <frames> <rgb-hex>
// Prints one JSON line with the HRESULTs of each step.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"user32.lib")
using Microsoft::WRL::ComPtr;
int wmain(int argc,wchar_t** argv){
    if(argc<4)return 2;HWND window=reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argv[1],nullptr,10)));
    const unsigned frames=static_cast<unsigned>(_wtoi(argv[2]));const unsigned rgb=static_cast<unsigned>(wcstoul(argv[3],nullptr,16));
    DWORD owner=0;GetWindowThreadProcessId(window,&owner);
    ComPtr<IDXGIFactory4> factory;ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;ComPtr<IDXGISwapChain1> swap1;ComPtr<IDXGISwapChain3> swap;
    HRESULT factory_hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&factory));HRESULT device_hr=E_FAIL,queue_hr=E_FAIL,swap_hr=E_FAIL,present_hr=E_FAIL;
    if(SUCCEEDED(factory_hr))device_hr=D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device));
    D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    if(SUCCEEDED(device_hr))queue_hr=device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue));
    DXGI_SWAP_CHAIN_DESC1 d{};d.Width=640;d.Height=360;d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=2;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if(SUCCEEDED(queue_hr))swap_hr=factory->CreateSwapChainForHwnd(queue.Get(),window,&d,nullptr,nullptr,&swap1);
    unsigned presented=0;
    if(SUCCEEDED(swap_hr)&&SUCCEEDED(swap1.As(&swap))){
        ComPtr<ID3D12DescriptorHeap> heap;D3D12_DESCRIPTOR_HEAP_DESC h{};h.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;h.NumDescriptors=2;device->CreateDescriptorHeap(&h,IID_PPV_ARGS(&heap));
        const UINT step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);ComPtr<ID3D12Resource> buffers[2];
        for(UINT n=0;n<2;++n){swap->GetBuffer(n,IID_PPV_ARGS(&buffers[n]));D3D12_CPU_DESCRIPTOR_HANDLE rtv=heap->GetCPUDescriptorHandleForHeapStart();rtv.ptr+=n*step;device->CreateRenderTargetView(buffers[n].Get(),nullptr,rtv);}
        ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;UINT64 value=0;HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator));device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list));list->Close();
        device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence));
        const float colour[4]{((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f,1};
        present_hr=S_OK;
        for(unsigned f=0;f<frames&&SUCCEEDED(present_hr);++f){const UINT index=swap->GetCurrentBackBufferIndex();
            allocator->Reset();list->Reset(allocator.Get(),nullptr);
            D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition.pResource=buffers[index].Get();b.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;b.Transition.Subresource=0;
            list->ResourceBarrier(1,&b);D3D12_CPU_DESCRIPTOR_HANDLE rtv=heap->GetCPUDescriptorHandleForHeapStart();rtv.ptr+=index*step;
            const float shade=(f&1)?1.f:.98f;const float c[4]{colour[0]*shade,colour[1]*shade,colour[2]*shade,1};list->ClearRenderTargetView(rtv,c,0,nullptr);
            b.Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET;b.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;list->ResourceBarrier(1,&b);list->Close();
            ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);present_hr=swap->Present(1,0);if(SUCCEEDED(present_hr))++presented;
            queue->Signal(fence.Get(),++value);fence->SetEventOnCompletion(value,event);WaitForSingleObject(event,1000);}
        CloseHandle(event);}
    std::printf("{\"owner_pid\":%lu,\"self_pid\":%lu,\"factory\":\"0x%08lx\",\"device\":\"0x%08lx\",\"queue\":\"0x%08lx\",\"swapchain\":\"0x%08lx\",\"present\":\"0x%08lx\",\"presented\":%u}\n",
        owner,GetCurrentProcessId(),static_cast<unsigned long>(factory_hr),static_cast<unsigned long>(device_hr),static_cast<unsigned long>(queue_hr),static_cast<unsigned long>(swap_hr),static_cast<unsigned long>(present_hr),presented);
    return SUCCEEDED(present_hr)?0:1;
}

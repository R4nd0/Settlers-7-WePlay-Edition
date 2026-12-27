// x86 window owner for the cross-process present probe (stands in for the
// 32-bit game). Usage: fg_present_probe_window.exe <seconds> [own]
// Prints "hwnd=<decimal>" once the window is visible. With "own" it also
// creates its own D3D11 flip-model swap chain on the window and keeps
// presenting red into it (like the game). With "child" the printed handle is
// an input-transparent child window that covers the client area.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"user32.lib")
using Microsoft::WRL::ComPtr;
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){if(m==WM_DESTROY){PostQuitMessage(0);return 0;}return DefWindowProcW(h,m,w,l);}
static LRESULT CALLBACK ChildProc(HWND h,UINT m,WPARAM w,LPARAM l){if(m==WM_NCHITTEST)return HTTRANSPARENT;if(m==WM_ERASEBKGND)return 1;return DefWindowProcW(h,m,w,l);}
int wmain(int argc,wchar_t** argv){
    const int seconds=argc>1?_wtoi(argv[1]):20;bool own=false,child=false,block=false;for(int n=2;n<argc;++n){if(!wcscmp(argv[n],L"own"))own=true;if(!wcscmp(argv[n],L"child"))child=true;if(!wcscmp(argv[n],L"block"))block=true;}
    WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"FgPresentProbe";c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&c))return 2;
    RECT r{0,0,640,360};AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    HWND window=CreateWindowExW(WS_EX_TOPMOST,c.lpszClassName,L"FG present probe",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,40,r.right-r.left,r.bottom-r.top,nullptr,nullptr,c.hInstance,nullptr);
    if(!window)return 3;
    HWND target=window;
    if(child){WNDCLASSW k{};k.lpfnWndProc=ChildProc;k.hInstance=c.hInstance;k.lpszClassName=L"FgPresentProbeChild";if(!RegisterClassW(&k))return 4;
        target=CreateWindowExW(WS_EX_NOPARENTNOTIFY,k.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_DISABLED,0,0,640,360,window,nullptr,c.hInstance,nullptr);if(!target)return 5;}
    ComPtr<ID3D11Device> device;ComPtr<IDXGISwapChain1> swap;HRESULT own_hr=S_FALSE;
    if(own){own_hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,nullptr);
        ComPtr<IDXGIDevice> dxgi;ComPtr<IDXGIAdapter> adapter;ComPtr<IDXGIFactory2> factory;
        if(SUCCEEDED(own_hr))own_hr=device.As(&dxgi);if(SUCCEEDED(own_hr))own_hr=dxgi->GetAdapter(&adapter);if(SUCCEEDED(own_hr))own_hr=adapter->GetParent(IID_PPV_ARGS(&factory));
        DXGI_SWAP_CHAIN_DESC1 d{};d.Width=640;d.Height=360;d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=2;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if(SUCCEEDED(own_hr))own_hr=factory->CreateSwapChainForHwnd(device.Get(),window,&d,nullptr,nullptr,&swap);
        if(SUCCEEDED(own_hr))own_hr=swap->Present(0,0);}
    ComPtr<ID3D11DeviceContext> context;ComPtr<ID3D11RenderTargetView> view;
    if(own&&SUCCEEDED(own_hr)){device->GetImmediateContext(&context);ComPtr<ID3D11Texture2D> back;swap->GetBuffer(0,IID_PPV_ARGS(&back));device->CreateRenderTargetView(back.Get(),nullptr,&view);}
    std::printf("hwnd=%llu own_hr=0x%08lx\n",static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(target)),static_cast<unsigned long>(own_hr));std::fflush(stdout);MSG m0{};
    // "block": the owner answers no window message, like a game thread that waits for the worker.
    if(block){while(PeekMessageW(&m0,nullptr,0,0,PM_REMOVE))DispatchMessageW(&m0);Sleep(static_cast<DWORD>(seconds)*1000);return 0;}
    const ULONGLONG end=GetTickCount64()+static_cast<ULONGLONG>(seconds)*1000;MSG m;
    while(GetTickCount64()<end){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){if(m.message==WM_QUIT)return 0;TranslateMessage(&m);DispatchMessageW(&m);}
        if(view){const float red[4]{1,0,0,1};context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);context->ClearRenderTargetView(view.Get(),red);swap->Present(1,0);}else Sleep(5);}
    DestroyWindow(window);return 0;
}

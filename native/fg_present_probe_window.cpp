// x86 window owner for the cross-process present probe (stands in for the
// 32-bit game). Usage: fg_present_probe_window.exe <seconds> [own]
// Prints "hwnd=<decimal>" once the window is visible. With "own" it also
// creates its own D3D11 flip-model swap chain on the window first.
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
int wmain(int argc,wchar_t** argv){
    const int seconds=argc>1?_wtoi(argv[1]):20;const bool own=argc>2&&!wcscmp(argv[2],L"own");
    WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"FgPresentProbe";c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&c))return 2;
    RECT r{0,0,640,360};AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    HWND window=CreateWindowExW(WS_EX_TOPMOST,c.lpszClassName,L"FG present probe",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,40,r.right-r.left,r.bottom-r.top,nullptr,nullptr,c.hInstance,nullptr);
    if(!window)return 3;
    ComPtr<ID3D11Device> device;ComPtr<IDXGISwapChain1> swap;HRESULT own_hr=S_FALSE;
    if(own){own_hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,nullptr);
        ComPtr<IDXGIDevice> dxgi;ComPtr<IDXGIAdapter> adapter;ComPtr<IDXGIFactory2> factory;
        if(SUCCEEDED(own_hr))own_hr=device.As(&dxgi);if(SUCCEEDED(own_hr))own_hr=dxgi->GetAdapter(&adapter);if(SUCCEEDED(own_hr))own_hr=adapter->GetParent(IID_PPV_ARGS(&factory));
        DXGI_SWAP_CHAIN_DESC1 d{};d.Width=640;d.Height=360;d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=2;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if(SUCCEEDED(own_hr))own_hr=factory->CreateSwapChainForHwnd(device.Get(),window,&d,nullptr,nullptr,&swap);
        if(SUCCEEDED(own_hr))own_hr=swap->Present(0,0);}
    std::printf("hwnd=%llu own_hr=0x%08lx\n",static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(window)),static_cast<unsigned long>(own_hr));std::fflush(stdout);
    const ULONGLONG end=GetTickCount64()+static_cast<ULONGLONG>(seconds)*1000;MSG m;
    while(GetTickCount64()<end){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){if(m.message==WM_QUIT)return 0;TranslateMessage(&m);DispatchMessageW(&m);}Sleep(5);}
    DestroyWindow(window);return 0;
}

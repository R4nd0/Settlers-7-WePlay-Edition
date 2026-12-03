// x86 D3D9 window owner for the single-presenter probe (stands in for the
// 32-bit game). Question: after D3D9 has presented into a window, can another
// process create its own flip swap chain there, and which way of moving D3D9
// presentation away from the window allows it?
//
// Usage: fg_present_probe_d3d9.exe <mode> <seconds> [on12]
//   mode stop     - stop calling Present after the first phase
//   mode override - keep presenting with hDestWindowOverride = hidden proxy
//   mode reset    - Reset with hDeviceWindow = hidden proxy, then keep presenting
//   mode release  - release the device after the first phase
//   mode never    - never present into the window (device window is the proxy)
//   mode both     - keep presenting into the window while the other process does
//   mode resume   - pause for 5 s (the other presenter runs), then present into the window again
//   on12          - create the device through Direct3DCreate9On12
// Prints "hwnd=<decimal>" and then "moved hr=0x..." once the window is free
// for the other presenter; then keeps rendering (except stop/release) until
// <seconds> elapse and prints "frames=<n> max_ms=<longest frame>".
#include <windows.h>
#include <d3d9.h>
#include <d3d9on12.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#pragma comment(lib,"d3d9.lib")
#pragma comment(lib,"user32.lib")
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){if(m==WM_DESTROY){PostQuitMessage(0);return 0;}return DefWindowProcW(h,m,w,l);}
static void Pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
int wmain(int argc,wchar_t** argv){
    if(argc<3)return 2;const wchar_t* mode=argv[1];const int seconds=_wtoi(argv[2]);const bool on12=argc>3&&!wcscmp(argv[3],L"on12");
    WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"FgPresentProbeD3D9";c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));if(!RegisterClassW(&c))return 3;
    RECT r{0,0,640,360};AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    HWND window=CreateWindowExW(0,c.lpszClassName,L"FG present probe D3D9",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,40,r.right-r.left,r.bottom-r.top,nullptr,nullptr,c.hInstance,nullptr);
    HWND proxy=CreateWindowExW(WS_EX_TOOLWINDOW,c.lpszClassName,L"",WS_POPUP,0,0,640,360,nullptr,nullptr,c.hInstance,nullptr);
    if(!window||!proxy)return 4;Pump();
    IDirect3D9* d3d=nullptr;
    if(on12){D3D9ON12_ARGS args{};args.Enable9On12=TRUE;d3d=Direct3DCreate9On12(D3D_SDK_VERSION,&args,1);}else d3d=Direct3DCreate9(D3D_SDK_VERSION);
    if(!d3d)return 5;
    const bool never=!wcscmp(mode,L"never");
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.BackBufferFormat=D3DFMT_X8R8G8B8;pp.BackBufferWidth=640;pp.BackBufferHeight=360;pp.BackBufferCount=1;
    pp.hDeviceWindow=never?proxy:window;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device=nullptr;HRESULT hr=d3d->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&device);
    if(FAILED(hr)){std::printf("create hr=0x%08lx\n",static_cast<unsigned long>(hr));return 6;}
    std::printf("hwnd=%llu\n",static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(window)));std::fflush(stdout);
    auto frame=[&](HWND target,D3DCOLOR colour){device->Clear(0,nullptr,D3DCLEAR_TARGET,colour,1,0);device->BeginScene();device->EndScene();return device->Present(nullptr,nullptr,target,nullptr);};
    // Phase 1: two seconds of normal presentation into the window (like the game before the worker binds).
    const ULONGLONG phase=GetTickCount64()+2000;while(GetTickCount64()<phase){Pump();if(!never)frame(nullptr,D3DCOLOR_XRGB(255,0,0));Sleep(16);}
    HRESULT moved=S_OK;
    if(!wcscmp(mode,L"reset")){pp.hDeviceWindow=proxy;moved=device->Reset(&pp);}
    else if(!wcscmp(mode,L"release")){device->Release();device=nullptr;}
    std::printf("moved hr=0x%08lx\n",static_cast<unsigned long>(moved));std::fflush(stdout);
    const bool resume=!wcscmp(mode,L"resume");const bool render=device&&wcscmp(mode,L"stop");const ULONGLONG paused=GetTickCount64()+5000;HWND target=!wcscmp(mode,L"override")?proxy:nullptr;
    const ULONGLONG end=GetTickCount64()+static_cast<ULONGLONG>(seconds)*1000;unsigned frames=0;double worst=0;LARGE_INTEGER f,a,b;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&a);
    HRESULT last=S_OK;
    while(GetTickCount64()<end){Pump();if(render&&(!resume||GetTickCount64()>=paused)){last=frame(target,D3DCOLOR_XRGB(0,0,255));++frames;}Sleep(render?16:20);
        QueryPerformanceCounter(&b);const double ms=1000.0*(b.QuadPart-a.QuadPart)/f.QuadPart;if(ms>worst)worst=ms;a=b;}
    std::printf("frames=%u max_ms=%.1f last_hr=0x%08lx\n",frames,worst,static_cast<unsigned long>(last));
    if(device)device->Release();d3d->Release();DestroyWindow(proxy);DestroyWindow(window);return 0;
}

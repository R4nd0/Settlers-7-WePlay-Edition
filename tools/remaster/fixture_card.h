// The one way a D3D9 fixture gets its device (tools/remaster/fixture_card.py).
//
// D3D9 offers only cards with a screen and ignores a D3D12 device handed over, so a fixture
// that asks for another card silently lands on the test card, in the middle of someone else's
// measurement. Here the D3D9On12 runtime of this process gets its D3D12 devices from this
// header only. Every doubt ends the process before anything is drawn (exit code 8).
//
// S7_FIXTURE_CARD: part of the card's name, exactly one card has to fit; "warp" is the software
// adapter of Windows. The card with the most memory of its own is the test card: only with the
// lease (tools/remaster/lease.py sets S7_REMASTER_HOLDER for the command it runs).
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d9.h>
#include <d3d12.h>
#include <d3d9on12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace FixtureCard {
using Microsoft::WRL::ComPtr;

[[noreturn]] inline void Refuse(const char* why) {
    std::printf("REFUSED: %s\n", why); std::fflush(stdout);
    ExitProcess(8);
}
inline std::string Setting(const char* name) {
    char text[128]{};
    const DWORD length = GetEnvironmentVariableA(name, text, sizeof text);
    return length < sizeof text ? std::string(text, length) : std::string();
}
inline bool Same(const LUID& a, const LUID& b) { return a.LowPart == b.LowPart && a.HighPart == b.HighPart; }

struct Chosen { ComPtr<IDXGIAdapter1> adapter; ComPtr<ID3D12Device> device; LUID luid{}; unsigned given = 0; };
// Never destroyed: the runtime may still hold the device while Windows unloads the DLLs.
inline Chosen& Card() { static Chosen* const card = new Chosen; return *card; }

inline void Choose() {
    Chosen& card = Card();
    if (card.device) return;
    const std::string wanted = Setting("S7_FIXTURE_CARD");
    if (wanted.empty()) Refuse("no card named, start the fixture through its .py file");
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) Refuse("no list of cards");
    DXGI_ADAPTER_DESC1 desc{};
    std::string name;
    if (wanted == "warp") {
        if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&card.adapter))) || FAILED(card.adapter->GetDesc1(&desc)) || !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) Refuse("no software adapter");
        name = "software adapter";
    } else {
        struct Found { ComPtr<IDXGIAdapter1> adapter; DXGI_ADAPTER_DESC1 desc; std::string name; };
        std::vector<Found> fits;
        SIZE_T most = 0;
        ComPtr<IDXGIAdapter1> one;
        for (UINT n = 0; factory->EnumAdapters1(n, one.ReleaseAndGetAddressOf()) == S_OK; ++n) {
            if (FAILED(one->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
            if (desc.DedicatedVideoMemory > most) most = desc.DedicatedVideoMemory;
            std::string text;
            for (const wchar_t* c = desc.Description; *c; ++c) text += *c < 128 ? static_cast<char>(*c) : '?';
            if (text.find(wanted) != std::string::npos) fits.push_back({one, desc, text});
        }
        if (fits.empty()) Refuse("no card with this name");
        if (fits.size() > 1) Refuse("more than one card fits this name");
        if (fits[0].desc.DedicatedVideoMemory == most && Setting("S7_REMASTER_HOLDER").empty()) Refuse("this is the test card: run the fixture through tools/remaster/lease.py");
        card.adapter = fits[0].adapter; desc = fits[0].desc; name = fits[0].name;
    }
    card.luid = desc.AdapterLuid;
    if (FAILED(D3D12CreateDevice(card.adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&card.device)))) Refuse("the card has no D3D12 device");
    if (!Same(card.device->GetAdapterLuid(), card.luid)) Refuse("Windows gave the device of another card");
    std::printf("card: %s\n", name.c_str()); std::fflush(stdout);
}

// Stands in for D3D12CreateDevice inside the runtime, whichever adapter it asks for.
inline HRESULT WINAPI Give(IUnknown*, D3D_FEATURE_LEVEL, REFIID id, void** out) {
    if (!out) return S_FALSE;  // "would work", as Windows answers
    ++Card().given;
    return Card().device->QueryInterface(id, out);
}

inline unsigned Redirect(HMODULE module) {
    constexpr WORD Ordinal = 101;  // D3D12CreateDevice in d3d12.dll, as its import library names it
    auto* const base = reinterpret_cast<unsigned char*>(module);
    const auto* const headers = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& directory = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress) return 0;
    unsigned done = 0;
    for (auto* library = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); library->Name; ++library) {
        if (_stricmp(reinterpret_cast<const char*>(base + library->Name), "d3d12.dll") || !library->OriginalFirstThunk) continue;
        const auto* name = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->OriginalFirstThunk);
        auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot) {
            const bool hit = IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ? IMAGE_ORDINAL(name->u1.Ordinal) == Ordinal
                : !std::strcmp(reinterpret_cast<const char*>(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name), "D3D12CreateDevice");
            if (!hit) continue;
            DWORD before = 0;
            if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &before)) return 0;
            slot->u1.Function = reinterpret_cast<ULONG_PTR>(&Give);
            VirtualProtect(slot, sizeof *slot, before, &before); ++done;
        }
    }
    return done;
}

// Before Direct3DCreate9On12, which makes devices already. runtime: folder of the product, "-": that of Windows.
inline void Runtime(const wchar_t* runtime) {
    Choose();
    const bool own = wcscmp(runtime, L"-") != 0;
    const HMODULE module = own ? LoadLibraryExW((std::wstring(runtime) + L"\\d3d9on12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)
        : LoadLibraryExW(L"d3d9on12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) Refuse("the D3D9On12 runtime did not load");
    if (Redirect(module) != 1) Refuse("this D3D9On12 runtime makes its devices in an unknown way");
}

// The runtime that Runtime() has loaded and redirected, for its own exports.
inline HMODULE Loaded() {
    const HMODULE module = Card().device ? GetModuleHandleW(L"d3d9on12.dll") : nullptr;
    if (!module) Refuse("no redirected runtime");
    return module;
}

inline HRESULT Create(IDirect3D9* api, HWND window, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    if (!api || !Card().device) Refuse("no card chosen");
    const HRESULT hr = api->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, pp, out);
    if (FAILED(hr)) return hr;
    // Without D3D9On12 the device would be the driver's own, on the card with the screen.
    ComPtr<IDirect3DDevice9On12> on12; ComPtr<ID3D12Device> device;
    if (!Card().given || FAILED((*out)->QueryInterface(IID_PPV_ARGS(&on12))) || FAILED(on12->GetD3D12Device(IID_PPV_ARGS(&device)))) Refuse("the device does not run on D3D9On12");
    if (!Same(device->GetAdapterLuid(), Card().luid)) Refuse("the device is on another card");
    return hr;
}

// For the cost figures. A slow card can lose the device there (Windows ends work that takes too long);
// every later figure would then be 0.000 ms and the fixture would still say it passed. Exit code 9.
inline void Wait(IDirect3DQuery9* done) {
    HRESULT hr = done->Issue(D3DISSUE_END);
    if (SUCCEEDED(hr)) while ((hr = done->GetData(nullptr, 0, D3DGETDATA_FLUSH)) == S_FALSE) {}
    if (hr == S_OK) return;
    const HRESULT reason = Card().device->GetDeviceRemovedReason();
    std::printf("DEVICE LOST: %08lx, reason %08lx; no figure after this one counts\n", static_cast<unsigned long>(hr), static_cast<unsigned long>(reason)); std::fflush(stdout);
    ExitProcess(9);
}
}

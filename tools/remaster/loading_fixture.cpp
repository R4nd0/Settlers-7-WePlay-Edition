// loading_fixture <runtime folder> <work folder> <memory|picture|store>
// The runtime's loading aids (native/on12_buffer_stock.h, on12_pipeline_store.h).
#include "fixture_card.h"
#include "../../native/on12_loading_control.h"
#include "../../native/on12_pipeline_store.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;
static int failures = 0, checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { if (++failures <= 20) std::printf("FAILED: %s\n", what); } }
static double Now() { LARGE_INTEGER v, f; QueryPerformanceCounter(&v); QueryPerformanceFrequency(&f); return double(v.QuadPart) * 1000 / double(f.QuadPart); }
struct Vertex { float x, y, z, w; DWORD colour; };

struct Lab {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> device; ComPtr<IDirect3DDevice9On12> bridge; ComPtr<ID3D12Device> native;
    ComPtr<IDirect3DSurface9> target, copy;
    D3DPRESENT_PARAMETERS pp{}; HWND window = nullptr; DWORD(WINAPI* loading)(void*) = nullptr;
    bool Create(const wchar_t* runtime) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr; if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE; api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterLoading"; RegisterClassW(&type);
        window = CreateWindowExW(0, type.lpszClassName, L"Remaster loading fixture", WS_POPUP, 0, 0, 256, 256, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 256; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (FAILED(FixtureCard::Create(api.Get(), window, &pp, &device))) return false;
        loading = reinterpret_cast<DWORD(WINAPI*)(void*)>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"), "WePlayOn12Loading"));
        return loading && SUCCEEDED(device.As(&bridge)) && SUCCEEDED(bridge->GetD3D12Device(IID_PPV_ARGS(&native))) && Targets();
    }
    bool Targets() { return SUCCEEDED(device->CreateRenderTarget(256, 256, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr)) && SUCCEEDED(device->CreateOffscreenPlainSurface(256, 256, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)); }
    On12Loading::Packet Aids(int flags = -1, const std::wstring& path = {}) { On12Loading::Packet p{}; p.size = sizeof(p); p.version = 1; if (flags >= 0) { p.set = 1; p.flags = static_cast<std::uint32_t>(flags); } path.copy(p.path, 259); Check(loading(&p) == 0, "control call"); return p; }
    // The bytes in GPU memory: a read lock copies them back (static buffers have no second copy).
    std::vector<unsigned char> Memory(IDirect3DVertexBuffer9* buffer) {
        D3DVERTEXBUFFER_DESC v{}; buffer->GetDesc(&v); void* data = nullptr; std::vector<unsigned char> out;
        if (FAILED(buffer->Lock(0, 0, &data, D3DLOCK_READONLY))) { Check(false, "read lock"); return out; }
        out.assign(static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + v.Size); buffer->Unlock(); return out;
    }
    std::vector<DWORD> Picture() { std::vector<DWORD> out(65536); device->GetRenderTargetData(target.Get(), copy.Get()); D3DLOCKED_RECT r{}; if (SUCCEEDED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY))) { for (int y = 0; y < 256; ++y) std::memcpy(&out[static_cast<std::size_t>(y) * 256], static_cast<char*>(r.pBits) + y * r.Pitch, 1024); copy->UnlockRect(); } return out; }
    void Finish() { ComPtr<IDirect3DQuery9> done; device->CreateQuery(D3DQUERYTYPE_EVENT, &done); FixtureCard::Wait(done.Get()); }
};
using Buffer = ComPtr<IDirect3DVertexBuffer9>;
static UINT Size(unsigned n) { return n % 7 == 6 ? 65536 : n % 11 == 10 ? 70000 : 100 + n * 977 % 60000; }
static unsigned char Byte(unsigned n, UINT at) { return static_cast<unsigned char>(n * 31 + at * 7 + (at >> 8) + 1); }

static void Memory(Lab& lab) {
    const auto Round = [&](int flags, const char* name) {
        const auto before = lab.Aids(flags); Sleep(600); std::vector<Buffer> all(500); double worst = 0; const double begin = Now();
        for (unsigned n = 0; n < all.size(); ++n) { const double b = Now(); void* p = nullptr; if (FAILED(lab.device->CreateVertexBuffer(Size(n), 0, 0, D3DPOOL_DEFAULT, &all[n], nullptr)) || FAILED(all[n]->Lock(0, 0, &p, 0))) { Check(false, "create and lock"); return; }
            for (UINT i = 0; i < Size(n); ++i) static_cast<unsigned char*>(p)[i] = Byte(n, i); all[n]->Unlock(); worst = (std::max)(worst, Now() - b); }
        const double made = Now() - begin; lab.Finish(); bool same = true; for (unsigned n = 0; n < all.size(); n += 3) { const auto m = lab.Memory(all[n].Get()); same = same && m.size() == Size(n); for (UINT i = 0; same && i < m.size(); ++i) same = m[i] == Byte(n, i); } Check(same, "the GPU sees the written bytes");
        const double drop = Now(); all.clear(); const double gone = Now() - drop; lab.device->Present(nullptr, nullptr, nullptr, nullptr); const auto after = lab.Aids();
        std::printf("%-14s 500 buffers made and filled %7.1f ms (worst %.2f), released %6.1f ms; placed %u missed %u clean %u heaps %u, first writes without read %u\n", name, made, worst, gone, after.placed - before.placed, after.missed - before.missed, after.clean, after.heaps, after.fresh_locks - before.fresh_locks); std::fflush(stdout); return;
    };
    Round(On12Loading::All, "warm-up"); Round(0, "all off"); Round(On12Loading::Buffers, "buffers"); Round(On12Loading::Buffers | On12Loading::FreshLocks, "+ fresh locks"); Round(On12Loading::All, "all on"); Round(0, "all off"); Round(On12Loading::All, "all on");
    // Places used before come back as zero, and stay the memory of their owner.
    for (int turn = 0; turn < 3; ++turn) {
        for (int n = 0; n < 40; ++n) { lab.device->Present(nullptr, nullptr, nullptr, nullptr); lab.Finish(); } Sleep(400);
        std::vector<Buffer> all(300); for (unsigned n = 0; n < all.size(); ++n) lab.device->CreateVertexBuffer(4096 + n, 0, 0, D3DPOOL_DEFAULT, &all[n], nullptr);
        bool zero = true; for (unsigned n = 0; n < all.size(); n += 5) { const auto m = lab.Memory(all[n].Get()); zero = zero && m.size() == 4096 + n && std::all_of(m.begin(), m.end(), [](unsigned char c) { return !c; }); } Check(zero, "a new buffer is zero");
        bool kept = true;
        for (unsigned n = 1; n < all.size(); n += 5) {
            void* p = nullptr; all[n]->Lock(1000, 500, &p, 0); std::memset(p, 0x5a, 100); all[n]->Unlock();                    // first write: 100 of 500 locked bytes
            all[n]->Lock(3000, 200, &p, 0); std::memset(p, 0xa5, 200); all[n]->Unlock();                                      // later write keeps the first
            all[n]->Lock(0, 0, &p, 0); static_cast<unsigned char*>(p)[7] = 9; all[n]->Unlock();                               // whole lock, one byte
            const auto m = lab.Memory(all[n].Get()); for (std::size_t i = 0; kept && i < m.size(); ++i) kept = m[i] == (i == 7 ? 9 : i >= 1000 && i < 1100 ? 0x5a : i >= 3000 && i < 3200 ? 0xa5 : 0);
        } Check(kept, "partial writes keep every other byte");
        // Fill completely, so that the next turn meets used memory.
        for (unsigned n = 0; n < all.size(); ++n) { void* p = nullptr; all[n]->Lock(0, 0, &p, 0); std::memset(p, 0xee, 4096 + n); all[n]->Unlock(); }
    }
    const auto end = lab.Aids(); Check(end.buffer_failures == 0, "no failure in the stock"); Check(end.placed > 1500, "the stock was used"); std::printf("cleared for reuse %u, live %u\n", end.cleared, end.live);
}

struct Scene { std::vector<Buffer> shapes; std::vector<ComPtr<IDirect3DVertexShader9>> vs; std::vector<ComPtr<IDirect3DPixelShader9>> ps; ComPtr<IDirect3DVertexDeclaration9> declaration; };
static Scene Make(Lab& lab, unsigned salt) {
    Scene s; const D3DVERTEXELEMENT9 e[] = { {0, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_POSITION, 0}, {0, 16, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0}, D3DDECL_END() }; lab.device->CreateVertexDeclaration(e, &s.declaration);
    for (int n = 0; n < 6; ++n) {
        ComPtr<ID3DBlob> code, text; char source[1024];
        std::snprintf(source, sizeof(source), "float4 k:register(c0);struct V{float4 p:POSITION;float4 c:COLOR0;};V VS(V v){v.p.x+=k.x+%d*.001;return v;}", n);
        if (SUCCEEDED(D3DCompile(source, std::strlen(source), "a", nullptr, nullptr, "VS", "vs_3_0", 0, 0, &code, &text))) { ComPtr<IDirect3DVertexShader9> v; lab.device->CreateVertexShader(static_cast<const DWORD*>(code->GetBufferPointer()), &v); s.vs.push_back(v); }
        std::snprintf(source, sizeof(source), "float4 k:register(c0);float4 PS(float4 c:COLOR0,float2 p:VPOS):COLOR{float4 r=c;for(int i=0;i<24;++i){r.rgb=frac(r.gbr*%d.37+sin(r.brg*p.x*.01+i*%u.013)*.5+k.y);}return float4(r.rgb,1);}", n + 2, salt % 9973 + 1);
        code.Reset(); if (SUCCEEDED(D3DCompile(source, std::strlen(source), "b", nullptr, nullptr, "PS", "ps_3_0", 0, 0, &code, &text))) { ComPtr<IDirect3DPixelShader9> p; lab.device->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()), &p); s.ps.push_back(p); }
    }
    for (int n = 0; n < 64; ++n) { Buffer b; lab.device->CreateVertexBuffer(3 * sizeof(Vertex), 0, 0, D3DPOOL_DEFAULT, &b, nullptr); Vertex* v = nullptr; b->Lock(0, 0, reinterpret_cast<void**>(&v), 0);
        const float x = -1 + float(n % 8) * .25f, y = -1 + float(n / 8) * .25f; const DWORD c = 0xff000000u | static_cast<DWORD>(n * 0x030507); v[0] = {x, y, .5f, 1, c}; v[1] = {x, y + .24f, .5f, 1, c ^ 0xff}; v[2] = {x + .24f, y, .5f, 1, c ^ 0xff00}; b->Unlock(); s.shapes.push_back(b); }
    Check(s.vs.size() == 6 && s.ps.size() == 6, "shaders"); return s;
}
static double Draw(Lab& lab, Scene& s) { // returns the time in the draw calls
    auto* d = lab.device.Get(); d->SetRenderTarget(0, lab.target.Get()); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff102030, 1, 0); d->BeginScene(); d->SetVertexDeclaration(s.declaration.Get()); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_ZENABLE, FALSE); const float k[4]{}; d->SetVertexShaderConstantF(0, k, 1); d->SetPixelShaderConstantF(0, k, 1); double sum = 0;
    for (std::size_t n = 0; n < s.shapes.size(); ++n) { d->SetStreamSource(0, s.shapes[n].Get(), 0, sizeof(Vertex)); d->SetVertexShader(s.vs[n % 6].Get()); d->SetPixelShader(s.ps[n / 6 % 6].Get()); d->SetRenderState(D3DRS_ALPHABLENDENABLE, n % 3 == 0); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA); const double b = Now(); d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 1); sum += Now() - b; }
    d->EndScene(); return sum;
}
static void Picture(Lab& lab, const std::wstring& folder) {
    lab.Aids(0); auto a = Make(lab, 1); Draw(lab, a); const auto before = lab.Picture(); Check(std::count(before.begin(), before.end(), 0xff102030u) < 45000, "something is drawn");
    lab.Aids(On12Loading::All, folder + L"\\picture.bin"); Sleep(300);
    for (int turn = 0; turn < 4; ++turn) { auto b = Make(lab, 1); Draw(lab, b); Check(lab.Picture() == before, "same picture with all aids"); b = Scene{}; lab.device->Present(nullptr, nullptr, nullptr, nullptr); }
    // The game's device reset with everything of ours in use.
    a = Scene{}; lab.target.Reset(); lab.copy.Reset(); lab.device->SetRenderTarget(0, nullptr); lab.device->SetStreamSource(0, nullptr, 0, 0); lab.device->SetVertexShader(nullptr); lab.device->SetPixelShader(nullptr); lab.device->SetVertexDeclaration(nullptr);
    ComPtr<IDirect3DSurface9> back; lab.device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); lab.device->SetRenderTarget(0, back.Get()); back.Reset();
    Check(SUCCEEDED(lab.device->Reset(&lab.pp)) && lab.Targets(), "device reset"); auto c = Make(lab, 1); Draw(lab, c); Check(lab.Picture() == before, "same picture after a reset"); const auto p = lab.Aids(); Check(p.buffer_failures == 0 && p.failed == 0, "no failure"); std::printf("placed %u, pipelines served %u, new %u\n", p.placed, p.served, p.fresh);
}
static std::string File(const std::wstring& path) { std::ifstream f(path, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }
static void Put(const std::wstring& path, const std::string& raw) { std::ofstream(path, std::ios::binary | std::ios::trunc) << raw; }

// Two starts and a damaged file: argv[4] is the start (1, 2, 3), argv[5] the programs' salt.
static void Store(Lab& lab, const std::wstring& folder, int start, unsigned salt) {
    const auto path = folder + L"\\known.bin"; if (start == 1) DeleteFileW(path.c_str()); if (start == 3) { auto raw = File(path); raw[raw.size() / 2] ^= 1; Put(path, raw); }
    lab.device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0); auto warm = Make(lab, 9999); Draw(lab, warm); // the runtime knows its device after the first pipeline
    lab.Aids(On12Loading::All, path); for (int n = 0; n < 200 && start == 2; ++n) { const auto p = lab.Aids(); if (p.ready + p.failed >= p.loaded) break; Sleep(20); }
    auto s = Make(lab, salt); const double cold = Draw(lab, s); const auto picture = lab.Picture(); const auto p = lab.Aids();
    std::printf("start %d: 64 first draws %.1f ms; known %u ready %u (%.1f ms on workers) served %u new %u (%.1f ms own) waited %u dropped %u\n", start, cold, p.loaded, p.ready, double(p.ahead_us) / 1000, p.served, p.fresh, double(p.own_us) / 1000, p.waited, p.dropped);
    const auto reference = folder + L"\\picture.raw"; const std::string raw(reinterpret_cast<const char*>(picture.data()), picture.size() * 4); if (start == 1) Put(reference, raw); else Check(File(reference) == raw, "same picture as the first start");
    Check(p.failed == 0, "no pipeline failed"); Check(p.dropped == (start == 3 ? 1u : 0u), "only the damaged file is dropped"); Check(start == 2 ? p.loaded > 20 && p.served >= p.loaded / 2 : p.loaded == 0, "known pipelines");
    for (int n = 0; n < 100; ++n) { if (lab.Aids().saved) break; Sleep(100); } if (start != 2) Check(lab.Aids().saved > 0, "written"); std::vector<std::unique_ptr<On12PipelineStore::Entry>> rows; std::uint32_t at = 0; const auto file = File(path); std::uint32_t id = 0; if (file.size() > 12) std::memcpy(&id, file.data() + 8, 4);
    Check(On12PipelineStore::Parse(file, id, rows, at) && rows.size() > 20, "the file reads back"); Check(!On12PipelineStore::Parse(file, id + 1, rows, at), "another runtime's file is refused"); std::printf("file: %zu pipelines, %zu KB\n", rows.size(), file.size() / 1024);
    // No damaged file is ever accepted, wherever the damage is, nor read past its end.
    unsigned accepted = 0; for (std::size_t n = 0; n < 4000; ++n) { auto bad = file; const auto where = n < 64 ? n : (n * 2654435761u) % bad.size(); if (n & 1) bad[where] = static_cast<char>(bad[where] ^ (1 << n % 8)); else bad.resize(where); if (On12PipelineStore::Parse(bad, id, rows, at)) ++accepted;
        if (n % 4 == 1 && bad.size() > sizeof(On12PipelineStore::Header)) { On12PipelineStore::Header h; std::memcpy(&h, bad.data(), sizeof(h)); h.bytes = static_cast<std::uint32_t>(bad.size() - sizeof(h)); h.check = On12PipelineStore::Checksum(h, bad.data() + sizeof(h)); std::memcpy(&bad[0], &h, sizeof(h)); (void)On12PipelineStore::Parse(bad, id, rows, at); } }
    Check(accepted == 0, "no damaged file accepted");
}
int wmain(int count, wchar_t** a) {
    if (count < 4) return 2; const std::wstring mode = a[3]; static auto* lab = new Lab; if (!lab->Create(a[1])) { std::printf("no device\n"); return 3; }
    if (mode == L"memory") Memory(*lab); else if (mode == L"picture") Picture(*lab, a[2]); else if (mode == L"store" && count == 6) Store(*lab, a[2], _wtoi(a[4]), static_cast<unsigned>(_wtoi(a[5]))); else return 2;
    std::printf("%d checks, %d failed\n", checks, failures); std::fflush(stdout); ExitProcess(failures ? 1 : 0);
}

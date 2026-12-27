// draw_cost_fixture <runtime folder> <work folder> <picture|cost|sample> [frames]
// The cost of a draw in the runtime (native/on12_draw_switches.h): an authored
// stream of draws shaped like a far view of the game. No game data.
#include "fixture_card.h"
#include "../../native/on12_draw_switches.h"
#include <d3dcompiler.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <psapi.h>
#include <thread>
#include <timeapi.h>
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
using Microsoft::WRL::ComPtr;
static int failures = 0, checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok && ++failures <= 30) std::printf("FAILED: %s\n", what); }
static double Now() { LARGE_INTEGER v, f; QueryPerformanceCounter(&v); QueryPerformanceFrequency(&f); return double(v.QuadPart) * 1000 / double(f.QuadPart); }
struct Random { std::uint32_t s; unsigned operator()(unsigned n) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s % n; } float unit() { return float((*this)(4096)) / 4096; } };
constexpr UINT Size = 512;

struct Lab {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, second, depth, shadow, shadow_depth, copy; ComPtr<IDirect3DTexture9> shadow_texture;
    D3DPRESENT_PARAMETERS pp{}; HWND window = nullptr; DWORD(WINAPI* draws)(DWORD) = nullptr;
    std::vector<ComPtr<IDirect3DVertexShader9>> vs; std::vector<ComPtr<IDirect3DPixelShader9>> ps; std::vector<ComPtr<IDirect3DTexture9>> textures;
    std::vector<ComPtr<IDirect3DVertexBuffer9>> shapes; std::vector<ComPtr<IDirect3DIndexBuffer9>> indices; ComPtr<IDirect3DVertexBuffer9> places; ComPtr<IDirect3DVertexDeclaration9> plain, instanced;
    unsigned instanced_from = 0, depth_only = 0;
    bool Create(const wchar_t* runtime) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr; if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE; api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterDrawCost"; RegisterClassW(&type);
        window = CreateWindowExW(0, type.lpszClassName, L"Remaster draw fixture", WS_POPUP, 0, 0, 256, 256, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 256; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (FAILED(FixtureCard::Create(api.Get(), window, &pp, &d))) return false;
        draws = reinterpret_cast<DWORD(WINAPI*)(DWORD)>(GetProcAddress(FixtureCard::Loaded(), "WePlayOn12Draws"));
        return Content();
    }
    void Vertex(const std::string& text) { ComPtr<ID3DBlob> code, error; if (FAILED(D3DCompile(text.data(), text.size(), "v", nullptr, nullptr, "main", "vs_3_0", 0, 0, &code, &error))) { std::printf("%s\n", error ? static_cast<char*>(error->GetBufferPointer()) : "?"); return; } ComPtr<IDirect3DVertexShader9> v; d->CreateVertexShader(static_cast<const DWORD*>(code->GetBufferPointer()), &v); vs.push_back(v); }
    void Pixel(const std::string& text) { ComPtr<ID3DBlob> code, error; if (FAILED(D3DCompile(text.data(), text.size(), "p", nullptr, nullptr, "main", "ps_3_0", 0, 0, &code, &error))) { std::printf("%s\n", error ? static_cast<char*>(error->GetBufferPointer()) : "?"); return; } ComPtr<IDirect3DPixelShader9> p; d->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()), &p); ps.push_back(p); }
    bool Content() {
        const std::string in = "struct I{float4 p:POSITION;float2 t:TEXCOORD0;float3 n:NORMAL;};struct O{float4 p:POSITION;float2 t:TEXCOORD0;float3 n:TEXCOORD1;float4 w:TEXCOORD2;};";
        // 0-7 plain, 8-11 bones by relative address (all 256 registers), 12-15 instanced from stream 1.
        for (int n = 0; n < 8; ++n) Vertex(in + "float4x4 vp:register(c12);float4 k[8]:register(c0);float4x3 w:register(c68);O main(I i){O o;float3 p=mul(i.p,w)+k[" + std::to_string(n) + "].xyz*.01;o.p=mul(float4(p,1),vp);o.t=i.t;o.n=mul(i.n,(float3x3)w)*" + std::to_string(1.1 + n * .1) + ";o.w=float4(p,1);return o;}");
        for (int n = 0; n < 4; ++n) Vertex(in + "float4x4 vp:register(c12);float4 k:register(c0);float4 bone[90]:register(c20);O main(I i){O o;int b=(int)(i.t.x*3)*3;float3 p=float3(dot(i.p,bone[b]),dot(i.p,bone[b+1]),dot(i.p,bone[b+2]))+k.xyz*" + std::to_string(.01 * (n + 1)) + ";o.p=mul(float4(p,1),vp);o.t=i.t;o.n=i.n;o.w=float4(p,1);return o;}");
        instanced_from = static_cast<unsigned>(vs.size());
        for (int n = 0; n < 4; ++n) Vertex("struct I{float4 p:POSITION;float2 t:TEXCOORD0;float3 n:NORMAL;float4 a:TEXCOORD1;};struct O{float4 p:POSITION;float2 t:TEXCOORD0;float3 n:TEXCOORD1;float4 w:TEXCOORD2;};float4x4 vp:register(c12);float4 k:register(c0);O main(I i){O o;float3 p=i.p.xyz*i.a.w+i.a.xyz+k.xyz*" + std::to_string(.01 * (n + 1)) + ";o.p=mul(float4(p,1),vp);o.t=i.t;o.n=i.n;o.w=float4(p,1);return o;}");
        const std::string head = "sampler2D a:register(s0);sampler2D b:register(s1);sampler2D c:register(s2);sampler2D m:register(s11);float4 k[12]:register(c0);float4 own[6]:register(c160);float4 fade:register(c156);struct I{float2 t:TEXCOORD0;float3 n:TEXCOORD1;float4 w:TEXCOORD2;};";
        // 0-7 like the game's programs, 8-15 like ours (registers from c160, with a hole of 140).
        for (int n = 0; n < 8; ++n) Pixel(head + "float4 main(I i):COLOR{float4 r=tex2D(a,i.t)*k[" + std::to_string(n) + "]+tex2D(b,i.t*" + std::to_string(2.37 + n) + ")*k[9]*" + std::to_string(.31 + n * .05) + ";r.rgb+=i.n*k[10].x;" + (n & 1 ? "clip(r.g-.2);" : "") + "return float4(r.rgb,r.a);}");
        for (int n = 0; n < 8; ++n) Pixel(head + "float4 main(I i):COLOR{float4 r=tex2D(a,i.t)*k[" + std::to_string(n) + "]+tex2D(m,i.w.xy*own[" + std::to_string(n % 6) + "].x)*own[5]+tex2D(c,i.t)*fade.y*" + std::to_string(.27 + n * .03) + ";r.rgb+=saturate(dot(i.n,own[1].xyz))*k[10].rgb;return float4(r.rgb,1);}");
        depth_only = static_cast<unsigned>(ps.size()); Pixel(head + "float4 main(I i):COLOR{return float4(i.w.zzz*.5+k[0].x*.1,1);}");
        const D3DVERTEXELEMENT9 e[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0}, {0, 20, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0}, D3DDECL_END()};
        const D3DVERTEXELEMENT9 f[] = {e[0], e[1], e[2], {1, 0, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 1}, D3DDECL_END()};
        d->CreateVertexDeclaration(e, &plain); d->CreateVertexDeclaration(f, &instanced); Random r{77};
        for (int n = 0; n < 200; ++n) { ComPtr<IDirect3DVertexBuffer9> v; ComPtr<IDirect3DIndexBuffer9> x; d->CreateVertexBuffer(6 * 32, 0, 0, D3DPOOL_MANAGED, &v, nullptr); d->CreateIndexBuffer(24, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &x, nullptr); float* p = nullptr; v->Lock(0, 0, reinterpret_cast<void**>(&p), 0);
            for (int i = 0; i < 6; ++i) { const float q[8] = {r.unit() * .2f - .1f, r.unit() * .2f - .1f, r.unit() * .1f, r.unit(), r.unit(), r.unit(), r.unit(), r.unit()}; std::memcpy(p + i * 8, q, 32); } v->Unlock(); WORD* w = nullptr; x->Lock(0, 0, reinterpret_cast<void**>(&w), 0); for (int i = 0; i < 12; ++i) w[i] = static_cast<WORD>((i * 5 + n) % 6); x->Unlock(); shapes.push_back(v); indices.push_back(x); }
        d->CreateVertexBuffer(4096 * 16, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &places, nullptr);
        for (int n = 0; n < 60; ++n) { ComPtr<IDirect3DTexture9> t; d->CreateTexture(16, 16, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr); for (UINT level = 0; level < t->GetLevelCount(); ++level) { D3DLOCKED_RECT l{}; t->LockRect(level, &l, nullptr, 0); for (UINT y = 0; y < (16u >> level); ++y) for (UINT x = 0; x < (16u >> level); ++x) reinterpret_cast<DWORD*>(static_cast<char*>(l.pBits) + y * l.Pitch)[x] = 0x80000000u | (r.s ^ r(0xffffff)); t->UnlockRect(level); } textures.push_back(t); }
        Check(vs.size() == 16 && ps.size() == 17, "programs");
        return SUCCEEDED(d->CreateRenderTarget(Size, Size, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr)) && SUCCEEDED(d->CreateRenderTarget(Size, Size, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &second, nullptr))
            && SUCCEEDED(d->CreateDepthStencilSurface(Size, Size, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &depth, nullptr)) && SUCCEEDED(d->CreateDepthStencilSurface(256, 256, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &shadow_depth, nullptr))
            && SUCCEEDED(d->CreateTexture(256, 256, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &shadow_texture, nullptr)) && SUCCEEDED(shadow_texture->GetSurfaceLevel(0, &shadow)) && SUCCEEDED(d->CreateOffscreenPlainSurface(Size, Size, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr));
    }
    std::vector<DWORD> Picture(IDirect3DSurface9* from) { std::vector<DWORD> out(Size * Size); D3DLOCKED_RECT r{}; if (FAILED(d->GetRenderTargetData(from, copy.Get())) || FAILED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY))) { Check(false, "read back"); return out; } for (UINT y = 0; y < Size; ++y) std::memcpy(&out[y * Size], static_cast<char*>(r.pBits) + y * r.Pitch, Size * 4); copy->UnlockRect(); return out; }

    void Object(Random& r, bool colour, unsigned kind) {
        const unsigned shape = r(200); const float at[12] = {1, 0, 0, r.unit() * 2 - 1, 0, 1, 0, r.unit() * 2 - 1, 0, 0, 1, r.unit() * .5f};
        d->SetStreamSource(0, shapes[shape].Get(), 0, 32); d->SetIndices(indices[shape].Get());
        if (kind == 1) { float bones[36]; for (int b = 0; b < 3; ++b) std::memcpy(bones + b * 12, at, 48); d->SetVertexShaderConstantF(20, bones, 9); }
        else d->SetVertexShaderConstantF(68, at, 3);
        if (colour) { d->SetTexture(0, textures[r(60)].Get()); if (r(4) == 0) d->SetTexture(1, textures[r(60)].Get()); }
        d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 6, 0, 4);
    }
    // One frame: shadow map, depth pass, colour pass. count: draws.
    void Frame(unsigned seed, unsigned count) {
        Random r{seed * 2654435761u | 1}; float vp[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, ks[48], own[24]; for (auto& x : ks) x = r.unit(); for (auto& x : own) x = r.unit();
        d->SetVertexShaderConstantF(0, ks, 8); d->SetVertexShaderConstantF(12, vp, 4); d->SetPixelShaderConstantF(0, ks, 12); d->SetPixelShaderConstantF(160, own, 6); d->SetVertexDeclaration(plain.Get());
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); for (DWORD s : {0u, 1u, 2u, 11u}) { d->SetSamplerState(s, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR); d->SetTexture(s, textures[s].Get()); }
        const auto Pass = [&](IDirect3DSurface9* to, IDirect3DSurface9* z, unsigned draws_now, bool colour) {
            d->SetTexture(11, nullptr); d->SetRenderTarget(0, to); d->SetDepthStencilSurface(z); d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff102030, 1, 0); if (colour) d->SetTexture(11, shadow_texture.Get());
            unsigned done = 0;
            while (done < draws_now) {
                // A material: programs, constants and states; then its objects.
                const unsigned v = r(12); d->SetVertexShader(vs[v].Get()); const bool ours = r(2) != 0; const unsigned p = colour ? r(8) + (ours ? 8 : 0) : depth_only; d->SetPixelShader(ps[p].Get());
                if (colour) { const float tint[4] = {r.unit(), r.unit(), r.unit(), 1}; d->SetPixelShaderConstantF(p % 8, tint, 1); if (r(3) == 0) { const float fade[8] = {r.unit(), r.unit()}; d->SetPixelShaderConstantF(156, fade, 2); }
                    d->SetRenderState(D3DRS_ALPHABLENDENABLE, r(6) == 0); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA); d->SetRenderState(D3DRS_ALPHATESTENABLE, r(5) == 0); d->SetRenderState(D3DRS_ALPHAREF, 100 + r(3)); d->SetSamplerState(0, D3DSAMP_ADDRESSU, r(4) ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP); }
                for (unsigned n = 1 + r(8); n && done < draws_now; --n, ++done) Object(r, colour, v >= 8);
                if (r(16) == 0) { // instanced plants
                    const unsigned many = 8 + r(24); float* a = nullptr; if (SUCCEEDED(places->Lock(0, 0, reinterpret_cast<void**>(&a), D3DLOCK_DISCARD))) { for (unsigned i = 0; i < many * 4; ++i) a[i] = r.unit() * 2 - 1; places->Unlock(); }
                    d->SetVertexDeclaration(instanced.Get()); d->SetVertexShader(vs[instanced_from + r(4)].Get()); d->SetStreamSource(0, shapes[r(200)].Get(), 0, 32); d->SetIndices(indices[r(200)].Get()); d->SetStreamSource(1, places.Get(), 0, 16); d->SetStreamSourceFreq(0, D3DSTREAMSOURCE_INDEXEDDATA | many); d->SetStreamSourceFreq(1, D3DSTREAMSOURCE_INSTANCEDATA | 1u);
                    d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 6, 0, 4); d->SetStreamSourceFreq(0, 1); d->SetStreamSourceFreq(1, 1); d->SetStreamSource(1, nullptr, 0, 0); d->SetVertexDeclaration(plain.Get()); ++done;
                }
            }
        };
        d->BeginScene(); Pass(shadow.Get(), shadow_depth.Get(), count / 4, false); Pass(second.Get(), depth.Get(), count / 4, false); Pass(target.Get(), depth.Get(), count / 2, true); d->EndScene();
    }
    void Finish() { ComPtr<IDirect3DQuery9> done; d->CreateQuery(D3DQUERYTYPE_EVENT, &done); FixtureCard::Wait(done.Get()); }
};

// Things a cache could get wrong, each as a small picture.
static std::vector<std::pair<const char*, std::function<void(Lab&, Random&)>>> Cases() {
    using R = Random; const auto Start = [](Lab& l) { auto* d = l.d.Get(); d->SetRenderTarget(0, l.target.Get()); d->SetDepthStencilSurface(l.depth.Get()); d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff000000, 1, 0); d->SetVertexDeclaration(l.plain.Get()); d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); d->SetTexture(11, l.textures[3].Get()); };
    const auto Set = [](Lab& l, bool pixel, UINT at, R& r, UINT n = 1) { float v[1024]; for (UINT i = 0; i < n * 4; ++i) v[i] = r.unit(); if (pixel) l.d->SetPixelShaderConstantF(at, v, n); else l.d->SetVertexShaderConstantF(at, v, n); };
    return {
        {"a constant in the hole, then a program that reads it", [=](Lab& l, R& r) { Start(l); for (int n = 0; n < 60; ++n) { l.d->SetVertexShader(l.vs[n % 8].Get()); l.d->SetPixelShader(l.ps[n % 16].Get()); Set(l, true, r(12), r); Set(l, true, 156, r); if (n % 3 == 0) Set(l, true, 160 + r(6), r); l.Object(r, true, 0); l.d->SetPixelShader(l.ps[(n * 7 + 3) % 16].Get()); l.Object(r, true, 0); } }},
        {"constants past what the program reads", [=](Lab& l, R& r) { Start(l); for (int n = 0; n < 60; ++n) { l.d->SetVertexShader(l.vs[n % 12].Get()); l.d->SetPixelShader(l.ps[n % 8].Get()); Set(l, true, 200, r, 5); Set(l, false, 100, r, 40); l.Object(r, true, n % 12 >= 8); if (n % 5 == 0) { l.d->SetPixelShader(l.ps[8 + n % 8].Get()); l.Object(r, true, n % 12 >= 8); } } }},
        {"the same value again, and there and back", [=](Lab& l, R& r) { Start(l); l.d->SetVertexShader(l.vs[0].Get()); l.d->SetPixelShader(l.ps[8].Get()); for (int n = 0; n < 60; ++n) { const float a[4] = {r.unit(), .5f, .25f, 1}, b[4] = {0, r.unit(), 1, 1}; l.d->SetPixelShaderConstantF(0, a, 1); l.Object(r, true, 0); l.d->SetPixelShaderConstantF(0, b, 1); l.d->SetPixelShaderConstantF(0, a, 1); l.Object(r, true, 0); l.d->SetPixelShaderConstantF(0, b, 1); l.Object(r, true, 0); } }},
        {"minus zero is not zero", [=](Lab& l, R& r) { Start(l); l.d->SetVertexShader(l.vs[0].Get()); l.d->SetPixelShader(l.ps[0].Get()); for (int n = 0; n < 20; ++n) { const float a[4] = {n & 1 ? -0.f : 0.f, 1, 1, 1}; l.d->SetPixelShaderConstantF(0, a, 1); l.Object(r, true, 0); } }},
        {"states there and back between draws", [=](Lab& l, R& r) { Start(l); l.d->SetVertexShader(l.vs[1].Get()); l.d->SetPixelShader(l.ps[1].Get()); for (int n = 0; n < 80; ++n) { l.d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); if (n % 3 == 0) l.Object(r, true, 0); l.d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); l.d->SetRenderState(D3DRS_ZWRITEENABLE, n % 4 != 0); l.d->SetRenderState(D3DRS_ZFUNC, n % 5 ? D3DCMP_LESSEQUAL : D3DCMP_ALWAYS); l.d->SetRenderState(D3DRS_COLORWRITEENABLE, n % 7 ? 15 : 5); l.d->SetRenderState(D3DRS_STENCILENABLE, n % 9 == 0); l.d->SetRenderState(D3DRS_ALPHATESTENABLE, n % 6 == 0); l.d->SetRenderState(D3DRS_ALPHAREF, n); l.d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER); l.Object(r, true, 0); } l.d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE); l.d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL); l.d->SetRenderState(D3DRS_COLORWRITEENABLE, 15); l.d->SetRenderState(D3DRS_STENCILENABLE, FALSE); }},
        {"fixed function between programs", [=](Lab& l, R& r) { Start(l); struct T { float x, y, z, w; DWORD c; }; for (int n = 0; n < 30; ++n) { l.d->SetVertexShader(l.vs[n % 8].Get()); l.d->SetPixelShader(l.ps[n % 16].Get()); l.Object(r, true, 0); l.d->SetVertexShader(nullptr); l.d->SetPixelShader(nullptr); l.d->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE); const float x = float(r(500)), y = float(r(500)); const T t[3] = {{x, y, .1f, 1, 0xffff0000}, {x + 20, y, .1f, 1, 0xff00ff00}, {x, y + 20, .1f, 1, 0xff0000ff}}; l.d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, t, sizeof(T)); l.d->SetVertexDeclaration(l.plain.Get()); } }},
        {"copies, clears and a generated mip between draws", [=](Lab& l, R& r) { Start(l); for (int n = 0; n < 30; ++n) { l.d->SetVertexShader(l.vs[n % 12].Get()); l.d->SetPixelShader(l.ps[8 + n % 8].Get()); l.Object(r, true, n % 12 >= 8); const RECT a{0, 0, 64, 64}, b{LONG(r(400)), LONG(r(400)), 0, 0}; RECT c = b; c.right = c.left + 90; c.bottom = c.top + 40; l.d->StretchRect(l.target.Get(), &a, l.second.Get(), &c, D3DTEXF_LINEAR); l.Object(r, true, n % 12 >= 8); if (n % 4 == 0) { const D3DRECT q{LONG(r(400)), LONG(r(400)), 450, 450}; l.d->Clear(1, &q, D3DCLEAR_ZBUFFER, 0, 1, 0); } l.Object(r, true, n % 12 >= 8); if (n % 7 == 0) l.Finish(); } }},
        {"integer and boolean constants, state block", [=](Lab& l, R& r) { Start(l); ComPtr<IDirect3DStateBlock9> block; l.d->SetVertexShader(l.vs[2].Get()); l.d->SetPixelShader(l.ps[9].Get()); l.d->CreateStateBlock(D3DSBT_ALL, &block); for (int n = 0; n < 30; ++n) { const INT i[4] = {n, 1, 2, 0}; const BOOL b[2] = {n & 1, TRUE}; l.d->SetPixelShaderConstantI(n % 4, i, 1); l.d->SetPixelShaderConstantB(0, b, 2); Set(l, true, 0, r, 11); l.Object(r, true, 0); if (n % 6 == 0) block->Apply(); l.Object(r, true, 0); } }},
        {"empty slots", [=](Lab& l, R& r) { Start(l); for (int n = 0; n < 40; ++n) { l.d->SetVertexShader(l.vs[n % 8].Get()); l.d->SetPixelShader(l.ps[8 + n % 8].Get()); l.d->SetTexture(11, n % 3 ? l.textures[r(60)].Get() : nullptr); l.d->SetTexture(2, n % 2 ? l.textures[r(60)].Get() : nullptr); l.Object(r, true, 0); } }},
    };
}
static void Pictures(Lab& l) {
    const DWORD all = On12Draws::All; unsigned seed = 1; auto cases = Cases(); const auto Switch = [&l](DWORD flags) { if (l.draws) l.draws(flags); };
    for (int n = 0; n < 4; ++n) cases.push_back({"a whole frame", [n](Lab& x, Random&) { x.Frame(100u + n, 1500); }});
    for (auto& [name, body] : cases) {
        ++seed; std::vector<std::vector<DWORD>> first; Switch(0);
        for (DWORD flags = 0, step = 0; step < 4 + On12Draws::Count; ++step) {
            flags = step < 2 ? 0 : step < 4 ? all : 1u << (step - 4); Switch(flags); Random r{seed * 7919u}; l.d->SetRenderTarget(0, l.second.Get()); l.d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0);
            float vp[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; float ks[1024]; for (auto& x : ks) x = .4f; l.d->SetVertexShaderConstantF(0, ks, 256); l.d->SetPixelShaderConstantF(0, ks, 224); l.d->SetVertexShaderConstantF(12, vp, 4); for (DWORD t = 0; t < 12; ++t) { l.d->SetTexture(t, t == 1 || t == 2 ? l.textures[t].Get() : nullptr); l.d->SetSamplerState(t, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); l.d->SetSamplerState(t, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); } l.d->SetRenderState(D3DRS_ALPHAREF, 100); l.d->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER); l.d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            l.d->BeginScene(); body(l, r); l.d->EndScene(); auto a = l.Picture(l.target.Get()), b = l.Picture(l.second.Get()); a.insert(a.end(), b.begin(), b.end()); l.d->Present(nullptr, nullptr, nullptr, nullptr);
            if (first.empty()) { Check(std::count_if(a.begin(), a.end(), [&](DWORD c) { return c != a[0]; }) > 500, "something is drawn"); first.push_back(a); std::uint64_t hash = 14695981039346656037ull; for (DWORD c : a) hash = (hash ^ c) * 1099511628211ull; std::printf("%016llx %s\n", hash, name); }
            else if (a != first[0]) { std::printf("%s: switches %lu differ\n", name, flags); Check(false, name); } else ++checks;
        }
    }
    // Mid-frame switching must be possible too: the host may do it at any time.
    Switch(0); l.Frame(9, 1200); const auto same = l.Picture(l.target.Get()); std::atomic<bool> stop{false};
    std::thread toggler([&] { Random r{5}; while (!stop) { Switch(r(all + 1)); std::this_thread::yield(); } });
    for (int n = 0; n < 20; ++n) { l.Frame(9, 1200); Check(l.Picture(l.target.Get()) == same, "switched while drawing"); } stop = true; toggler.join();
    // A reset with everything in use.
    Switch(all); for (DWORD s = 0; s < 12; ++s) l.d->SetTexture(s, nullptr); l.d->SetStreamSource(1, nullptr, 0, 0); ComPtr<IDirect3DSurface9> back; l.d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); l.d->SetRenderTarget(0, back.Get()); l.d->SetDepthStencilSurface(nullptr); back.Reset();
    l.target.Reset(); l.second.Reset(); l.depth.Reset(); l.shadow.Reset(); l.shadow_texture.Reset(); l.shadow_depth.Reset(); l.copy.Reset(); l.places.Reset(); l.vs.clear(); l.ps.clear(); l.shapes.clear(); l.indices.clear(); l.textures.clear(); l.plain.Reset(); l.instanced.Reset();
    Check(SUCCEEDED(l.d->Reset(&l.pp)) && l.Content(), "reset"); l.Frame(9, 1200); Check(l.Picture(l.target.Get()) == same, "same picture after a reset");
}

struct Threads { // cycles per thread; the busiest one besides this is the worker of d3d9.dll
    std::map<DWORD, HANDLE> all;
    void Find() { HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 t{sizeof t}; for (BOOL ok = Thread32First(s, &t); ok; ok = Thread32Next(s, &t)) if (t.th32OwnerProcessID == GetCurrentProcessId() && !all.count(t.th32ThreadID)) all[t.th32ThreadID] = OpenThread(THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, t.th32ThreadID); CloseHandle(s); }
    std::map<DWORD, ULONG64> Read() { std::map<DWORD, ULONG64> out; for (auto& [id, h] : all) { ULONG64 c = 0; if (h && QueryThreadCycleTime(h, &c)) out[id] = c; } return out; }
};
static double PerMs() { static const double value = [] { const double a = Now(); const auto b = __rdtsc(); while (Now() - a < 100) {} return double(__rdtsc() - b) / (Now() - a); }(); return value; }
static DWORD Busiest(Lab& l, Threads& t, unsigned draws) { t.Find(); const auto a = t.Read(); for (int n = 0; n < 20; ++n) { l.Frame(n, draws); l.d->Present(nullptr, nullptr, nullptr, nullptr); } l.Finish(); const auto b = t.Read(); DWORD best = 0; ULONG64 most = 0; for (auto& [id, c] : b) if (id != GetCurrentThreadId() && a.count(id) && c - a.at(id) > most) { most = c - a.at(id); best = id; } return best; }
static void Cost(Lab& l, int frames, unsigned draws) {
    Threads t; for (int n = 0; n < 60; ++n) { l.Frame(n, draws); l.d->Present(nullptr, nullptr, nullptr, nullptr); } l.Finish(); const DWORD worker = Busiest(l, t, draws), self = GetCurrentThreadId(); PerMs();
    const auto Run = [&](DWORD flags) { if (l.draws) l.draws(flags); l.Frame(0, draws); l.d->Present(nullptr, nullptr, nullptr, nullptr); l.Finish(); const auto a = t.Read(); for (int n = 0; n < frames; ++n) { l.Frame(n, draws); l.d->Present(nullptr, nullptr, nullptr, nullptr); } l.Finish(); const auto b = t.Read(); return std::pair<double, double>{double(b.at(worker) - a.at(worker)) / frames / PerMs(), double(b.at(self) - a.at(self)) / frames / PerMs()}; };
    std::vector<DWORD> kinds{0}; if (l.draws) { kinds.push_back(On12Draws::All); for (unsigned n = 0; n < On12Draws::Count; ++n) kinds.push_back(1u << n); }
    std::map<DWORD, std::vector<double>> worker_ms, saved; for (int turn = 0; turn < 9; ++turn) for (DWORD k : kinds) { if (!k) continue; const double off = Run(0).first, on = Run(k).first; worker_ms[0].push_back(off); worker_ms[k].push_back(on); saved[k].push_back(off - on); }
    if (kinds.size() == 1) for (int turn = 0; turn < 9; ++turn) worker_ms[0].push_back(Run(0).first);
    for (auto& [k, v] : worker_ms) { std::sort(v.begin(), v.end()); auto& s = saved[k]; std::sort(s.begin(), s.end()); std::printf("switches %3lu: worker %6.3f ms a frame of %u draws (%.3f to %.3f)", k, v[v.size() / 2], draws, v.front(), v.back()); if (!s.empty()) std::printf("; off minus on %.3f (%.3f to %.3f)", s[s.size() / 2], s.front(), s.back()); std::printf("\n"); }
}
// What one kind of change costs a draw: the same draw 4,000 times a frame, plus that change.
using Kind = std::pair<const char*, std::function<void(int)>>;
static std::vector<Kind> Kinds(Lab& l) {
    auto* d = l.d.Get(); static float value[1024]; for (int n = 0; n < 1024; ++n) value[n] = .001f * n;
    return {
        {"nothing", [](int) {}},
        {"vertex buffer, 200 in turn", [&l, d](int n) { d->SetStreamSource(0, l.shapes[n % 200].Get(), 0, 32); }},
        {"vertex buffer, 2 in turn", [&l, d](int n) { d->SetStreamSource(0, l.shapes[n % 2].Get(), 0, 32); }},
        {"index buffer, 200 in turn", [&l, d](int n) { d->SetIndices(l.indices[n % 200].Get()); }},
        {"texture, 60 in turn", [&l, d](int n) { d->SetTexture(0, l.textures[n % 60].Get()); }},
        {"3 vertex constants", [&l, d](int n) { value[0] = float(n); d->SetVertexShaderConstantF(68, value, 3); }},
        {"3 vertex constants, same values", [&l, d](int) { value[0] = 1; d->SetVertexShaderConstantF(68, value, 3); }},
        {"1 pixel constant (166 in use)", [&l, d](int n) { value[0] = float(n % 7) * .1f; d->SetPixelShaderConstantF(0, value, 1); }},
        {"blending on and off", [&l, d](int n) { d->SetRenderState(D3DRS_ALPHABLENDENABLE, n & 1); }},
        {"a state to its own value", [&l, d](int) { d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE); }},
        {"alpha reference", [&l, d](int n) { d->SetRenderState(D3DRS_ALPHAREF, n & 255); }},
        {"sampler state", [&l, d](int n) { d->SetSamplerState(0, D3DSAMP_ADDRESSU, n & 1 ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP); }},
        {"pixel program", [&l, d](int n) { d->SetPixelShader(l.ps[8 + n % 8].Get()); }},
        {"vertex program", [&l, d](int n) { d->SetVertexShader(l.vs[n % 8].Get()); }},
    };
}
static void Same(Lab& l, const Kind& kind, int frames) {
    auto* d = l.d.Get();
    for (int f = 0; f < frames; ++f) {
        d->BeginScene(); d->SetRenderTarget(0, l.target.Get()); d->SetDepthStencilSurface(l.depth.Get()); d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
        d->SetVertexDeclaration(l.plain.Get()); d->SetVertexShader(l.vs[0].Get()); d->SetPixelShader(l.ps[8].Get()); d->SetStreamSource(0, l.shapes[0].Get(), 0, 32); d->SetIndices(l.indices[0].Get());
        for (int n = 0; n < 4000; ++n) { kind.second(n); d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 6, 0, 1); }
        d->EndScene(); d->Present(nullptr, nullptr, nullptr, nullptr);
    }
}
static void Parts(Lab& l, DWORD flags) {
    if (l.draws) l.draws(flags); Threads t; for (int n = 0; n < 40; ++n) { l.Frame(n, 4000); l.d->Present(nullptr, nullptr, nullptr, nullptr); } l.Finish(); const DWORD worker = Busiest(l, t, 4000); PerMs(); auto* d = l.d.Get();
    const auto kinds = Kinds(l);
    std::vector<std::vector<double>> ms(kinds.size()); constexpr int Frames = 15;
    for (int turn = 0; turn < 9; ++turn) for (std::size_t k = 0; k < kinds.size(); ++k) {
        const auto Run = [&](int frames) { Same(l, kinds[k], frames); l.Finish(); };
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); Run(1); const auto a = t.Read(); Run(Frames); const auto b = t.Read(); ms[k].push_back(double(b.at(worker) - a.at(worker)) / Frames / PerMs());
    }
    double none = 0; for (std::size_t k = 0; k < kinds.size(); ++k) { auto& v = ms[k]; std::sort(v.begin(), v.end()); if (!k) none = v[4]; std::printf("%-34s %6.0f ns a draw, %+6.0f\n", kinds[k].first, v[4] / 4000 * 1e6, (v[4] - none) / 4000 * 1e6); }
}
// Where the worker's time goes: module and address, plus the runtime's own caller.
static void Sample(Lab& l, const std::wstring& folder, DWORD flags, unsigned draws, unsigned kind) {
    const auto kinds = Kinds(l); const auto Go = [&](int n) { if (kind < kinds.size()) Same(l, kinds[kind], 1); else { l.Frame(n, draws); l.d->Present(nullptr, nullptr, nullptr, nullptr); } };
    if (l.draws) l.draws(flags); Threads t; for (int n = 0; n < 60; ++n) { l.Frame(n, draws); l.d->Present(nullptr, nullptr, nullptr, nullptr); } const DWORD worker = Busiest(l, t, draws); const HANDLE h = t.all[worker];
    struct Module { std::uintptr_t base, end; std::string name; }; std::vector<Module> modules; HMODULE raw[512]; DWORD bytes = 0; EnumProcessModules(GetCurrentProcess(), raw, sizeof raw, &bytes); Module own{};
    for (DWORD n = 0; n < bytes / sizeof(HMODULE); ++n) { MODULEINFO i{}; char name[128]{}; GetModuleInformation(GetCurrentProcess(), raw[n], &i, sizeof i); GetModuleBaseNameA(GetCurrentProcess(), raw[n], name, 128); modules.push_back({reinterpret_cast<std::uintptr_t>(i.lpBaseOfDll), reinterpret_cast<std::uintptr_t>(i.lpBaseOfDll) + i.SizeOfImage, name}); if (raw[n] == FixtureCard::Loaded()) own = modules.back(); }
    const auto* pe = reinterpret_cast<IMAGE_NT_HEADERS*>(own.base + reinterpret_cast<IMAGE_DOS_HEADER*>(own.base)->e_lfanew); const auto code_end = own.base + pe->OptionalHeader.BaseOfCode + pe->OptionalHeader.SizeOfCode;
    struct Row { std::uint32_t at, caller; }; std::vector<Row> rows; rows.reserve(100000); std::atomic<bool> stop{false}; timeBeginPeriod(1);
    std::thread sampler([&] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); ULONG64 before = 0; while (!stop && rows.size() < 99000) { const double until = Now() + .1; while (Now() < until) YieldProcessor(); ULONG64 c = 0; QueryThreadCycleTime(h, &c); if (c - before < 20000) { before = c; continue; } before = c;
        if (SuspendThread(h) == DWORD(-1)) break; CONTEXT x{}; x.ContextFlags = CONTEXT_CONTROL; Row row{}; if (GetThreadContext(h, &x)) { row.at = x.Eip; const auto* s = reinterpret_cast<const std::uintptr_t*>(x.Esp); MEMORY_BASIC_INFORMATION m{}; VirtualQuery(s, &m, sizeof m); const auto* end = reinterpret_cast<const std::uintptr_t*>(static_cast<char*>(m.BaseAddress) + m.RegionSize);
            for (int n = 0; n < 1024 && s + n < end; ++n) { const auto v = s[n]; if (v > own.base + 0x1010 && v < code_end) { const auto* p = reinterpret_cast<const unsigned char*>(v); if (p[-5] == 0xe8 || (p[-2] == 0xff && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xff && (p[-2] & 0x38) == 0x10) || (p[-6] == 0xff && (p[-5] & 0x38) == 0x10)) { row.caller = static_cast<std::uint32_t>(v); break; } } } }
        ResumeThread(h); if (row.at) rows.push_back(row); } });
    const double begin = Now(); int n = 0; while (Now() - begin < 8000) Go(n++ % 60); stop = true; sampler.join();
    std::ofstream out(folder + L"\\samples.txt"); out << "base " << own.base << "\n"; for (const auto& r : rows) { const Module* m = nullptr; for (const auto& x : modules) if (r.at >= x.base && r.at < x.end) m = &x; out << (m ? m->name : std::string("?")) << ' ' << (m ? r.at - m->base : r.at) << ' ' << (r.caller ? r.caller - own.base : 0) << "\n"; } std::printf("%zu samples of %d frames\n", rows.size(), n);
}
int wmain(int count, wchar_t** a) {
    if (count < 4) return 2; const std::wstring mode = a[3]; static auto* lab = new Lab; if (!lab->Create(a[1])) { std::printf("no device\n"); return 3; } const int value = count > 4 ? _wtoi(a[4]) : 0;
    if (mode == L"soak") { // value: switches; the same frames for a long time, no figures
        if (lab->draws) lab->draws(static_cast<DWORD>(value)); const double begin = Now(); int n = 0; while (Now() - begin < 90000) { for (int k = 0; k < 200; ++k) { lab->Frame(n++ % 60, 4000); lab->d->Present(nullptr, nullptr, nullptr, nullptr); } lab->Finish(); }
        std::printf("%d frames\n", n); std::fflush(stdout); ExitProcess(0); }
    if (mode == L"picture") Pictures(*lab); else if (mode == L"cost") Cost(*lab, value ? value : 40, 4000); else if (mode == L"parts") Parts(*lab, static_cast<DWORD>(value)); else if (mode == L"sample") Sample(*lab, a[2], static_cast<DWORD>(value % 100), 4000, value < 100 ? ~0u : value / 100 - 1); else return 2;
    std::printf("%d checks, %d failed\n", checks, failures); std::fflush(stdout); ExitProcess(failures ? 1 : 0);
}

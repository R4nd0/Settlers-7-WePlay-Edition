// The dissolve on a real Direct3D 9 device: two halves of one object add up to exactly the object, at every
// coverage, with a pixel program, with one that already reads its position, and without any; and
// everything is put back. Build (x86): cl /std:c++17 /EHsc /MT /W4 /WX /O2 remaster_dissolve_fixture.cpp
#include "remaster_dissolve.h"
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;
static int checks = 0;
#define REQUIRE(value) do { ++checks; if (!(value)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #value); std::exit(1); } } while (0)
static const char Source[] = R"(
float4 g_Colour:register(c3);
void VS(float4 p:POSITION,out float4 o:POSITION,out float2 uv:TEXCOORD0){o=float4(p.x*2-1,1-p.y*2,.5,1);uv=p.xy;}
float4 Plain(float2 uv:TEXCOORD0):COLOR{return g_Colour;}
float4 g_High:register(c156);
float4 High(float2 uv:TEXCOORD0):COLOR{return g_High;}
float4 Place(float2 uv:TEXCOORD0,float2 at:VPOS):COLOR{return float4(1,at.y/64,uv.x,1);}
)";
static std::vector<DWORD> Compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, message;
    if (FAILED(D3DCompile(Source, sizeof Source - 1, "dissolve", nullptr, nullptr, entry, target, 0, 0, &code, &message))) std::exit(2);
    const auto* first = static_cast<const DWORD*>(code->GetBufferPointer());
    return {first, first + code->GetBufferSize() / 4};
}

int main() {
    constexpr UINT Size = 64;
    // Every window of 8 x 8 holds every threshold once.
    for (unsigned y0 = 0; y0 < 64; ++y0) for (unsigned x0 = 0; x0 < 64; ++x0) {
        std::uint64_t seen = 0;
        for (unsigned k = 0; k < 64; ++k) seen |= 1ull << RemasterDissolve::Threshold(x0 + k % 8, y0 + k / 8, 11);
        REQUIRE(seen == ~0ull);
    }
    const HWND window = CreateWindowW(L"STATIC", L"", 0, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    ComPtr<IDirect3D9> d3d; d3d.Attach(Direct3DCreate9(D3D_SDK_VERSION)); REQUIRE(d3d);
    D3DPRESENT_PARAMETERS present{}; present.Windowed = TRUE; present.SwapEffect = D3DSWAPEFFECT_DISCARD; present.BackBufferFormat = D3DFMT_A8R8G8B8;
    present.BackBufferWidth = present.BackBufferHeight = Size; present.EnableAutoDepthStencil = TRUE; present.AutoDepthStencilFormat = D3DFMT_D24S8; present.hDeviceWindow = window;
    ComPtr<IDirect3DDevice9> device; REQUIRE(SUCCEEDED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &present, &device)));
    ComPtr<IDirect3DTexture9> target; ComPtr<IDirect3DSurface9> surface, copy;
    REQUIRE(SUCCEEDED(device->CreateTexture(Size, Size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &target, nullptr)) && SUCCEEDED(target->GetSurfaceLevel(0, &surface)));
    REQUIRE(SUCCEEDED(device->CreateOffscreenPlainSurface(Size, Size, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)));
    const auto vs_code = Compile("VS", "vs_3_0"), plain = Compile("Plain", "ps_3_0"), place = Compile("Place", "ps_3_0");
    ComPtr<IDirect3DVertexShader9> vs; ComPtr<IDirect3DPixelShader9> programs[3];
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vs_code.data(), &vs)) && SUCCEEDED(device->CreatePixelShader(plain.data(), &programs[0])) && SUCCEEDED(device->CreatePixelShader(place.data(), &programs[1])));
    for (size_t cut = 0; cut + 1 < plain.size(); ++cut) REQUIRE(RemasterDissolve::Patch({plain.begin(), plain.begin() + cut}).code.empty());
    auto indexed = plain; indexed[0] = 0xffff0200; REQUIRE(RemasterDissolve::Patch(indexed).code.empty());

    // Over a cycle of the jitter each pixel shows a version for its share of the frames, also over few frames in a row.
    for (unsigned phases : {8u, 18u, 23u, 32u, 72u}) for (unsigned n = 0; n <= 64; n += 4) for (unsigned pixel = 0; pixel < 64; ++pixel) for (unsigned frames : {phases, phases / 3 + 2}) {
        unsigned shown = 0;
        for (unsigned f = 0; f < frames; ++f) shown += RemasterDissolve::Threshold(pixel % 8, pixel / 8, RemasterDissolve::Shift(100 + f, phases)) < n;
        REQUIRE(std::abs(float(shown) / frames - n / 64.f) <= (frames == phases ? 1.f : 2.3f) / frames);
        REQUIRE(RemasterDissolve::Shift(100 + frames, phases) == RemasterDissolve::Shift(100 + frames + phases, phases));
    }
    RemasterDissolve::Dissolve dissolve;
    const float quad[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
    REQUIRE(SUCCEEDED(device->BeginScene())); device->SetRenderTarget(0, surface.Get()); device->SetFVF(D3DFVF_XYZ); device->SetVertexShader(vs.Get());
    // The picture counts: every pixel drawn adds 1/255 to red. Depth decides for the draw without a program.
    const float one[4]{1 / 255.f, 1 / 255.f, 1 / 255.f, 1 / 255.f};
    for (int kind = 0; kind < 3; ++kind) for (unsigned n = 1; n < 64; n += 7) for (unsigned shift : {0u, 29u}) {
        const DWORD parts[2] = {n << 8, n | 64 << 8};
        std::vector<unsigned char> seen[2];
        for (int part = 0; part < 2; ++part) {
            device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0);
            device->SetPixelShaderConstantF(3, one, 1); device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL); device->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
            device->SetRenderState(D3DRS_COLORWRITEENABLE, kind == 2 ? 0 : 15); device->SetPixelShader(programs[kind].Get());
            static float constants[2][224 * 4]; device->GetPixelShaderConstantF(0, constants[0], 224);
            REQUIRE(dissolve.Begin(device.Get(), parts[part], shift)); REQUIRE(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12))); dissolve.End(device.Get());
            device->GetPixelShaderConstantF(0, constants[1], 224);
            std::memcpy(constants[1] + RemasterDissolve::OwnConstant * 4, constants[0] + RemasterDissolve::OwnConstant * 4, 32);  // its own pair is not put back
            REQUIRE(!std::memcmp(constants[0], constants[1], sizeof constants[0]));
            ComPtr<IDirect3DPixelShader9> now; device->GetPixelShader(&now); REQUIRE(now == programs[kind]);
            if (kind == 2) {  // show what the depth holds
                device->SetRenderState(D3DRS_COLORWRITEENABLE, 15); device->SetRenderState(D3DRS_ZFUNC, D3DCMP_EQUAL); device->SetPixelShader(programs[0].Get());
                REQUIRE(dissolve.Equal(device.Get())); device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12); }
            REQUIRE(SUCCEEDED(device->GetRenderTargetData(surface.Get(), copy.Get())));
            D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(copy->LockRect(&lock, nullptr, D3DLOCK_READONLY)));
            for (UINT y = 0; y < Size; ++y) for (UINT x = 0; x < Size; ++x) seen[part].push_back(static_cast<const unsigned char*>(lock.pBits)[lock.Pitch * y + x * 4 + 2] != 0);
            copy->UnlockRect();
        }
        for (UINT k = 0; k < Size * Size; ++k) { const bool low = RemasterDissolve::Threshold(k % Size, k / Size, shift) < n; REQUIRE((seen[0][k] != 0) == low && (seen[1][k] != 0) == !low); }
    }
    REQUIRE(!dissolve.Begin(device.Get(), 64 << 8, 0) && !dissolve.counters.failed && !dissolve.counters.whole && dissolve.counters.programs == 3);
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL); REQUIRE(!dissolve.Equal(device.Get()));
    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_EQUAL); device->SetRenderState(D3DRS_ZENABLE, FALSE); REQUIRE(!dissolve.Equal(device.Get()));
    // A program that uses the own pair itself gets another one, and that one is put back; Change moves the range in place.
    const auto high = Compile("High", "ps_3_0"); ComPtr<IDirect3DPixelShader9> user; REQUIRE(SUCCEEDED(device->CreatePixelShader(high.data(), &user)));
    REQUIRE(RemasterDissolve::Patch(plain).constant == RemasterDissolve::OwnConstant && RemasterDissolve::Patch(high).constant != RemasterDissolve::OwnConstant);
    device->SetPixelShader(user.Get()); device->SetPixelShaderConstantF(RemasterDissolve::OwnConstant, one, 1);
    static float before[224 * 4], after[224 * 4]; device->GetPixelShaderConstantF(0, before, 224);
    device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0);
    REQUIRE(dissolve.Begin(device.Get(), 20 << 8, 3)); device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12);
    REQUIRE(dissolve.Change(device.Get(), 20 | 64 << 8, 3)); device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12); dissolve.End(device.Get());
    device->GetPixelShaderConstantF(0, after, 224); REQUIRE(!std::memcmp(before, after, sizeof before));
    REQUIRE(SUCCEEDED(device->GetRenderTargetData(surface.Get(), copy.Get())));
    { D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(copy->LockRect(&lock, nullptr, D3DLOCK_READONLY)));
      for (UINT y = 0; y < Size; ++y) for (UINT x = 0; x < Size; ++x) REQUIRE(static_cast<const unsigned char*>(lock.pBits)[lock.Pitch * y + x * 4 + 2] == 1);
      copy->UnlockRect(); }
    device->EndScene();
    std::printf("{\"passed\":true,\"checks\":%d}\n", checks);
}

// Shadow cascades on a real Direct3D 9 device: the changed program samples as the game's does in the middle of a
// box and as far apart as the next cascade at its faces, smoothly between; the fade starts
// earlier and ends where it did; and everything is put back. Build (x86): cl /std:c++17 /EHsc /MT /W4 /WX /O2 remaster_shadow_fixture.cpp
#include "remaster_shadow.h"
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;
static int checks = 0;
#define REQUIRE(value) do { ++checks; if (!(value)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #value); std::exit(1); } } while (0)

// Own stand-in with the names, registers and inputs of the game's program. The shadow map is a slope, so the
// difference of two samples shows how far apart they lie.
static const char Source[] = R"(
sampler2D g_DepthMap:register(s0);sampler2D g_ShadowMap:register(s1);float4 g_KernelRadius:register(c33);float4 g_FadeoutTransform:register(c47);float2 g_Step:register(c57);float4 g_EyeProj:register(c81);
float4 g_Frustum[4]:register(c72);
void VS(float4 p:POSITION,out float4 o:POSITION,out float2 uv:TEXCOORD0,out float3 ray:TEXCOORD1){
    o=float4(p.x*2-1-1./64,1-p.y*2+1./64,.5,1);uv=p.xy;ray=lerp(lerp(g_Frustum[0],g_Frustum[1],p.x),lerp(g_Frustum[2],g_Frustum[3],p.x),p.y).xyz;}
float4 PS(float2 uv:TEXCOORD0,float3 ray:TEXCOORD1):COLOR{
    float d=tex2D(g_DepthMap,uv).x;float3 at=d*ray+g_EyeProj.xyz;float fade=saturate(d*g_FadeoutTransform.x+g_FadeoutTransform.y);
    float2 side=g_KernelRadius.x*g_Step;
    return float4(fade*(tex2D(g_ShadowMap,at.xy+side).x-tex2D(g_ShadowMap,at.xy-side).x)*(at.z<1.5),fade,0,1);}
float4 Other(float2 uv:TEXCOORD0):COLOR{return tex2D(g_DepthMap,uv);}
)";
static std::vector<DWORD> Compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, message;
    if (FAILED(D3DCompile(Source, sizeof Source - 1, "cascade", nullptr, nullptr, entry, target, 0, 0, &code, &message))) {
        std::fprintf(stderr, "%s\n", message ? static_cast<const char*>(message->GetBufferPointer()) : entry); std::exit(1); }
    const auto* first = static_cast<const DWORD*>(code->GetBufferPointer());
    return {first, first + code->GetBufferSize() / 4};
}

int main() {
    constexpr UINT Size = 64;
    const HWND window = CreateWindowW(L"STATIC", L"", 0, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    ComPtr<IDirect3D9> d3d; d3d.Attach(Direct3DCreate9(D3D_SDK_VERSION)); REQUIRE(d3d);
    D3DPRESENT_PARAMETERS present{}; present.Windowed = TRUE; present.SwapEffect = D3DSWAPEFFECT_DISCARD; present.BackBufferFormat = D3DFMT_A8R8G8B8;
    present.BackBufferWidth = present.BackBufferHeight = Size; present.hDeviceWindow = window;
    ComPtr<IDirect3DDevice9> device; REQUIRE(SUCCEEDED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &present, &device)));
    ComPtr<IDirect3DTexture9> target, depth, shadow; ComPtr<IDirect3DSurface9> surface, copy;
    REQUIRE(SUCCEEDED(device->CreateTexture(Size, Size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A32B32G32R32F, D3DPOOL_DEFAULT, &target, nullptr)));
    REQUIRE(SUCCEEDED(target->GetSurfaceLevel(0, &surface)));
    REQUIRE(SUCCEEDED(device->CreateOffscreenPlainSurface(Size, Size, D3DFMT_A32B32G32R32F, D3DPOOL_SYSTEMMEM, &copy, nullptr)));
    const auto fill = [&](ComPtr<IDirect3DTexture9>& texture, UINT wide, auto value) {
        REQUIRE(SUCCEEDED(device->CreateTexture(wide, 1, 1, 0, D3DFMT_R32F, D3DPOOL_MANAGED, &texture, nullptr)));
        D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(texture->LockRect(0, &lock, nullptr, 0)));
        for (UINT x = 0; x < wide; ++x) static_cast<float*>(lock.pBits)[x] = value(x);
        texture->UnlockRect(0); };
    fill(depth, 1, [](UINT) { return .5f; }); fill(shadow, 1024, [](UINT x) { return (x + .5f) / 1024; });
    const auto vs_code = Compile("VS", "vs_3_0"), ps_code = Compile("PS", "ps_3_0"), other = Compile("Other", "ps_3_0");
    ComPtr<IDirect3DVertexShader9> vs; ComPtr<IDirect3DPixelShader9> ps;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vs_code.data(), &vs)) && SUCCEEDED(device->CreatePixelShader(ps_code.data(), &ps)));

    RemasterShadow::Kind kind;
    REQUIRE(!RemasterShadow::Patch(ps_code, kind).empty() && kind == RemasterShadow::Kind::Cascade);
    REQUIRE(RemasterShadow::Patch(other, kind).empty() && kind == RemasterShadow::Kind::Other);
    for (size_t cut = 0; cut + 1 < ps_code.size(); ++cut) REQUIRE(RemasterShadow::Patch({ps_code.begin(), ps_code.begin() + cut}, kind).empty());
    float wide[4]{-250, 4, -125, 4};
    REQUIRE(RemasterShadow::Wider(wide, .5f) && std::fabs(.016f * wide[0] + wide[1]) < 1e-5f && std::fabs(.008f * wide[0] + wide[1] - 1) < 1e-5f);
    float odd[4]{0, 1, 0, 0}; REQUIRE(!RemasterShadow::Wider(odd, .5f));

    // Depth .5 everywhere, so the place in box 1 is the place in the picture. Box 2 is three times as wide.
    const float rays[2][16] = {{0, 0, 1, 0, 2, 0, 1, 0, 0, 2, 1, 0, 2, 2, 1, 0}, {0, 0, 1, 0, 2 / 3.f, 0, 1, 0, 0, 2 / 3.f, 1, 0, 2 / 3.f, 2 / 3.f, 1, 0}};
    const float eye[4] = {0, 0, 0, 1}, fade[4]{-1, 1.55f, 0, 0}, radius[2][4] = {{4, 4, 0, 0}, {3, 3, 0, 0}}, step[4] = {1 / 512.f, 1 / 512.f, 1 / 512.f, 1 / 512.f};
    const float quad[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0}, ratio = 3 * 3 / 4.f;
    RemasterShadow::Cascades cascades; cascades.settings.fade_start = .2f;
    REQUIRE(SUCCEEDED(device->BeginScene())); device->SetRenderTarget(0, surface.Get());
    device->SetFVF(D3DFVF_XYZ); device->SetVertexShader(vs.Get()); device->SetTexture(0, depth.Get()); device->SetTexture(1, shadow.Get());
    for (DWORD s : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV}) device->SetSamplerState(1, D3DSAMPLERSTATETYPE(s), D3DTADDRESS_CLAMP);
    device->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_POINT); device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); device->SetRenderState(D3DRS_ZENABLE, 0);
    device->SetRenderState(D3DRS_STENCILENABLE, 1); device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS); device->SetPixelShader(ps.Get());
    device->SetPixelShaderConstantF(47, fade, 1); device->SetPixelShaderConstantF(57, step, 1); device->SetPixelShaderConstantF(81, eye, 1);
    std::vector<float> spread[3], faded[3];  // the game's; box 1 in the first frame, when box 2 is not known; in the second
    for (int frame = 0; frame < 3; ++frame) for (int k = 0; k < 2; ++k) {
        device->SetVertexShaderConstantF(72, rays[k], 4); device->SetPixelShaderConstantF(33, radius[k], 1); device->SetRenderState(D3DRS_STENCILREF, k + 1);
        DWORD before[210]{}, after[210]{}; static float constants[2][224 * 4];
        for (DWORD s = 7; s < 210; ++s) device->GetRenderState(D3DRENDERSTATETYPE(s), &before[s]);
        device->GetPixelShaderConstantF(0, constants[0], 224);
        if (frame) REQUIRE(cascades.Begin(device.Get(), ps.Get(), frame));
        REQUIRE(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12)));
        if (frame) cascades.End(device.Get());
        for (DWORD s = 7; s < 210; ++s) device->GetRenderState(D3DRENDERSTATETYPE(s), &after[s]);
        device->GetPixelShaderConstantF(0, constants[1], 224);
        REQUIRE(!std::memcmp(before, after, sizeof before) && !std::memcmp(constants[0], constants[1], sizeof constants[0]));
        ComPtr<IDirect3DPixelShader9> now; device->GetPixelShader(&now); REQUIRE(now == ps);
        if (k) continue;
        REQUIRE(SUCCEEDED(device->GetRenderTargetData(surface.Get(), copy.Get())));
        D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(copy->LockRect(&lock, nullptr, D3DLOCK_READONLY)));
        for (UINT x = 0; x < Size; ++x) { const auto* p = reinterpret_cast<const float*>(static_cast<const char*>(lock.pBits) + lock.Pitch * (Size / 2)) + x * 4; faded[frame].push_back(p[1]); spread[frame].push_back(p[0] / p[1]); }
        copy->UnlockRect();
    }
    device->EndScene();
    REQUIRE(cascades.counters.softened == 1 && cascades.counters.draws == 4 && cascades.counters.lone == 3 && !cascades.counters.failed && std::fabs(cascades.counters.ratio - ratio) < .001f);
    const float end = 1.55f, start = end * .2f, all = (end - .5f) / (end - start), own = 2 * 4 / 512.f;
    for (UINT x = 3; x < 61; ++x) {
        const float at = (x + .5f) / Size, t = (std::min)(1.f, (std::min)(at, 1 - at) / cascades.settings.band), want = own * (ratio + (1 - ratio) * t * t * (3 - 2 * t));
        REQUIRE(std::fabs(faded[0][x] - 1) < 1e-5f && std::fabs(faded[1][x] - all) < 1e-4f && std::fabs(faded[2][x] - all) < 1e-4f);
        REQUIRE(std::fabs(spread[0][x] - own) < .0021f && std::fabs(spread[1][x] - own) < .0021f && std::fabs(spread[2][x] - want) < .0021f);
    }
    REQUIRE(spread[2][3] > own * 1.9f);
    std::printf("{\"passed\":true,\"checks\":%d,\"spread\":[%.4f,%.4f]}\n", checks, spread[2][32], spread[2][3]);
}

// Mixed shadow cascades on a real Direct3D 9 device: the changed program gives the game's own result away from
// a border, the other cascade's at it, and a smooth share between; everything that was
// set for it is put back. Build (x86): cl /std:c++17 /EHsc /MT /W4 /WX /O2 remaster_shadow_mix_fixture.cpp
#include "remaster_shadow_mix.h"
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;
static int checks = 0;
#define REQUIRE(value) do { ++checks; if (!(value)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #value); std::exit(1); } } while (0)

// Own stand-in with the names, registers and inputs of the game's program. The shadow is one value per cascade.
static const char Source[] = R"(
sampler2D g_DepthMap:register(s0);sampler2D g_ShadowMap:register(s1);float4 g_FadeoutTransform:register(c47);float4 g_EyeProj:register(c81);
float4 g_Frustum[4]:register(c72);
void VS(float4 p:POSITION,out float4 o:POSITION,out float2 uv:TEXCOORD0,out float3 ray:TEXCOORD1){
    o=float4(p.x*2-1-1./64,1-p.y*2+1./64,.5,1);uv=p.xy;ray=lerp(lerp(g_Frustum[0],g_Frustum[1],p.x),lerp(g_Frustum[2],g_Frustum[3],p.x),p.y).xyz;}
float4 PS(float2 uv:TEXCOORD0,float3 ray:TEXCOORD1):COLOR{
    float d=tex2D(g_DepthMap,uv).x;float3 at=d*ray+g_EyeProj.xyz;float fade=saturate(d*g_FadeoutTransform.x+g_FadeoutTransform.y);
    return float4((fade*(1-tex2D(g_ShadowMap,at.xy).x)*(at.z<1.5)).xxx,1);}
float4 Mark(float2 uv:TEXCOORD0,float3 ray:TEXCOORD1):COLOR{float3 at=tex2D(g_DepthMap,uv).x*ray+g_EyeProj.xyz;clip(at);clip(1-at);return 0;}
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
    present.BackBufferWidth = present.BackBufferHeight = Size; present.EnableAutoDepthStencil = TRUE; present.AutoDepthStencilFormat = D3DFMT_D24S8; present.hDeviceWindow = window;
    ComPtr<IDirect3DDevice9> device; REQUIRE(SUCCEEDED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &present, &device)));
    ComPtr<IDirect3DTexture9> target, depth, shadow[2]; ComPtr<IDirect3DSurface9> surface, copy;
    REQUIRE(SUCCEEDED(device->CreateTexture(Size, Size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &target, nullptr)));
    REQUIRE(SUCCEEDED(target->GetSurfaceLevel(0, &surface)));
    REQUIRE(SUCCEEDED(device->CreateOffscreenPlainSurface(Size, Size, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)));
    const auto fill = [&](ComPtr<IDirect3DTexture9>& texture, float value) {
        REQUIRE(SUCCEEDED(device->CreateTexture(1, 1, 1, 0, D3DFMT_R32F, D3DPOOL_MANAGED, &texture, nullptr)));
        D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(texture->LockRect(0, &lock, nullptr, 0)));
        *static_cast<float*>(lock.pBits) = value; texture->UnlockRect(0); };
    fill(depth, .5f); fill(shadow[0], .8f); fill(shadow[1], .2f);  // results .2 and .8
    const auto vs_code = Compile("VS", "vs_3_0"), ps_code = Compile("PS", "ps_3_0"), mark_code = Compile("Mark", "ps_3_0");
    ComPtr<IDirect3DVertexShader9> vs; ComPtr<IDirect3DPixelShader9> ps, mark;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vs_code.data(), &vs)));
    REQUIRE(SUCCEEDED(device->CreatePixelShader(ps_code.data(), &ps)) && SUCCEEDED(device->CreatePixelShader(mark_code.data(), &mark)));

    RemasterShadow::Kind kind;
    REQUIRE(!RemasterShadowMix::PatchMix(ps_code, kind).empty() && kind == RemasterShadow::Kind::Cascade);
    REQUIRE(RemasterShadowMix::PatchMix(mark_code, kind).empty() && kind == RemasterShadow::Kind::Other);
    for (size_t cut = 0; cut + 1 < ps_code.size(); ++cut) REQUIRE(RemasterShadowMix::PatchMix({ps_code.begin(), ps_code.begin() + cut}, kind).empty());

    float wide[4]{-250, 4, -125, 4};
    REQUIRE(RemasterShadow::Wider(wide, .5f) && std::fabs(.016f * wide[0] + wide[1]) < 1e-5f && std::fabs(.008f * wide[0] + wide[1] - 1) < 1e-5f);
    float odd[4]{0, 1, 0, 0}; REQUIRE(!RemasterShadow::Wider(odd, .5f));

    // Depth .5 everywhere, so a place is a plain function of the pixel: box 1 spans the left half of
    // the picture, box 2 all of it; y and z lie in the middle of both.
    const float rays[2][16] = {{0, .6f, 1, 0, 4, .6f, 1, 0, 0, 1.4f, 1, 0, 4, 1.4f, 1, 0}, {-.05f, .8f, 1, 0, 1.95f, .8f, 1, 0, -.05f, 1.2f, 1, 0, 1.95f, 1.2f, 1, 0}};
    const float eye[2][4] = {{0, 0, 0, 1}, {.025f, 0, 0, 1}}, fade[4]{-1, 1.55f, 0, 0};
    const float quad[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
    RemasterShadowMix::Mixer cascades; cascades.settings.fade_start = .2f;
    std::vector<int> pictures[2];
    for (int blend = 0; blend < 2; ++blend) {
        REQUIRE(SUCCEEDED(device->BeginScene())); device->SetRenderTarget(0, surface.Get());
        device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0);
        device->SetFVF(D3DFVF_XYZ); device->SetVertexShader(vs.Get()); device->SetTexture(0, depth.Get()); device->SetPixelShaderConstantF(47, fade, 1);
        for (const auto& [state, value] : {std::pair<D3DRENDERSTATETYPE, DWORD>{D3DRS_ZENABLE, 0}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_STENCILENABLE, 1}, {D3DRS_ALPHABLENDENABLE, 0},
                                           {D3DRS_SRCBLEND, D3DBLEND_ZERO}, {D3DRS_DESTBLEND, D3DBLEND_ONE}, {D3DRS_COLORWRITEENABLE, 0}, {D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE}}) device->SetRenderState(state, value);
        device->SetPixelShader(mark.Get());
        for (DWORD k = 2; k; --k) {  // the nearer cascade keeps what both hold
            device->SetVertexShaderConstantF(72, rays[k - 1], 4); device->SetPixelShaderConstantF(81, eye[k - 1], 1); device->SetRenderState(D3DRS_STENCILREF, k);
            REQUIRE(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12))); }
        device->SetRenderState(D3DRS_COLORWRITEENABLE, 15); device->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP); device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
        device->SetPixelShader(ps.Get());
        for (DWORD k = 0; k < 2; ++k) {
            device->SetVertexShaderConstantF(72, rays[k], 4); device->SetPixelShaderConstantF(81, eye[k], 1); device->SetTexture(1, shadow[k].Get()); device->SetRenderState(D3DRS_STENCILREF, k + 1);
            DWORD before[210]{}, after[210]{}; static float constants[2][224 * 4];
            for (DWORD s = 7; s < 210; ++s) device->GetRenderState(D3DRENDERSTATETYPE(s), &before[s]);
            device->GetPixelShaderConstantF(0, constants[0], 224);
            if (blend) REQUIRE(cascades.Begin(device.Get(), ps.Get(), 7));
            REQUIRE(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, 12)));
            if (blend) cascades.End(device.Get());
            for (DWORD s = 7; s < 210; ++s) device->GetRenderState(D3DRENDERSTATETYPE(s), &after[s]);
            device->GetPixelShaderConstantF(0, constants[1], 224);
            REQUIRE(!std::memcmp(before, after, sizeof before) && !std::memcmp(constants[0], constants[1], sizeof constants[0]));
            ComPtr<IDirect3DPixelShader9> now; device->GetPixelShader(&now); REQUIRE(now == ps);
        }
        device->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS); device->EndScene();
        REQUIRE(SUCCEEDED(device->GetRenderTargetData(surface.Get(), copy.Get())));
        D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(copy->LockRect(&lock, nullptr, D3DLOCK_READONLY)));
        for (UINT x = 0; x < Size; ++x) { const auto* p = static_cast<const unsigned char*>(lock.pBits) + lock.Pitch * (Size / 2) + x * 4; pictures[blend].push_back(p[2]); if (x && x < 62) REQUIRE(p[3] == 255); }
        copy->UnlockRect();
    }
    REQUIRE(cascades.counters.blended == 1 && cascades.counters.draws == 2 && cascades.counters.lone == 1 && !cascades.counters.failed);
    int jump[2]{};
    const float end = 1.55f, start = end * .2f, faded = (std::min)(1.f, (end - .5f) / (end - start));
    for (UINT x = 1; x < 62; ++x) {
        const float at = (x + .5f) / Size, place = at * 2, inside = (std::min)(place, 1 - place), own = (std::min)(at, 1 - at);
        const auto smooth = [&](float v) { const float t = (std::min)(1.f, (std::max)(0.f, v / cascades.settings.band)); return t * t * (3 - 2 * t); };
        const float share = inside < 0 ? 1 : (1 - smooth(inside)) * smooth(own), want = (.2f + .6f * share) * faded * 255;
        if (std::fabs(pictures[1][x] - want) > 2) std::fprintf(stderr, "x %u: %d, expected %.1f\n", x, pictures[1][x], want);
        REQUIRE(std::fabs(pictures[1][x] - want) <= 2);
        if (std::fabs(place - 1) > .04f) REQUIRE(std::abs(pictures[0][x] - (place < 1 ? 51 : 204)) <= 1);
        if (x > 1) for (int n = 0; n < 2; ++n) jump[n] = (std::max)(jump[n], std::abs(pictures[n][x] - pictures[n][x - 1]));
    }
    REQUIRE(jump[0] > 140 && jump[1] < 40);
    std::printf("{\"passed\":true,\"checks\":%d,\"largest_step_of_255\":[%d,%d]}\n", checks, jump[0], jump[1]);
}

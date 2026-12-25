// The larger tree cards on a real Direct3D 9 device, with an own stand-in for the game's drawing: the same place and
// size as the game's card, smooth coverage that every smaller level keeps, no black at an edge, no neighbour touched,
// light divided by coverage, and every state put back. Build (x86): cl /std:c++17 /EHsc /MT /W4 /WX /O2 remaster_cards_fixture.cpp
#include "remaster_cards.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;
static int checks = 0;
#define REQUIRE(value) do { ++checks; if (!(value)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #value); std::exit(1); } } while (0)

// A tilted card with a hole, drawn as the game does it: alpha 1 where something is, a light value in all channels.
static const char Text[] = R"(
sampler2D g_BranchDiffuseMap:register(s0);sampler2D g_BranchDetailMap:register(s2);float4 g_Misc:register(c80);
float4 Shift:register(c0);
void VS(float p:POSITION,out float4 o:POSITION,out float2 uv:TEXCOORD0){float2 c=float2(p==1||p==2,p>=2);o=float4(c*2-1+Shift.xy,.5,1);uv=float2(c.x,1-c.y);}
float4x4 g_Object2ViewTM:register(c68);float4x4 g_View2ClipTM:register(c64);
void Deep(float p:POSITION,out float4 o:POSITION,out float2 uv:TEXCOORD0){float2 c=float2(p==1||p==2,p>=2);o=mul(g_View2ClipTM,mul(g_Object2ViewTM,float4(c*2-1,Shift.z,1)));uv=float2(c.x,1-c.y);}
float4 PS(float2 uv:TEXCOORD0):COLOR{float2 q=uv-float2(.55,.4);float r=length(q);clip(.3-r);clip(r-.08+.03*q.x);if(g_Misc.x<=0)return float4(.2,.6,.4,1)*tex2D(g_BranchDiffuseMap,0).a;if(g_Misc.x<=1)return uv.x<.5?.5:1;
    return .5*(g_Misc.z?tex2D(g_BranchDetailMap,uv).x:1);}
float4 Post(float2 uv:TEXCOORD0):COLOR{return tex2D(g_BranchDiffuseMap,uv)*(g_Misc.y+1);}
float4 Other(float2 uv:TEXCOORD0):COLOR{return 1;}
)";
static std::vector<DWORD> Compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, message;
    if (FAILED(D3DCompile(Text, sizeof Text - 1, "cards", nullptr, nullptr, entry, target, 0, 0, &code, &message))) { std::fprintf(stderr, "%s\n", message ? static_cast<const char*>(message->GetBufferPointer()) : entry); std::exit(1); }
    const auto* first = static_cast<const DWORD*>(code->GetBufferPointer()); return {first, first + code->GetBufferSize() / 4};
}
struct Picture { UINT size = 0; std::vector<unsigned char> texels; const unsigned char* At(UINT x, UINT y) const { return &texels[(y * size + x) * 4]; } };
static Picture Read(IDirect3DDevice9* device, IDirect3DBaseTexture9* base, UINT level) {
    ComPtr<IDirect3DTexture9> texture; REQUIRE(base && SUCCEEDED(base->QueryInterface(IID_PPV_ARGS(&texture)))); D3DSURFACE_DESC d{}; REQUIRE(SUCCEEDED(texture->GetLevelDesc(level, &d)));
    ComPtr<IDirect3DSurface9> from, copy; texture->GetSurfaceLevel(level, &from); REQUIRE(SUCCEEDED(device->CreateOffscreenPlainSurface(d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr)) && SUCCEEDED(device->GetRenderTargetData(from.Get(), copy.Get())));
    D3DLOCKED_RECT lock{}; REQUIRE(SUCCEEDED(copy->LockRect(&lock, nullptr, D3DLOCK_READONLY))); Picture p; p.size = d.Width; p.texels.resize(d.Width * d.Height * 4u);
    for (UINT y = 0; y < d.Height; ++y) std::memcpy(&p.texels[y * d.Width * 4u], static_cast<char*>(lock.pBits) + y * lock.Pitch, d.Width * 4u);
    return p;
}

static void Run(IDirect3DDevice9* device, const std::vector<DWORD>& vs_code, const std::vector<DWORD>& ps_code, const std::vector<DWORD>& post_code, const std::vector<DWORD>& other_code, UINT card_size, UINT atlas_size, UINT cell_size, bool shaded) {
    RemasterCards::Cards cards; cards.sun = 1;
    {
        ComPtr<IDirect3DVertexShader9> vs; ComPtr<IDirect3DPixelShader9> ps, post, other; REQUIRE(SUCCEEDED(device->CreateVertexShader(vs_code.data(), &vs)) && SUCCEEDED(device->CreatePixelShader(ps_code.data(), &ps)));
        REQUIRE(SUCCEEDED(device->CreatePixelShader(post_code.data(), &post)) && SUCCEEDED(device->CreatePixelShader(other_code.data(), &other)));
        const D3DVERTEXELEMENT9 elements[]{{0, 0, D3DDECLTYPE_FLOAT1, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}; ComPtr<IDirect3DVertexDeclaration9> declaration; REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(elements, &declaration)));
        ComPtr<IDirect3DVertexBuffer9> corners; ComPtr<IDirect3DIndexBuffer9> order; void* p = nullptr;
        REQUIRE(SUCCEEDED(device->CreateVertexBuffer(16, 0, 0, D3DPOOL_MANAGED, &corners, nullptr)) && SUCCEEDED(corners->Lock(0, 0, &p, 0))); const float numbers[]{0, 1, 2, 3}; std::memcpy(p, numbers, 16); corners->Unlock();
        REQUIRE(SUCCEEDED(device->CreateIndexBuffer(12, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &order, nullptr)) && SUCCEEDED(order->Lock(0, 0, &p, 0))); const WORD index[]{0, 1, 2, 0, 2, 3}; std::memcpy(p, index, 12); order->Unlock();
        ComPtr<IDirect3DTexture9> leaf, scratch, shade, atlas[2]; ComPtr<IDirect3DSurface9> scratch_surface, shade_surface, atlas_surface[2], depth, back, back_depth;
        REQUIRE(SUCCEEDED(device->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &leaf, nullptr))); D3DLOCKED_RECT lock{}; leaf->LockRect(0, &lock, nullptr, 0); *static_cast<DWORD*>(lock.pBits) = 0xffffffff; leaf->UnlockRect(0);
        const auto target = [&](UINT size, ComPtr<IDirect3DTexture9>& t, ComPtr<IDirect3DSurface9>& s) { REQUIRE(SUCCEEDED(device->CreateTexture(size, size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t, nullptr)) && SUCCEEDED(t->GetSurfaceLevel(0, &s))); };
        target(card_size, scratch, scratch_surface); target(card_size, shade, shade_surface); target(atlas_size, atlas[0], atlas_surface[0]); target(atlas_size, atlas[1], atlas_surface[1]);
        REQUIRE(SUCCEEDED(device->CreateDepthStencilSurface(card_size, card_size, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &depth, nullptr))); device->GetRenderTarget(0, &back); device->GetDepthStencilSurface(&back_depth);
        device->SetVertexShader(vs.Get()); device->SetVertexDeclaration(declaration.Get()); device->SetStreamSource(0, corners.Get(), 0, 4); device->SetIndices(order.Get()); device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        for (auto& s : atlas_surface) { device->SetRenderTarget(0, s.Get()); device->SetDepthStencilSurface(nullptr); device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0); }
        const auto draw = [&] {
            const auto once = [&] { return device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2); };
            REQUIRE(SUCCEEDED(once()));
            ComPtr<IDirect3DSurface9> rt[2], z[2]; ComPtr<IDirect3DPixelShader9> program[2]; ComPtr<IDirect3DBaseTexture9> texture[2][2]; D3DVIEWPORT9 view[2]{}; float constant[2][8]{}; DWORD states[2][8]{};
            const auto look = [&](int n) { device->GetRenderTarget(0, &rt[n]); device->GetDepthStencilSurface(&z[n]); device->GetPixelShader(&program[n]); device->GetViewport(&view[n]); device->GetPixelShaderConstantF(0, constant[n], 2);
                for (DWORD s = 0; s < 2; ++s) { device->GetTexture(s, &texture[n][s]); device->GetSamplerState(s, D3DSAMP_MINFILTER, &states[n][s * 4]); device->GetSamplerState(s, D3DSAMP_MIPFILTER, &states[n][s * 4 + 1]); device->GetSamplerState(s, D3DSAMP_ADDRESSU, &states[n][s * 4 + 2]); device->GetSamplerState(s, D3DSAMP_MAGFILTER, &states[n][s * 4 + 3]); } };
            const float before[8]{1, 2, 3, 4, 5, 6, 7, 8}; device->SetPixelShaderConstantF(0, before, 2); look(0);
            if (cards.Target(device)) cards.Drew(device, once);
            look(1); REQUIRE(rt[0] == rt[1] && z[0] == z[1] && program[0] == program[1] && texture[0][0] == texture[1][0] && texture[0][1] == texture[1][1]);
            REQUIRE(!std::memcmp(&view[0], &view[1], sizeof view[0]) && !std::memcmp(constant[0], constant[1], 32) && !std::memcmp(states[0], states[1], sizeof states[0])); };
        const auto card = [&](UINT cell) {
            for (int step = 0; step < 5; ++step) for (int pass = step && shaded ? 0 : 1; pass < 2; ++pass) {
                const float misc[4]{pass ? step ? 2.f : 0.f : 1.f, 0, shaded ? 1.f : 0.f, 0}, model[4]{0, 0, 0, 0}, half[4]{-1.f / 64, 1.f / 64, 0, 0}; device->SetVertexShaderConstantF(0, model, 1); device->SetPixelShaderConstantF(80, misc, 1);
                device->SetTexture(2, nullptr); device->SetRenderTarget(0, pass ? scratch_surface.Get() : shade_surface.Get()); device->SetDepthStencilSurface(depth.Get()); device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0); device->SetRenderState(D3DRS_ZENABLE, TRUE);
                device->SetTexture(0, leaf.Get()); if (pass && step && shaded) device->SetTexture(2, shade.Get()); device->SetPixelShader(ps.Get()); draw(); if (!pass) continue;
                device->SetRenderTarget(0, atlas_surface[step != 0].Get()); device->SetDepthStencilSurface(nullptr); device->SetRenderState(D3DRS_ZENABLE, FALSE); const D3DVIEWPORT9 at{cell % 18 * cell_size, atlas_size - (cell / 18 + 1) * cell_size, cell_size, cell_size, 0, 1}; device->SetViewport(&at);
                device->SetTexture(0, scratch.Get()); device->SetPixelShader(post.Get()); device->SetVertexShaderConstantF(0, half, 1);  // the game moves this quad only
                if (step) device->SetRenderState(D3DRS_COLORWRITEENABLE, 1u << (step - 1)); draw(); device->SetRenderState(D3DRS_COLORWRITEENABLE, 15); device->SetTexture(0, nullptr); } };
        device->BeginScene();
        for (UINT cell = 0; cell < 20; ++cell) card(cell == 19 ? 40 : cell);
        REQUIRE(cards.counters.failed == 0 && cards.counters.cells == 20 && cards.counters.kept == 100 && cards.counters.drawn == (shaded ? 180u : 100u) && !cards.Ready() && !cards.Own(atlas[0].Get()));
        cards.Frame(); REQUIRE(cards.Ready() && cards.Own(atlas[0].Get()) && cards.Own(atlas[1].Get()) && !cards.Own(scratch.Get()) && !cards.Own(nullptr));
        device->EndScene();

        const Picture game = Read(device, atlas[0].Get(), 0), own = Read(device, cards.Own(atlas[0].Get()), 0), light = Read(device, cards.Own(atlas[1].Get()), 0);
        REQUIRE(own.size == 2048 && light.size == 1024);
        struct Shape { double area = 0, x = 0, y = 0; };
        const auto shape = [&](const Picture& p, UINT cell) { Shape s; const double size = double(cell_size) * p.size / atlas_size, left = cell % 18 * size, top = p.size - (cell / 18 + 1) * size;
            for (UINT y = 0; y < p.size; ++y) for (UINT x = 0; x < p.size; ++x) { const double u = x + .5 - left, v = y + .5 - top; if (u < 0 || v < 0 || u >= size || v >= size) continue; const double a = p.At(x, y)[3] / 255.; s.area += a; s.x += a * u; s.y += a * v; }
            s.x /= s.area * size; s.y /= s.area * size; s.area /= size * size; return s; };
        // Where the shape really lies. The game's own card is up to half of its texel off; the larger one an eighth of that.
        Shape real; for (int y = 0; y < 1000; ++y) for (int x = 0; x < 1000; ++x) { const double u = (x + .5) / 1000, v = (y + .5) / 1000, r = std::hypot(u - .55, v - .4); if (r <= .3 && r >= .08 - .03 * (u - .55)) { ++real.area; real.x += u; real.y += v; } }
        real.x /= real.area; real.y /= real.area; real.area /= 1e6;
        for (UINT cell : {0u, 7u, 40u}) {
            const Shape a = shape(game, cell), b = shape(own, cell);
            REQUIRE(std::fabs(real.x - b.x) < .0025 && std::fabs(real.y - b.y) < .0025 && std::fabs(real.area - b.area) < .002);
            REQUIRE(std::fabs(a.x - b.x) < .02 && std::fabs(a.y - b.y) < .02 && std::fabs(a.area - b.area) < .01);
            for (UINT level = 1; level < RemasterCards::Levels[0]; ++level) { const Shape c = shape(Read(device, cards.Own(atlas[0].Get()), level), cell);
                                REQUIRE(std::fabs(c.x - real.x) < .008 && std::fabs(c.y - real.y) < .008 && std::fabs(c.area - real.area) < .012); } }
        const Shape empty = shape(own, 41); REQUIRE(empty.area == 0);
        UINT part = 0; const UINT size = cell_size * 2048 / atlas_size, top = 2048 - size;
        for (UINT y = 0; y < size; ++y) for (UINT x = 0; x < size; ++x) { const auto* c = own.At(x, top + y); const auto* l = light.At(x / 2, (top + y) / 2);
            if (c[3] > 0 && c[3] < 255) ++part;
            if (c[3] > 1) { REQUIRE(std::abs(c[2] - 51) <= 1 && std::abs(c[1] - 153) <= 1 && std::abs(c[0] - 102) <= 1);
                if (std::abs(int(x) - int(size / 2)) > 4) for (int n = 0; n < 4; ++n) REQUIRE(std::abs(l[n] - (shaded && x < size / 2 ? 64 : 128)) <= 1); } }
        REQUIRE(part > 200);  // a smooth edge
        const auto* beside = own.At(size * 55 / 100 + size * 3 / 10 + 5, top + size * 4 / 10); REQUIRE(beside[3] == 0 && std::abs(beside[1] - 153) <= 1);  // coloured, but empty

        device->SetRenderTarget(0, scratch_surface.Get()); device->SetPixelShader(other.Get()); const auto drawn = cards.counters.drawn; draw(); REQUIRE(cards.counters.drawn == drawn);  // a foreign program
        device->SetRenderTarget(0, back.Get()); device->SetDepthStencilSurface(back_depth.Get()); REQUIRE(!cards.Target(device) || cards.counters.drawn == drawn);
        for (DWORD n = 0; n < 3; ++n) device->SetTexture(n, nullptr);
        device->SetPixelShader(nullptr); device->SetVertexShader(nullptr);
    }
    cards.Release(); REQUIRE(!cards.Ready());
}

// A round crown that stands behind the foot of its tree, seen from above, reaches over the card: it has to fit, not be cut.
static void Above(IDirect3DDevice9* device, float behind, bool over) {
    RemasterCards::Cards cards; cards.sun = 1; const auto vs_code = Compile("Deep", "vs_3_0"), plain_code = Compile("VS", "vs_3_0"), ps_code = Compile("PS", "ps_3_0"), post_code = Compile("Post", "ps_3_0");
    ComPtr<IDirect3DVertexShader9> vs, plain; ComPtr<IDirect3DPixelShader9> ps, post; REQUIRE(SUCCEEDED(device->CreateVertexShader(vs_code.data(), &vs)) && SUCCEEDED(device->CreateVertexShader(plain_code.data(), &plain)) && SUCCEEDED(device->CreatePixelShader(ps_code.data(), &ps)) && SUCCEEDED(device->CreatePixelShader(post_code.data(), &post)));
    const D3DVERTEXELEMENT9 elements[]{{0, 0, D3DDECLTYPE_FLOAT1, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}; ComPtr<IDirect3DVertexDeclaration9> declaration; REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(elements, &declaration)));
    ComPtr<IDirect3DVertexBuffer9> corners; ComPtr<IDirect3DIndexBuffer9> order; void* p = nullptr;
    REQUIRE(SUCCEEDED(device->CreateVertexBuffer(16, 0, 0, D3DPOOL_MANAGED, &corners, nullptr)) && SUCCEEDED(corners->Lock(0, 0, &p, 0))); const float numbers[]{0, 1, 2, 3}; std::memcpy(p, numbers, 16); corners->Unlock();
    REQUIRE(SUCCEEDED(device->CreateIndexBuffer(12, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &order, nullptr)) && SUCCEEDED(order->Lock(0, 0, &p, 0))); const WORD index[]{0, 1, 2, 0, 2, 3}; std::memcpy(p, index, 12); order->Unlock();
    ComPtr<IDirect3DTexture9> leaf, scratch, atlas; ComPtr<IDirect3DSurface9> from, to, back, z;
    REQUIRE(SUCCEEDED(device->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &leaf, nullptr))); D3DLOCKED_RECT lock{}; leaf->LockRect(0, &lock, nullptr, 0); *static_cast<DWORD*>(lock.pBits) = 0xffffffff; leaf->UnlockRect(0);
    REQUIRE(SUCCEEDED(device->CreateTexture(128, 128, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &scratch, nullptr)) && SUCCEEDED(device->CreateTexture(2048, 2048, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &atlas, nullptr)));
    scratch->GetSurfaceLevel(0, &from); atlas->GetSurfaceLevel(0, &to); device->GetRenderTarget(0, &back); device->GetDepthStencilSurface(&z); device->SetDepthStencilSurface(nullptr);
    device->SetVertexDeclaration(declaration.Get()); device->SetStreamSource(0, corners.Get(), 0, 4); device->SetIndices(order.Get()); device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    const float misc[4]{}, object[4][4]{{1}, {0, 1}, {0, 0, 1}, {0, 0, 0, 1}}, clip[4][4]{{1}, {0, 1}, {0, 0, .1f}, {0, 0, .5f, 1}}, place[4]{0, 0, behind, 0}, half[4]{-1.f / 64, 1.f / 64, 0, 0};
    device->SetPixelShaderConstantF(80, misc, 1); device->BeginScene();
    const auto draw = [&] { const auto once = [&] { return device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2); }; REQUIRE(SUCCEEDED(once())); REQUIRE(cards.Target(device)); cards.Drew(device, once); };
    const auto one = [&](UINT cell) {
        device->SetRenderTarget(0, from.Get()); device->SetVertexShader(vs.Get()); device->SetPixelShader(ps.Get()); device->SetTexture(0, leaf.Get()); device->SetVertexShaderConstantF(68, object[0], 4); device->SetVertexShaderConstantF(64, clip[0], 4); device->SetVertexShaderConstantF(0, place, 1); draw();
        float now[4][4]{}; device->GetVertexShaderConstantF(68, now[0], 4); REQUIRE(!std::memcmp(now, object, sizeof now)); device->GetVertexShaderConstantF(64, now[0], 4); REQUIRE(!std::memcmp(now, clip, sizeof now));
        device->SetRenderTarget(0, to.Get()); const D3DVIEWPORT9 at{cell * 113, 2048 - 113, 113, 113, 0, 1}; device->SetViewport(&at); device->SetVertexShader(plain.Get()); device->SetVertexShaderConstantF(0, half, 1); device->SetPixelShader(post.Get()); device->SetTexture(0, scratch.Get()); draw(); device->SetTexture(0, nullptr); };
    for (UINT cell = 0; cell < 16; ++cell) one(cell);
    device->EndScene(); cards.Frame(); REQUIRE(cards.Ready() && cards.counters.failed == 0 && cards.counters.rested == 0 && cards.counters.kept == 16);
    const Picture own = Read(device, cards.Own(atlas.Get()), 0); std::vector<double> row(113), wanted(113); const double up = behind * std::tan(30 * 3.14159265 / 180) / 2;
    for (UINT y = 0; y < 113; ++y) for (UINT x = 0; x < 113; ++x) row[y] += own.At(x, 2048 - 113 + y)[3] / 255. / 113;
    for (UINT y = 0; y < 113; ++y) for (UINT x = 0; x < 1000; ++x) { const double u = (x + .5) / 1000, v = (y + .5) / 113 + up, r = std::hypot(u - .55, v - .4); if (v <= 1 && r <= .3 && r >= .08 - .03 * (u - .55)) wanted[y] += .001; }
    REQUIRE(row[0] < (over ? .2 : .001)); if (over) { REQUIRE(wanted[0] > .3); double top = 0; for (int y = 0; y < 8; ++y) top += row[y]; REQUIRE(top > .3); }  // cut off it would be flat; pressed it ends just below the edge
    for (UINT y = over ? 60 : 0; y < 113; ++y) REQUIRE(std::fabs(row[y] - wanted[y]) < .025);
    // Afterwards one card a frame: one in seven is made again. A new atlas is taken up at once, whatever the turn.
    device->BeginScene(); for (UINT n = 0; n < 15; ++n) { one(n); cards.Frame(); } REQUIRE(cards.Ready() && cards.counters.rested == 13 && cards.counters.kept == 18);
    REQUIRE(SUCCEEDED(device->CreateTexture(2048, 2048, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, atlas.ReleaseAndGetAddressOf(), nullptr))); atlas->GetSurfaceLevel(0, to.ReleaseAndGetAddressOf());
    one(0); REQUIRE(!cards.Ready() && cards.counters.kept == 19 && cards.counters.cells == 1); for (UINT n = 1; n < 16; ++n) one(n); cards.Frame(); device->EndScene(); REQUIRE(cards.Ready() && cards.counters.kept == 34);
    device->SetRenderTarget(0, back.Get()); device->SetDepthStencilSurface(z.Get()); device->SetPixelShader(nullptr); device->SetVertexShader(nullptr); device->SetTexture(0, nullptr); device->SetStreamSource(0, nullptr, 0, 0); device->SetIndices(nullptr);
}

int main() {
    const HWND window = CreateWindowW(L"STATIC", L"", 0, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    ComPtr<IDirect3D9> d3d; d3d.Attach(Direct3DCreate9(D3D_SDK_VERSION)); REQUIRE(d3d);
    D3DPRESENT_PARAMETERS present{}; present.Windowed = TRUE; present.SwapEffect = D3DSWAPEFFECT_DISCARD; present.BackBufferFormat = D3DFMT_A8R8G8B8;
    present.BackBufferWidth = present.BackBufferHeight = 64; present.EnableAutoDepthStencil = TRUE; present.AutoDepthStencilFormat = D3DFMT_D24S8; present.hDeviceWindow = window;
    ComPtr<IDirect3DDevice9> device; REQUIRE(SUCCEEDED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &present, &device)));
    const auto vs_code = Compile("VS", "vs_3_0"), ps_code = Compile("PS", "ps_3_0"), post_code = Compile("Post", "ps_3_0"), other_code = Compile("Other", "ps_3_0");
    REQUIRE(RemasterCards::Register(ps_code, "g_Misc") == 80 && RemasterCards::Register(ps_code, "g_BranchDiffuseMap") == 0 && RemasterCards::Register(ps_code, "g_Mis") == -1 && RemasterCards::Register(other_code, "g_Misc") == -1);
    for (size_t cut = 0; cut < ps_code.size(); ++cut) RemasterCards::Register({ps_code.begin(), ps_code.begin() + cut}, "g_Misc");
    REQUIRE(RemasterCards::Register({}, "g_Misc") == -1);
    {   // Seen from above: a point as far behind the foot as it is high comes to lie where the player sees it, the light keeps its place.
        const auto at = [](const RemasterCards::View::Matrix m, const float (&v)[4], float (&out)[4]) { for (int r = 0; r < 4; ++r) out[r] = m[0][r] * v[0] + m[1][r] * v[1] + m[2][r] * v[2] + m[3][r] * v[3]; };
        for (const float hand : {1.f, -1.f}) {  // depth away from the viewer or towards him
            RemasterCards::View game{{{0, 0, hand, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}, {3, -5, 40 * hand, 1}}, {{.1f, 0, 0, 0}, {0, .1f, 0, 0}, {0, 0, .01f * hand, 0}, {0, .5f, .1f, 1}}, {{.2f, 0, .1f, 0}, {.1f, .2f, 0, 0}, {0, .3f, .2f, 0}, {.4f, .5f, .6f, 1}}, {0, -.6f, .8f, 0}}, view = game;
            REQUIRE(view.Pitch(40)); const float tangent = std::tan(40 * 3.14159265f / 180);
            for (const auto& p : {std::array<float, 3>{0, 0, 0}, std::array<float, 3>{2, 1, 4}, std::array<float, 3>{-3, 2, 1}}) {
                const float local[4]{p[0], p[1], p[2], 1}; float a[4], b[4], c[4], d[4]; at(game.object, local, a); at(view.object, local, b); at(game.clip, a, c); at(view.clip, b, d);
                const float behind = (a[2] - 40 * hand) * hand; REQUIRE(std::fabs(c[0] - d[0]) < 1e-4 && std::fabs(d[1] - (c[1] + .1f * behind * tangent)) < 1e-4);
                at(game.light, a, c); at(view.light, b, d); for (int n = 0; n < 4; ++n) REQUIRE(std::fabs(c[n] - d[n]) < 1e-4);
                float plain = 0, turned = 0; for (int n = 0; n < 3; ++n) { plain += (a[n] - game.object[3][n]) * game.sun[n]; turned += (b[n] - view.object[3][n]) * view.sun[n]; } REQUIRE(std::fabs(plain - turned) < 1e-4); }
        }
    }

    // The game's lower qualities, and its highest with the shade within a crown.
    Run(device.Get(), vs_code, ps_code, post_code, other_code, 64, 1024, 56, false);
    REQUIRE(SUCCEEDED(device->Reset(&present)));  // nothing of ours is left on the device
    Run(device.Get(), vs_code, ps_code, post_code, other_code, 128, 2048, 113, true);
    REQUIRE(SUCCEEDED(device->Reset(&present)));
    Above(device.Get(), .2f, false); Above(device.Get(), .9f, true); REQUIRE(SUCCEEDED(device->Reset(&present)));
    std::printf("cards fixture: %d checks passed\n", checks);
}

// The side fill for ultrawide screens on a given D3D9On12 runtime (docs/REMASTER-UI.md).
//   ui_fixture.exe layout
//   ui_fixture.exe draw <runtime folder or -> <folder with the textures, also for pictures>
#include "remaster_marks.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <d3d9on12.h>
#include "fixture_card.h"
#include <d3dcompiler.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "d3dcompiler.lib")
using namespace RemasterUi;

namespace {
int failures = 0;
bool Check(bool good, const char* what) { if (!good) ++failures; std::printf("  %s %s\n", good ? "ok  " : "FAIL", what); std::fflush(stdout); return good; }
using Corner = std::array<Vertex, Corners>;
using Image = std::vector<DWORD>;

Corner Rect(float left, float top, float right, float bottom, std::int16_t slot, std::uint8_t light = 255) {
    const auto at = [&](bool x, bool y) { return Vertex{x ? right : left, y ? bottom : top, x ? One : std::int16_t(0), y ? One : std::int16_t(0), slot, 0, 100, 100, 0, One, light, light, light, 255}; };
    return {at(0, 0), at(0, 1), at(1, 0), at(1, 0), at(0, 1), at(1, 1)};  // the game's order
}
// The places as the game computes them, in the order of Spots.
enum Shown { Tech, Credits, Loading, Trade, SmallTrade, Town, Splash, Campaign, All };
const char* const Names[] = {"tech board", "credits", "loading map", "trade board", "small trade board", "town", "splash", "campaign map"};
Corner Game(int n, UINT w, UINT h, std::int16_t slot = 0, float drag = 0) {
    const Spot& s = Spots[n];
    const float wide = std::floor(s.wide * h + .5f), tall = std::floor(s.tall * h + .5f), left = std::floor(s.centre * w - wide / 2) - 1, top = std::floor((s.top - drag) * h) - 1;
    return Rect(left, top, left + wide, top + tall, slot, n == Loading ? 150 : 255);
}
// Is a side open there, by the shapes alone?
bool Open(int n, UINT w, UINT h) { const Spot& s = Spots[n]; return Wide(w, h) && (s.centre * w - s.wide * h / 2 > 2 || s.centre * w + s.wide * h / 2 < w - 2.f); }

// Goods over carriers: what of a batch moves with the world. Places as seen in the game at 1600x900.
void World() {
    std::vector<Vertex> batch;
    std::vector<Range> found;
    const auto add = [&](float x, float y, float w, float h, std::int16_t program = 0) { auto c = Rect(x, y, x + w, y + h, 0); for (auto& v : c) { v.program = program; batch.push_back(v); } };
    const auto scan = [&](Marks& marks, UINT w, UINT h) { marks.Scan(batch.data(), static_cast<UINT>(batch.size() / Corners), w, h, found); };
    Marks marks;
    Check(marks.Open(1), "a new frame begins with the world");
    add(-1, -1, 1600, 900); add(61, 823, 75, 76); add(56, 879, 7, 9, 1);
    add(819, 130, 19, 19); add(842, 134, 6, 8, 1); add(582, 428, 18, 19); add(1388, 25, 23, 23); add(300, 300, 19, 19);
    scan(marks, 1600, 900);
    Check(found.size() == 1 && found[0].first == 6 && found[0].count == 6, "goods and their number, not the panel in the corner");
    Check(!marks.Open(1), "nothing after the first unknown quad");
    batch.clear(); add(-1, -1, 1600, 900); add(700, 400, 6, 8, 1); add(819, 130, 19, 19);
    Marks text; text.Open(1); scan(text, 1600, 900);
    Check(found.empty(), "a text without goods ends the scan");
    batch.clear(); add(-1, -1, 3840, 2160); add(819, 130, 45, 45); add(100, 100, 45, 45);
    Marks large; large.Open(1); scan(large, 3840, 2160);
    Check(found.size() == 1 && found[0].count == 4 && large.Open(1), "larger with the screen, and open for the next batch");
    batch.clear(); add(500, 500, 45, 45); scan(large, 3840, 2160);
    Check(found.size() == 1 && !found[0].first, "goods of a second batch");
}

void Layout() {
    World();
    Quad q;
    std::array<Vertex, Sides> out;
    struct Size { UINT w, h; unsigned open; };  // one bit for each place, lowest first
    for (const Size s : {Size{1920, 1080, 0}, {2560, 1440, 0}, {3840, 2160, 0}, {1366, 768, 0}, {1920, 1200, 0}, {1280, 1024, 0}, {1024, 768, 0},
                         {2160, 1080, 0x54}, {2560, 1080, 0xf7}, {3440, 1440, 0xf7}, {3840, 1600, 0xf7}, {3840, 1080, 0xff}, {5120, 1440, 0xff}, {2560, 720, 0xff}}) {
        std::printf("  %ux%u\n", s.w, s.h);
        for (int n = 0; n < All; ++n) {
            const Picture p = Spots[n].picture;
            const bool expected = s.open >> n & 1;
            const auto c = Game(n, s.w, s.h);
            if (!Check(expected == Open(n, s.w, s.h) && Place(c.data(), p, s.w, s.h, q) == expected, Names[n]) || !expected) continue;
            Fill(q, p, s.w, s.h, out);
            float left = 1e9f, right = -1e9f, area = 0;
            bool inside = true, seam = true, dark = true;
            for (UINT k = 0; k < Sides; k += 3) area += std::fabs((out[k + 1].x - out[k].x) * (out[k + 2].y - out[k].y) - (out[k + 2].x - out[k].x) * (out[k + 1].y - out[k].y)) / 2;
            for (const auto& v : out) {
                left = (std::min)(left, v.x); right = (std::max)(right, v.x);
                inside = inside && (v.x <= (std::max)(q.left, -1.f) || v.x >= (std::min)(q.right, s.w - 1.f)) && v.y >= -1 && v.y <= s.h - 1.f && v.u >= 0 && v.v >= 0;
                if (p == Picture::Board && (v.x == q.left || v.x == q.right)) seam = seam && v.u == (v.x == q.left ? 0 : One) && v.red == q.red;
                dark = dark && v.red <= q.red;
            }
            const float open = ((std::max)(0.f, q.left + 1) + (std::max)(0.f, s.w - 1 - q.right)) * s.h;
            Check(left == -1 && right == s.w - 1.f && std::fabs(area - open) < open * 1e-4f, "covers both sides exactly");
            Check(inside && dark && seam, "nothing over the picture, joined edge, never brighter");
        }
    }
    const UINT w = 2560, h = 1080;
    auto c = Game(Tech, w, h, 2);
    Check(Whole(c.data(), 2) && !Whole(c.data(), 1), "only the slot of the texture");
    { auto x = c; for (auto& v : x) v.program = 1; Check(!Whole(x.data(), 2), "text is no picture"); }
    { auto x = c; x[5].u = 30000; Check(!Whole(x.data(), 2), "a part of a texture is no picture"); }
    { auto x = c; for (auto& v : x) { v.sine = 3000; v.cosine = 32600; } Check(!Whole(x.data(), 2), "a rotated image is no picture"); }
    { auto x = c; std::swap(x[0].u, x[2].u); Check(!Whole(x.data(), 2), "a mirrored image is no picture"); }
    { auto x = c; for (auto& v : x) v.x += 40; Check(!Place(x.data(), Picture::Board, w, h, q), "a board beside the middle stays alone"); }
    { const auto x = Rect(-141, -108, 2559, 1534, 0); Check(Whole(x.data(), 0) && !Place(x.data(), Picture::WorldMap, w, h, q), "the trade board covers 21:9 and stays alone"); }
    for (const float drag : {0.f, .1f, .52f}) { const auto x = Game(Trade, 3840, 1080, 0, drag); Check(Place(x.data(), Picture::WorldMap, 3840, 1080, q) && q.under, "the trade board at 32:9, dragged"); }
    { const auto x = Game(Trade, 3840, 1080, 0, .6f); Check(!Place(x.data(), Picture::WorldMap, 3840, 1080, q), "not beyond its lower end"); }
    { const auto x = Game(Loading, 3840, 1080); Check(!Place(x.data(), Picture::Campaign, 3840, 1080, q), "another picture in the loading map's place stays alone"); }
}

struct Stage {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DVertexDeclaration9> layout; ComPtr<IDirect3DVertexShader9> vs; ComPtr<IDirect3DPixelShader9> ps;
    ComPtr<IDirect3DVertexBuffer9> buffer; ComPtr<IDirect3DTexture9> similar, plain;
    std::array<ComPtr<IDirect3DTexture9>, All> shown; std::array<ComPtr<IDirect3DTexture9>, 12> maps;
    UINT w = 0, h = 0;
    ComPtr<IDirect3DTexture9> Load(const std::wstring& path, bool change = false) {
        std::ifstream in(path.c_str(), std::ios::binary); std::vector<char> b{std::istreambuf_iterator<char>(in), {}};
        ComPtr<IDirect3DTexture9> t; D3DLOCKED_RECT r{};
        if (b.size() < 128 + 1048576 || FAILED(d->CreateTexture(2048, 1024, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &t, nullptr)) || FAILED(t->LockRect(0, &r, nullptr, 0))) return nullptr;
        if (change) b[128 + 500000] ^= 1;
        for (UINT y = 0; y < 256; ++y) std::memcpy(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, &b[128 + size_t(y) * 4096], 4096);
        t->UnlockRect(0); return t;
    }
    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE; api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterUi"; RegisterClassW(&type);
        const HWND window = CreateWindowExW(0, type.lpszClassName, L"Remaster interface fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
        D3DPRESENT_PARAMETERS pp{}; pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window;
        if (!api || FAILED(FixtureCard::Create(api.Get(), window, &pp, &d))) return false;
        const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0}, {0, 8, D3DDECLTYPE_SHORT4N, 0, D3DDECLUSAGE_TEXCOORD, 0}, {0, 16, D3DDECLTYPE_SHORT4N, 0, D3DDECLUSAGE_TEXCOORD, 1}, {0, 24, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0}, D3DDECL_END()};
        // Own programs with the game's inputs: place, one of four textures, colour.
        const char vertex[] = "float4 s:register(c64); void Main(float2 p:POSITION,float4 t:TEXCOORD0,float4 c:COLOR0,out float4 o:POSITION,out float4 u:TEXCOORD0,out float4 k:COLOR0){o=float4(p*s.xy+s.zw,1,1);u=float4(t.xy,t.zw*32767+.1);k=c;}";
        const char pixel[] = "sampler2D a:register(s0);sampler2D b:register(s1);float4 Main(float4 u:TEXCOORD0,float4 k:COLOR0):COLOR{return (u.z<1?tex2D(a,u.xy):tex2D(b,u.xy))*k;}";
        ComPtr<ID3DBlob> code;
        if (FAILED(d->CreateVertexDeclaration(parts, &layout)) || FAILED(D3DCompile(vertex, sizeof vertex - 1, nullptr, nullptr, nullptr, "Main", "vs_3_0", 0, 0, &code, nullptr)) || FAILED(d->CreateVertexShader(static_cast<DWORD*>(code->GetBufferPointer()), &vs))) return false;
        if (FAILED(D3DCompile(pixel, sizeof pixel - 1, nullptr, nullptr, nullptr, "Main", "ps_3_0", 0, 0, &code, nullptr)) || FAILED(d->CreatePixelShader(static_cast<DWORD*>(code->GetBufferPointer()), &ps))) return false;
        if (FAILED(d->CreateVertexBuffer(1 << 20, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &buffer, nullptr)) || FAILED(d->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &plain, nullptr))) return false;
        D3DLOCKED_RECT r{}; plain->LockRect(0, &r, nullptr, 0); *static_cast<DWORD*>(r.pBits) = 0xffffffff; plain->UnlockRect(0);
        const auto named = [&](const wchar_t* name) { return Load(folder + L"\\" + name + L".dds"); };
        shown[Tech] = shown[Credits] = named(L"gui_techboard"); shown[Loading] = shown[Trade] = named(L"gui_trade_map_large"); shown[SmallTrade] = named(L"gui_trade_map");
        shown[Town] = named(L"ui2"); shown[Splash] = named(L"splash"); similar = Load(folder + L"\\gui_techboard.dds", true);
        for (int n = 0; n < 12; ++n) maps[n] = named(((n < 9 ? L"map0" : L"map") + std::to_wstring(n + 1)).c_str());
        shown[Campaign] = maps[0];
        return similar && std::all_of(shown.begin(), shown.end(), [](const auto& t) { return t != nullptr; }) && std::all_of(maps.begin(), maps.end(), [](const auto& t) { return t != nullptr; });
    }
    bool Size(UINT width, UINT height) { w = width; h = height; target.Reset(); copy.Reset();
        return SUCCEEDED(d->CreateRenderTarget(w, h, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr)) && SUCCEEDED(d->CreateOffscreenPlainSurface(w, h, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr)); }
    void Batch(Sidefill* fill, std::uint64_t frame, const std::vector<Corner>& quads, IDirect3DTexture9* zero, IDirect3DTexture9* one) {
        void* p = nullptr; const UINT bytes = static_cast<UINT>(quads.size() * sizeof(Corner));
        buffer->Lock(0, bytes, &p, D3DLOCK_DISCARD); std::memcpy(p, quads.data(), bytes); buffer->Unlock();
        d->SetStreamSource(0, buffer.Get(), 0, sizeof(Vertex)); d->SetTexture(0, zero); d->SetTexture(1, one);
        if (fill) fill->Before(d.Get(), frame);
        d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, static_cast<UINT>(quads.size() * 2));
    }
    // World colour, a minimap in the right strip, then the picture as the fourth quad of its batch and a button on it.
    Image Frame(Sidefill* fill, std::uint64_t frame, IDirect3DTexture9* picture, const Corner& place) {
        d->SetRenderTarget(0, target.Get()); d->BeginScene(); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff20a040, 1, 0);
        d->SetVertexDeclaration(layout.Get()); d->SetVertexShader(vs.Get()); d->SetPixelShader(ps.Get());
        const float s[4]{2.f / w, -2.f / h, -1 + 1.f / w, 1 - 1.f / h}; d->SetVertexShaderConstantF(64, s, 1);
        d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        d->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE); const RECT all{0, 0, LONG(w), LONG(h)}; d->SetScissorRect(&all);
        for (DWORD n = 0; n < 2; ++n) { d->SetSamplerState(n, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP); d->SetSamplerState(n, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP); d->SetSamplerState(n, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); d->SetSamplerState(n, D3DSAMP_MINFILTER, D3DTEXF_POINT); }
        Batch(fill, frame, {Rect(w - 60.f, 20, w - 20.f, 60, 0, 200)}, plain.Get(), nullptr);
        const auto dot = Rect(w / 2.f, 10, w / 2.f + 4, 14, 0, 90);
        Batch(fill, frame, {dot, dot, dot, place, Rect(w / 2.f - 50, h / 2.f, w / 2.f + 50, h / 2.f + 30, 0, 120)}, plain.Get(), picture);
        d->EndScene();
        Image out(size_t(w) * h); D3DLOCKED_RECT r{};
        d->GetRenderTargetData(target.Get(), copy.Get()); copy->LockRect(&r, nullptr, D3DLOCK_READONLY);
        for (UINT y = 0; y < h; ++y) std::memcpy(&out[size_t(y) * w], static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, w * 4u);
        copy->UnlockRect(); return out;
    }
};

void Save(const wchar_t* folder, UINT w, UINT h, int n, const char* what, const Image& image) {
    std::string name = std::to_string(w) + "x" + std::to_string(h) + "-" + Names[n] + "-" + what + ".bmp"; std::replace(name.begin(), name.end(), ' ', '-');
    BITMAPFILEHEADER f{0x4d42, DWORD(54 + image.size() * 4), 0, 0, 54}; BITMAPINFOHEADER i{40, LONG(w), -LONG(h), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    std::ofstream out(std::wstring(folder) + L"\\" + std::wstring(name.begin(), name.end()), std::ios::binary);
    out.write(reinterpret_cast<const char*>(&f), 14); out.write(reinterpret_cast<const char*>(&i), 40); out.write(reinterpret_cast<const char*>(image.data()), image.size() * 4);
}

int Draw(wchar_t** arg) {
    Stage g;
    if (!Check(g.Create(arg[0], arg[1]), "device, programs and the pictures")) return 1;
    std::uint64_t frame = 10;
    for (const auto& s : {std::pair{2560u, 1080u}, {3440u, 1440u}, {3840u, 1080u}, {2560u, 720u}}) {
        g.Size(s.first, s.second); std::printf("  %ux%u\n", g.w, g.h);
        for (int n = 0; n < All; ++n) {
            if (!Open(n, g.w, g.h)) continue;
            const Picture p = Spots[n].picture; std::printf("  %s\n", Names[n]);
            Sidefill fill; const auto place = Game(n, g.w, g.h, 1); auto* picture = g.shown[n].Get();
            const auto off = g.Frame(nullptr, 0, picture, place), one = g.Frame(&fill, frame, picture, place), two = g.Frame(&fill, frame + 1, picture, place), three = g.Frame(&fill, frame + 2, picture, place);
            frame += 100;
            if (Spots[n].under) Check(one == off, "board: the first frame is the game's own");
            if (g.h == 1080) { Save(arg[1], g.w, g.h, n, "off", off); Save(arg[1], g.w, g.h, n, "on", two); }
            Check(two == three && two != off, "a filled picture, the same each frame");
            Quad q; Place(place.data(), p, g.w, g.h, q);
            size_t world = 0, touched = 0, map = 0;
            for (UINT y = 0; y < g.h; ++y) for (UINT x = 0; x < g.w; ++x) { const auto a = off[size_t(y) * g.w + x], b = two[size_t(y) * g.w + x];
                if (x > q.left + 1 && x < q.right) touched += a != b; else if (b == 0xff20a040) ++world;
                if (x > g.w - 59 && x < g.w - 21 && y > 21 && y < 59) map += a != b; }
            Check(!world, "no world colour left beside it"); Check(!touched, "the picture itself unchanged"); if (Spots[n].under) Check(!map, "the minimap stays on top");
            ComPtr<IDirect3DBaseTexture9> t; ComPtr<IDirect3DVertexBuffer9> b; UINT o = 0, stride = 0; DWORD u = 0, m = 0, c = 0;
            g.d->GetTexture(0, &t); g.d->GetStreamSource(0, &b, &o, &stride); g.d->GetSamplerState(0, D3DSAMP_ADDRESSU, &u); g.d->GetSamplerState(0, D3DSAMP_MINFILTER, &m); g.d->GetRenderState(D3DRS_SCISSORTESTENABLE, &c);
            Check(t.Get() == g.plain.Get() && b == g.buffer && stride == 28 && u == D3DTADDRESS_WRAP && m == D3DTEXF_POINT && c, "the game's texture, buffer, sampler and scissor test bound again");
            Check(!fill.counters.failed && !fill.counters.declined && fill.counters.textures <= 1, "nothing failed or declined");
            fill.Release();
        }
        { Sidefill fill; const auto place = Game(Campaign, g.w, g.h, 1); for (auto& map : g.maps) g.Frame(&fill, frame++, map.Get(), place);
          Check(fill.counters.textures <= 12 && fill.counters.loadings == 12 && !fill.counters.declined && !fill.counters.failed, "all twelve campaign pictures filled"); frame += 100; }
        { Sidefill fill; const auto place = Game(Tech, g.w, g.h, 1); const auto off = g.Frame(nullptr, 0, g.similar.Get(), place); g.Frame(&fill, frame, g.similar.Get(), place);
          Check(g.Frame(&fill, frame + 1, g.similar.Get(), place) == off, "a texture with one other byte: the game's own picture"); frame += 100; }
        { Sidefill fill; const auto place = Game(Tech, g.w, g.h, 1); g.Frame(&fill, frame, g.shown[Tech].Get(), place); g.Frame(&fill, frame + 1, g.plain.Get(), place);
          Check(g.Frame(&fill, frame + 2, g.plain.Get(), place) == g.Frame(nullptr, 0, g.plain.Get(), place), "board closed: gone after one frame"); frame += 100; }
        if (!Open(Trade, g.w, g.h)) { Sidefill fill; const auto place = Rect(g.w - 2.5f * g.h - 1, -108.f, g.w - 1.f, 1.52f * g.h - 108, 1); const auto off = g.Frame(nullptr, 0, g.shown[Trade].Get(), place);
          Check(g.Frame(&fill, frame, g.shown[Trade].Get(), place) == off && fill.counters.declined, "trade board without open sides: the game's own picture"); frame += 100; }
    }
    for (const auto& s : {std::pair{1920u, 1080u}, {2560u, 1440u}, {1920u, 1200u}, {1280u, 1024u}}) {
        g.Size(s.first, s.second); std::printf("  %ux%u\n", g.w, g.h);
        for (int n = 0; n < All; ++n) { Sidefill fill; const auto place = Game(n, g.w, g.h, 1); auto* picture = g.shown[n].Get();
            const auto off = g.Frame(nullptr, 0, picture, place); g.Frame(&fill, frame, picture, place); Check(g.Frame(&fill, frame + 1, picture, place) == off && !fill.counters.boards && !fill.counters.loadings, (std::string(Names[n]) + " byte-identical").c_str()); frame += 100; }
    }
    { g.Size(2560, 1080); Sidefill fill; const auto place = Game(Tech, g.w, g.h, 1); g.Frame(&fill, frame, g.shown[Tech].Get(), place);
      LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); double sum = 0; for (int n = 1; n <= 200; ++n) { g.Frame(&fill, frame + n, g.shown[Tech].Get(), place); QueryPerformanceCounter(&a); for (int k = 0; k < 40; ++k) fill.Before(g.d.Get(), frame + n); QueryPerformanceCounter(&b); sum += double(b.QuadPart - a.QuadPart); }
      std::printf("  40 repeated looks per frame: %.1f us\n", sum * 1e6 / f.QuadPart / 200); }
    return failures;
}
}

int wmain(int count, wchar_t** arg) {
    const std::wstring mode = count > 1 ? arg[1] : L"";
    if (mode == L"layout") Layout();
    else if (mode == L"draw" && count == 4) Draw(arg + 2);
    else return 2;
    std::printf("%s\n", failures ? "FAILED" : "passed"); return failures ? 1 : 0;
}

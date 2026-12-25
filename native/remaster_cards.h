// The game draws the pictures of its far trees (cards) itself, from the models, when a map opens and then one per
// frame: 128 texels wide (64 at the lower qualities), without mip levels. At that size the leaves of a model run
// together into lumps. This draws every one of them a second time, four times as fine, and keeps the average, with
// smooth edges and smaller levels, in pictures of its own, which stand in for the game's wherever a card is drawn:
// colour, depth and shadow. Nothing of the game is changed and nothing derived from it is stored (docs/REMASTER-FOLIAGE.md).
#pragma once
#include <d3d9.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace RemasterCards {
using Microsoft::WRL::ComPtr;
constexpr UINT Drawn = 512, DrawnLevels = 7;                    // a card is drawn at this size and averaged down to 8
constexpr UINT Size[2] = {2048, 1024}, Levels[2] = {5, 4};     // kept: colour with coverage, light; 27 MiB together
constexpr float Room = .8f;                                    // of a drawing from above; the rest is for what reaches over the card
constexpr unsigned Rest = 7;                                   // the game draws finished cards again and again: one in so many is enough here
constexpr UINT MostCells = 32 * 32;

struct Counters {
    std::uint64_t drawn = 0, kept = 0, rested = 0, exchanged = 0; std::uint32_t cells = 0, ready = 0, failed = 0, atlases = 0; HRESULT last = S_OK;
};

// Register of a named constant or sampler of a compiled program, or -1.
inline int Register(const std::vector<DWORD>& code, const char* name) {
    for (size_t i = 1; i < code.size() && code[i] != 0xffff;) {
        if ((code[i] & 0xffff) != 0xfffe) { if ((code[0] & 0xffff) < 0x200) return -1; i += 1 + ((code[i] >> 24) & 15); continue; }
        const size_t length = (code[i] >> 16) & 0x7fff; if (i + 1 + length > code.size()) return -1;
        if (length < 8 || code[i + 1] != MAKEFOURCC('C', 'T', 'A', 'B')) { i += 1 + length; continue; }
        const char* table = reinterpret_cast<const char*>(&code[i + 2]); const size_t bytes = (length - 1) * 4;
        const auto word = [&](size_t at) { DWORD v = 0; if (at + 4 <= bytes) std::memcpy(&v, table + at, 4); return v; };
        const size_t count = word(12), first = word(16); if (count > 256 || first > bytes || count * 20 > bytes - first) return -1;
        for (size_t n = 0; n < count; ++n) {
            const size_t text = word(first + n * 20), size = std::strlen(name) + 1;
            if (text < bytes && size <= bytes - text && !std::memcmp(table + text, name, size)) return static_cast<int>(word(first + n * 20 + 4) >> 16);
        }
        return -1;
    }
    return -1;
}

// The game looks at a tree from the side when it makes a card, but the player from above. This turns the view of one
// draw down about the foot of the tree and stretches the picture so that it is right on the upright card: seen from
// that height, the card shows what the model would. Matrices as registers hold them, one column each.
struct View {
    typedef float Matrix[4][4]; Matrix object, clip, light; float sun[4];
    static void Multiply(const Matrix a, const Matrix b, Matrix out) { Matrix m; for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) { m[c][r] = 0; for (int k = 0; k < 4; ++k) m[c][r] += a[k][r] * b[c][k]; } std::memcpy(out, m, sizeof m); }
    // room: the share of the picture the card itself takes, from its foot up.
    bool Pitch(float degrees, float room = 1) {
        if (std::fabs(clip[2][2]) < 1e-9f || std::fabs(object[3][3] - 1) > 1e-4f) return false;
        const float angle = degrees * 3.14159265f / 180, c = std::cos(angle), s = std::sin(angle) * (clip[2][2] > 0 ? 1.f : -1.f), y = object[3][1], z = object[3][2];
        // y up, z away: what lies behind comes up.
        const Matrix turn{{1, 0, 0, 0}, {0, c, -s, 0}, {0, s, c, 0}, {0, y - c * y - s * z, z + s * y - c * z, 1}}, back{{1, 0, 0, 0}, {0, c, s, 0}, {0, -s, c, 0}, {0, y - c * y + s * z, z - s * y - c * z, 1}};
        // Taller by 1/cos, and less deep, so that no crown is cut off in front or behind.
        const Matrix stretch{{1, 0, 0, 0}, {0, 1 / c, 0, 0}, {0, 0, .5f, 0}, {0, y - y / c, z - .5f * z, 1}};
        Multiply(turn, object, object); Multiply(clip, stretch, clip); Multiply(light, back, light);
        for (auto& column : clip) column[1] = column[1] * room + column[3] * (room - 1);
        const float up = sun[1], away = sun[2]; sun[1] = c * up + s * away; sun[2] = c * away - s * up; return true;
    }
};

inline const char* Source() {
    // The drawn card is light times coverage. Texels without a leaf take the colour of the nearest ones, so that
    // filtering at an edge never mixes in black. Place: scale and offset from the quad to the card.
    // Level: level, light, room, strength of the light. From above a round crown can reach over its card: its upper half
    // is then pressed together until it fits; the lower half and every other tree keep their place.
    return "sampler2D Card:register(s0);sampler2D Cover:register(s1);float4 Place:register(c0);float4 Level:register(c1);"
           "float4 main(float2 uv:TEXCOORD0):COLOR0{uv=uv*Place.xy+Place.zw;if(Level.z<1){float top=1;"
           "[unroll]for(int r=6;r>=0;r--){float most=0;[unroll]for(int k=0;k<16;k++)most=max(most,tex2Dlod(Cover,float4((k+.5)/16,(r+.5)/32,0,4)).a);if(most>.04)top=max(top,(1-r/32.)/Level.z);}"
           "float h=1-uv.y,over=max(h-.5,0);uv.y=1-(h+(top-1)*4*over*over)*Level.z;}float4 sum=0;float cover=0,own=0;"
           "[unroll]for(int n=0;n<6;n++){float4 at=float4(uv,0,min(Level.x+n,6));float4 c=tex2Dlod(Card,at);float a=tex2Dlod(Cover,at).a;"
           "if(n==0)own=a;if(cover<=.003){sum=c;cover=a;}}"
           "sum/=max(cover,.003);return Level.y>0?sum*Level.w:float4(sum.rgb,own);}";
}

class Cards {
public:
    Counters counters;
    float pitch = 30, sun = .8f;   // degrees down; strength of the light on a card
    bool Ready() const { return counters.ready != 0; }
    IDirect3DBaseTexture9* Own(const void* game) const {
        if (!game || !Ready()) return nullptr;
        return game == game_[0].Get() ? static_cast<IDirect3DBaseTexture9*>(own_[0].Get()) : game == game_[1].Get() ? own_[1].Get() : nullptr;
    }
    // Where a program that draws cards reads them: bit of the sampler of the colour, and 16 up that of the light.
    unsigned Stages(IDirect3DPixelShader9* shader) { const Known* known = shader ? Program(shader) : nullptr; return known ? known->stages : 0; }
    // The target of the draws to come, seldom called. False: nothing to do for them.
    bool Target(IDirect3DDevice9* device) {
        role_ = 0; ComPtr<IDirect3DSurface9> target; D3DSURFACE_DESC d{};
        if (failed_ || FAILED(device->GetRenderTarget(0, &target)) || !target || FAILED(target->GetDesc(&d))) return false;
        if (d.Width != d.Height || d.Format != D3DFMT_A8R8G8B8 || d.MultiSampleType != D3DMULTISAMPLE_NONE) return false;
        role_ = d.Width == 64 || d.Width == 128 ? 1 : d.Width == 1024 || d.Width == 2048 ? 2 : 0; atlas_ = d.Width; return role_ != 0;
    }
    // After a draw of the game to such a target. again: issues the same draw once more.
    template<class Again> void Drew(IDirect3DDevice9* device, Again&& again) {
        if (!role_ || failed_) return;
        ComPtr<IDirect3DPixelShader9> ps; if (FAILED(device->GetPixelShader(&ps)) || !ps) return;
        const Known* program = Program(ps.Get()); if (!program || program->misc < 0) return;
        float mode[4]{}; device->GetPixelShaderConstantF(static_cast<UINT>(program->misc), mode, 1);
        const int kind = mode[0] <= 0 ? 0 : mode[0] <= 1 ? 2 : mode[0] <= 2 ? 1 : -1; if (kind < 0 || (kind == 2 && role_ != 1)) return;
        if (kind && rest_) return;  // a finished card. Its colour is drawn all the same: only its place tells whether it is new.
        const HRESULT hr = role_ == 1 ? DrawCard(device, kind, kind == 1 ? program->shade : -1, again) : Keep(device, kind, again);
        if (FAILED(hr)) { counters.last = hr; if (++counters.failed >= 8) { Release(); failed_ = true; } }
    }
    // Between two frames. A map draws all its cards at once; switched on later, the game's round has to come by.
    void Frame() {
        if (frame_cells_ >= 16) counters.ready = 1;
        frame_cells_ = 0; role_ = 0;
    }
    void Release() {
        for (auto& t : own_) t.Reset(); for (auto& t : game_) t.Reset(); for (auto& t : card_) t.Reset(); shade_.Reset();
        depth_.Reset(); keep_.Reset(); programs_.clear(); looked_.Reset(); lit_.Reset(); seen_.fill(false); open_ = {}; rest_ = false; colour_cell_ = -1; frame_cells_ = 0; role_ = 0; counters.ready = counters.cells = 0;
    }
private:
    struct Known { ComPtr<IDirect3DPixelShader9> shader; int misc = -1, shade = -1; unsigned stages = 0; };
    std::array<ComPtr<IDirect3DTexture9>, 2> own_, game_;   // 0 colour, 1 light
    std::array<ComPtr<IDirect3DTexture9>, 3> card_;         // and 2 the depth from the light, for the shade within a crown
    ComPtr<IDirect3DTexture9> shade_;                       // the game's own of that
    ComPtr<IDirect3DSurface9> depth_; ComPtr<IDirect3DPixelShader9> keep_; std::map<void*, Known> programs_;
    std::array<bool, MostCells> seen_{}; std::array<bool, 3> open_{}; bool turned_ = false; UINT atlas_ = 0; int role_ = 0, colour_cell_ = -1; unsigned frame_cells_ = 0, turn_ = 0; bool rest_ = false, failed_ = false;

    const Known* Program(IDirect3DPixelShader9* shader) {
        auto found = programs_.find(shader); if (found != programs_.end()) return &found->second;
        if (programs_.size() >= 2048) return nullptr;
        Known known; known.shader = shader; UINT bytes = 0;
        if (SUCCEEDED(shader->GetFunction(nullptr, &bytes)) && bytes >= 8 && bytes <= 65536) {
            std::vector<DWORD> code((bytes + 3) / 4); if (FAILED(shader->GetFunction(code.data(), &bytes))) code.assign(1, 0);
            if (Register(code, "g_BranchDiffuseMap") >= 0) { known.misc = Register(code, "g_Misc"); known.shade = Register(code, "g_BranchDetailMap"); }
            const auto bit = [&](const char* name, int shift) { const int at = Register(code, name); return at >= 0 && at < 16 ? 1u << (at + shift) : 0u; };
            known.stages = bit("g_BillboardDiffuseMap", 0) | bit("g_PrecomputedLightMap", 16); }
        return &(programs_[shader] = known);
    }
    HRESULT Make(IDirect3DDevice9* device) {
        if (keep_) return S_OK;
        ComPtr<ID3DBlob> code, text; HRESULT hr = D3DCompile(Source(), std::strlen(Source()), "remaster-cards", nullptr, nullptr, "main", "ps_3_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &text);
        for (auto& t : card_) if (SUCCEEDED(hr)) hr = device->CreateTexture(Drawn, Drawn, DrawnLevels, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &t, nullptr);
        if (SUCCEEDED(hr)) hr = device->CreateDepthStencilSurface(Drawn, Drawn, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &depth_, nullptr);
        for (int n = 0; n < 2; ++n) if (SUCCEEDED(hr)) hr = device->CreateTexture(Size[n], Size[n], Levels[n], D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &own_[n], nullptr);
        if (SUCCEEDED(hr)) hr = device->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()), &keep_);
        return hr;
    }
    // The targets, the view and what else a target change resets.
    struct Targets {
        IDirect3DDevice9* device; std::array<ComPtr<IDirect3DSurface9>, 4> colour; ComPtr<IDirect3DSurface9> depth; D3DVIEWPORT9 view{}; RECT scissor{};
        explicit Targets(IDirect3DDevice9* d) : device(d) { for (DWORD n = 0; n < 4; ++n) d->GetRenderTarget(n, &colour[n]); d->GetDepthStencilSurface(&depth); d->GetViewport(&view); d->GetScissorRect(&scissor); }
        ~Targets() { for (DWORD n = 0; n < 4; ++n) device->SetRenderTarget(n, colour[n].Get()); device->SetDepthStencilSurface(depth.Get()); device->SetViewport(&view); device->SetScissorRect(&scissor); }
        Targets(const Targets&) = delete; Targets& operator=(const Targets&) = delete;
        HRESULT Use(IDirect3DTexture9* texture, UINT level, IDirect3DSurface9* z) {
            ComPtr<IDirect3DSurface9> surface; HRESULT hr = texture->GetSurfaceLevel(level, &surface); if (SUCCEEDED(hr)) hr = device->SetDepthStencilSurface(z); if (SUCCEEDED(hr)) hr = device->SetRenderTarget(0, surface.Get());
            for (DWORD n = 1; n < 4 && SUCCEEDED(hr); ++n) if (colour[n]) hr = device->SetRenderTarget(n, nullptr); return hr; }
    };
    int registers_[4]{}; ComPtr<IDirect3DVertexShader9> looked_; ComPtr<IDirect3DPixelShader9> lit_;
    void Put(IDirect3DDevice9* device, const View& v) const {
        device->SetVertexShaderConstantF(registers_[0], v.object[0], 4); device->SetVertexShaderConstantF(registers_[1], v.clip[0], 4);
        if (registers_[2] >= 0) device->SetVertexShaderConstantF(registers_[2], v.light[0], 4); if (registers_[3] >= 0) device->SetPixelShaderConstantF(registers_[3], v.sun, 1); }
    // Colour and light are drawn from the player's height; the depth from the light stays as it is.
    bool Turn(IDirect3DDevice9* device, int kind, View& plain, View& view) {
        if (kind == 2 || pitch <= 0) return false; ComPtr<IDirect3DVertexShader9> vs; ComPtr<IDirect3DPixelShader9> ps; device->GetVertexShader(&vs); device->GetPixelShader(&ps); if (!vs || !ps) return false;
        const auto code = [](auto* shader) { UINT bytes = 0; std::vector<DWORD> c; if (SUCCEEDED(shader->GetFunction(nullptr, &bytes)) && bytes >= 8 && bytes <= 65536) { c.resize((bytes + 3) / 4); if (FAILED(shader->GetFunction(c.data(), &bytes))) c.clear(); } return c; };
        if (looked_ != vs) { const auto c = code(vs.Get()); looked_ = vs; registers_[0] = Register(c, "g_Object2ViewTM"); registers_[1] = Register(c, "g_View2ClipTM"); registers_[2] = Register(c, "g_View2LightClipTM"); }
        if (lit_ != ps) { lit_ = ps; registers_[3] = Register(code(ps.Get()), "g_VSLightDir"); }
        if (registers_[0] < 0 || registers_[1] < 0) return false;
        std::memset(&plain, 0, sizeof plain); device->GetVertexShaderConstantF(registers_[0], plain.object[0], 4); device->GetVertexShaderConstantF(registers_[1], plain.clip[0], 4);
        if (registers_[2] >= 0) device->GetVertexShaderConstantF(registers_[2], plain.light[0], 4); if (registers_[3] >= 0) device->GetPixelShaderConstantF(registers_[3], plain.sun, 1);
        view = plain; if (!view.Pitch(pitch, Room)) return false; Put(device, view); return true;
    }
    template<class Again> HRESULT DrawCard(IDirect3DDevice9* device, int kind, int shade, Again& again) {
        HRESULT hr = Make(device); if (FAILED(hr)) return hr;
        Targets targets(device); hr = targets.Use(card_[kind].Get(), 0, depth_.Get()); if (FAILED(hr)) return hr;
        if (!open_[kind]) {
            DWORD compare = D3DCMP_LESSEQUAL; device->GetRenderState(D3DRS_ZFUNC, &compare); const bool far0 = compare == D3DCMP_GREATER || compare == D3DCMP_GREATEREQUAL;
            hr = device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, far0 ? 0.f : 1.f, 0); if (FAILED(hr)) return hr;
            open_[kind] = true; }
        if (kind == 2) { open_[1] = false; targets.colour[0]->GetContainer(IID_PPV_ARGS(shade_.ReleaseAndGetAddressOf())); }
        // The light pass looks up the depth the card has from the light; the finer one lies in the same place.
        ComPtr<IDirect3DBaseTexture9> game; if (shade >= 0 && shade_) device->GetTexture(static_cast<DWORD>(shade), &game);
        const bool finer = game && game.Get() == static_cast<IDirect3DBaseTexture9*>(shade_.Get()); if (finer) device->SetTexture(static_cast<DWORD>(shade), card_[2].Get());
        View view, plain; const bool turned = Turn(device, kind, plain, view); if (kind != 2) turned_ = turned;
        hr = again(); if (turned) Put(device, plain); if (finer) device->SetTexture(static_cast<DWORD>(shade), game.Get());
        if (SUCCEEDED(hr)) ++counters.drawn; return hr;
    }
    template<class Again> HRESULT Keep(IDirect3DDevice9* device, int kind, Again& again) {
        if (!open_[kind]) return S_FALSE; open_[kind] = open_[2] = false;
        // The game fills its atlas from the lower left, in cells of one size.
        D3DVIEWPORT9 v{}; device->GetViewport(&v); const UINT cell_size = v.Width; if (v.Height != cell_size || cell_size < 32 || cell_size > 128 || v.X % cell_size || v.Y + cell_size > atlas_ || v.X + cell_size > atlas_ || (atlas_ - v.Y) % cell_size) return S_FALSE;
        const UINT across = atlas_ / cell_size; const int cell = static_cast<int>(((atlas_ - v.Y) / cell_size - 1) * across + v.X / cell_size); if (cell >= static_cast<int>(MostCells) || (kind && cell != colour_cell_)) return S_FALSE;
        Targets targets(device); ComPtr<IDirect3DTexture9> game; HRESULT hr = targets.colour[0]->GetContainer(IID_PPV_ARGS(&game)); if (FAILED(hr)) return hr;
        if (!kind) { rest_ = Ready() && game_[0] == game && seen_[cell] && ++turn_ % Rest; if (rest_) { ++counters.rested; return S_OK; } }
        if (game_[kind] != game) {
            game_[kind] = game; if (!kind) { game_[1].Reset(); seen_.fill(false); counters.cells = counters.ready = 0; frame_cells_ = 0; }
            if (++counters.atlases > 256) { failed_ = true; return S_FALSE; }
            for (UINT level = 0; level < Levels[kind] && SUCCEEDED(hr); ++level) { hr = targets.Use(own_[kind].Get(), level, nullptr); if (SUCCEEDED(hr)) hr = device->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0); }
            if (FAILED(hr)) return hr; }
        for (UINT level = 0; level + 1 < DrawnLevels && SUCCEEDED(hr); ++level) {
            ComPtr<IDirect3DSurface9> from, to; card_[kind]->GetSurfaceLevel(level, &from); card_[kind]->GetSurfaceLevel(level + 1, &to); hr = device->StretchRect(from.Get(), nullptr, to.Get(), nullptr, D3DTEXF_LINEAR); }
        if (FAILED(hr)) return hr;
        static constexpr std::pair<D3DSAMPLERSTATETYPE, DWORD> sampler[]{{D3DSAMP_MINFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MIPFILTER, D3DTEXF_POINT}, {D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP},
            {D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}, {D3DSAMP_MIPMAPLODBIAS, 0}};
        DWORD kept[2][std::size(sampler)]{}; ComPtr<IDirect3DBaseTexture9> textures[2]; ComPtr<IDirect3DPixelShader9> program; float constant[8]{};
        device->GetPixelShader(&program); device->GetPixelShaderConstantF(0, constant, 2);
        for (DWORD s = 0; s < 2; ++s) { device->GetTexture(s, &textures[s]); device->SetTexture(s, card_[s ? 0 : kind].Get());
            for (size_t n = 0; n < std::size(sampler); ++n) { device->GetSamplerState(s, sampler[n].first, &kept[s][n]); device->SetSamplerState(s, sampler[n].first, sampler[n].second); } }
        device->SetPixelShader(keep_.Get());
        for (UINT level = 0; level < Levels[kind] && SUCCEEDED(hr); ++level) {
            hr = targets.Use(own_[kind].Get(), level, nullptr); if (FAILED(hr)) break;
            // Every texel whose centre lies in the cell. The game's quad is half a texel of a 64 texel card off, at any size.
            const float scale = static_cast<float>(Size[kind] >> level) / atlas_, wide = cell_size * scale, left = v.X * scale, top = v.Y * scale;
            const auto first = [](float at) { return static_cast<UINT>(std::ceil(at - .5f)); };
            const D3DVIEWPORT9 at{first(left), first(top), first(left + wide) - first(left), first(top + wide) - first(top), v.MinZ, v.MaxZ}; device->SetViewport(&at);
            const float x = at.Width / wide, y = at.Height / wide;
            const float place[8]{x, y, (at.X + .5f - left) / wide - x / 128, (at.Y + .5f - top) / wide - y / 128, std::floor(std::log2(Drawn / wide) + .3f), static_cast<float>(kind), turned_ ? Room : 1.f, sun};
            device->SetPixelShaderConstantF(0, place, 2); hr = again(); }
        device->SetPixelShader(program.Get()); device->SetPixelShaderConstantF(0, constant, 2);
        for (DWORD s = 0; s < 2; ++s) { device->SetTexture(s, textures[s].Get()); for (size_t n = 0; n < std::size(sampler); ++n) device->SetSamplerState(s, sampler[n].first, kept[s][n]); }
        if (FAILED(hr)) return hr;
        ++counters.kept;
        if (!kind) { colour_cell_ = cell; ++frame_cells_; if (seen_[cell]) counters.ready = game_[1] ? 1u : counters.ready; else { seen_[cell] = true; ++counters.cells; } }
        return S_OK;
    }
};
}

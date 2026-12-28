// Replacement programs of the far ground in the game process (docs/REMASTER-FARGROUND.md).
//
// farground.bin comes from tools/remaster/farground.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact pair is
// replaced, only for one draw. Every failure leaves the original program. All calls come from
// the device's thread. Its sampler and constants belong to nobody else: no shared_owner.
#pragma once
#include "remaster_slots.h"
#include "remaster_material.h"

namespace RemasterFarGround {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr DWORD LandSampler = 11;
constexpr DWORD GameColour = 1;  // the game's own: colour picture of the ground
constexpr UINT GameLight = 34;  // pixel constant: factors of sky light, sunlight, shine
constexpr UINT GameArea = 70;   // vertex constants: corner and size of what the colour picture shows (cm); where its corner lies in it
constexpr UINT FirstConstant = 196, Constants = 4, MapConstant = 203;
// Vertex constants of the game's terrain: regions per row, regions per row of the texture, size of a region (cm);
// share of the texture one region takes; place of the region of this draw.
constexpr UINT GameRegion = 66, GameScale = 68, GamePlace = 72, GameCamera = 12;
enum Level : std::uint32_t { Off = 0, Light = 1, Full = 2, GameSeason = 4 };  // Light: no hollows and ridges, a third fewer instructions. GameSeason, added: the season only on the near layers, as in the game

struct Settings {
    // Meaning: remaster_farground.hlsl.
    float form[4] = {1.1f, .26f, .22f, .32f}, tone[4] = {.3f, 0, 0, .3f}, range[4] = {110, 1 / 190.f, .3f, 0}, edge[4] = {.25f, 1.7f, 0, 0};
    float mip_bias = 0;  // log2(render width / output width)
    std::uint32_t level = Off;
};
// Part of the whole map's textures that the map takes (both axes: every map of the game is square), and their width in metres.
struct Extent { float share = 0, metres = 0; };
// The numbers must belong together exactly, or it is another program's use of the same constants: no guess.
inline bool MapExtent(const float (&region)[4], const float (&scale)[4], const float (&place)[4], Extent& out) {
    const float count = region[0], whole = region[1], size = region[2];
    if (!(count >= 1 && count <= whole && whole <= 256 && count == std::floor(count) && whole == std::floor(whole) && size >= 100 && size <= 100000 && region[3] == size)
        || !(std::fabs(scale[0] * whole - 1) < 1e-4f)) return false;
    const Extent found{count / whole, size * whole * .01f};
    // The region of this draw lies on the map: on a map that is not square one would lie outside.
    for (int n = 0; n < 2; ++n) if (!(place[n] >= 0 && place[n] <= size * (count - 1) + 1 && std::fabs(place[n + 2] * whole * size - place[n]) < 1)) return false;
    out = found;
    return true;
}
// The base ground tells its place on the map and its depth, but not its height. The depth is w = a x + b y + c z + d with the
// game's camera (columns), so z = out[0] w + out[1] x + out[2] y + out[3], in centimetres. All 0: the view is too level to tell.
inline void Heights(const float (&camera)[4][4], float (&out)[4]) {
    const float a = camera[0][3], b = camera[1][3], c = camera[2][3], d = camera[3][3], length = std::sqrt(a * a + b * b + c * c);
    if (!(length > 1e-6f && length < 1e6f && std::fabs(c) > .1f * length && std::isfinite(d))) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    out[0] = 1 / c; out[1] = -a / c; out[2] = -b / c; out[3] = -d / c;
}
struct Counters { std::uint64_t draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0; Extent map; std::uint64_t no_extent = 0, whole_maps = 0, windows = 0; };

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class FarGround {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel; std::uint32_t program = 0; bool known = false; std::uint8_t kind = 0; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::pair<std::uint32_t, std::uint8_t>> table;  // program; its colour picture: 1 whole map, 2 a part of it, 0 neither
    std::vector<std::vector<DWORD>> code;  // first half: full, second half: light
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    std::vector<char> image;
    std::wstring picture_file;
    ComPtr<IDirect3DTexture9> land;
    ComPtr<IDirect3DBaseTexture9> landscape;  // of the game, for the roads (RemasterSlots)
    bool landscape_seen = false, landscape_whole = false;  // this frame: nothing better will come; it is the whole map
    float wide = 0;                                        // of the best picture of this frame
    std::uint8_t kind = 0;                                 // of the program that is bound: 1 whole map, 2 part of it
    ComPtr<IDirect3DPixelShader9> saved, current;  // of the last Begin
    Settings settings;
    bool prepared = false, broken = false, no_land = false;

    bool Table(const std::vector<char>& raw) {
        using namespace RemasterMaterial;
        FileHeader h{};
        if (raw.size() < sizeof h) return false;
        std::memcpy(&h, raw.data(), sizeof h);
        const char* body = raw.data() + sizeof h;
        const size_t length = raw.size() - sizeof h, start = size_t(h.pairs) * sizeof(FilePair), data = start + size_t(h.programs) * sizeof(FileProgram);
        Key hash{};
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.version != 1 || !h.pairs || h.pairs > 64 || !h.programs || h.programs > 32 || h.programs % 2 || h.bytes != length || data > length
            || !Hash(body, length, hash) || hash != h.body) return false;
        for (std::uint32_t n = 0; n < h.programs; ++n) {
            FileProgram p{}; std::memcpy(&p, body + start + n * sizeof p, sizeof p);
            if (p.bytes < 8 || p.bytes % 4 || p.offset > length - data || p.bytes > length - data - p.offset || !Hash(body + data + p.offset, p.bytes, hash) || hash != p.hash) return false;
            std::vector<DWORD> words(p.bytes / 4); std::memcpy(words.data(), body + data + p.offset, p.bytes);
            if (words.front() != 0xffff0300 || words.back() != 0xffff) return false;
            code.push_back(std::move(words));
        }
        for (std::uint32_t n = 0; n < h.pairs; ++n) {
            FilePair p{}; std::memcpy(&p, body + n * sizeof p, sizeof p);
            if (p.program >= h.programs / 2 || (p.group != 1 && p.group != 2 && p.group != 4)) return false;
            table[{p.vertex, p.pixel}] = {p.program, std::uint8_t(p.group >> 1)};
        }
        return true;
    }

    static bool Load(const std::wstring& path, LONGLONG most, std::vector<char>& out) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        LARGE_INTEGER length{};
        bool good = file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &length) && length.QuadPart > 0 && length.QuadPart <= most;
        DWORD got = 0;
        if (good) { out.resize(static_cast<size_t>(length.QuadPart)); good = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size(); }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return good;
    }
    static bool Picture(const std::vector<char>& image) {
        RemasterMaterial::TextureHeader h{};
        if (image.size() <= sizeof h) return false;
        std::memcpy(&h, image.data(), sizeof h);
        size_t total = sizeof h;
        for (std::uint32_t n = 0; n < h.levels && n < 13; ++n) total += size_t(h.size >> n) * (h.size >> n) * 4;
        return !std::memcmp(h.magic, "S7ROCK01", 8) && h.size >= 64 && h.size <= 1024 && !(h.size & (h.size - 1)) && h.levels && h.levels < 13 && (h.size >> (h.levels - 1)) == 1 && total == image.size();
    }

    bool Texture(IDirect3DDevice9* device) {
        if (land) return true;
        if (no_land) return false;
        // The file's copy is kept only until the texture exists: address space is short in this process. After a Release it is
        // read again. A failure is remembered, or every draw would try again just when memory is short.
        no_land = true;
        ++counters.failed;
        if (image.empty() && (!Load(picture_file, 8 << 20, image) || !Picture(image))) { std::vector<char>().swap(image); return false; }
        RemasterMaterial::TextureHeader h{}; std::memcpy(&h, image.data(), sizeof h);
        ComPtr<IDirect3DTexture9> texture;  // managed: survives Reset. 1.3 MiB once.
        if (FAILED(device->CreateTexture(h.size, h.size, h.levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) return false;
        const char* source = image.data() + sizeof h;
        for (UINT n = 0; n < h.levels; ++n) {
            const UINT side = h.size >> n;
            D3DLOCKED_RECT rect{};
            if (FAILED(texture->LockRect(n, &rect, nullptr, 0))) return false;
            for (UINT y = 0; y < side; ++y, source += side * 4) std::memcpy(static_cast<char*>(rect.pBits) + size_t(y) * rect.Pitch, source, side * 4);
            if (FAILED(texture->UnlockRect(n))) return false;
        }
        land = texture; no_land = false; --counters.failed;
        std::vector<char>().swap(image);
        return true;
    }
    // Sampler and constants no program of the game uses; set once per frame.
    bool Prepare(IDirect3DDevice9* device) {
        if (RemasterSlots::sampler11 != this) { prepared = false; RemasterSlots::sampler11 = this; }
        if (prepared) return true;
        if (!Texture(device)) return false;
        DWORD bias; std::memcpy(&bias, &settings.mip_bias, 4);
        const std::pair<D3DSAMPLERSTATETYPE, DWORD> states[]{{D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP}, {D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC}, {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR},
            {D3DSAMP_MIPFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MAXANISOTROPY, settings.level == Full ? 4u : 2u}, {D3DSAMP_MIPMAPLODBIAS, bias}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}};
        for (const auto& s : states) if (FAILED(device->SetSamplerState(LandSampler, s.first, s.second))) return false;
        float values[Constants][4]; std::memcpy(values[0], settings.form, 16); std::memcpy(values[1], settings.tone, 16); std::memcpy(values[2], settings.range, 16); std::memcpy(values[3], settings.edge, 16);
        // Read once a frame, from the first ground draw that tells it. Until then the original is drawn.
        float region[4]{}, scale[4]{}, place[4]{}; Extent map;
        if (FAILED(device->GetVertexShaderConstantF(GameRegion, region, 1)) || FAILED(device->GetVertexShaderConstantF(GameScale, scale, 1)) || FAILED(device->GetVertexShaderConstantF(GamePlace, place, 1)) || !MapExtent(region, scale, place, map)) { ++counters.no_extent; return false; }
        counters.map = map;
        float columns[4][4]{}, solved[4]{};
        if (SUCCEEDED(device->GetVertexShaderConstantF(GameCamera, columns[0], 4))) Heights(columns, solved);
        values[3][2] = solved[0]; values[3][3] = solved[1];
        const float size[4] = {map.share, map.metres, solved[2], solved[3]};
        prepared = SUCCEEDED(device->SetTexture(LandSampler, land.Get())) && SUCCEEDED(device->SetPixelShaderConstantF(FirstConstant, values[0], Constants)) && SUCCEEDED(device->SetPixelShaderConstantF(MapConstant, size, 1)) && RemasterSeason::Bind(device);
        return prepared;
    }

    // Roads hand over to this picture, in this light (remaster_roads.h). The game draws the ground with three pictures: the whole
    // map (PS_MainZero, not with the fine ground), and parts of 1,024 and 512 m that follow the camera and wrap around
    // (PSMainBase). They show the same colours; the widest one of the frame is taken.
    void See(IDirect3DDevice9* device, bool whole) {
        float light[4]{}, area[2][4]{};
        ComPtr<IDirect3DBaseTexture9> bound;
        const float size = counters.map.metres * 100, map = size * counters.map.share;
        if (FAILED(device->GetVertexShaderConstantF(GameArea, area[0], 2)) || !(area[0][2] >= 100 && area[0][2] <= 1e7f && area[0][3] == area[0][2]) || area[0][2] <= wide) return;
        if (whole && !(area[0][0] <= 1 && area[0][1] <= 1 && area[0][0] + area[0][2] >= map - 1 && area[0][1] + area[0][3] >= map - 1)) return;
        if (!whole && !(area[1][0] >= 0 && area[1][0] <= 1 && area[1][1] >= 0 && area[1][1] <= 1)) return;
        if (FAILED(device->GetTexture(GameColour, &bound)) || !bound || FAILED(device->GetPixelShaderConstantF(GameLight, light, 1)) || !(light[0] > .1f && light[0] < 10) || !(light[1] > .1f && light[1] < 10)) return;
        landscape = bound; landscape_whole = whole; wide = area[0][2]; landscape_seen = whole || wide > 100000; ++(whole ? counters.whole_maps : counters.windows);
        RemasterSlots::landscape = bound.Get(); std::memcpy(RemasterSlots::ground_light, light, 8);
        auto& place = RemasterSlots::landscape_place;
        for (int n = 0; n < 2; ++n) {
            place[1][n] = -area[0][n] / wide; place[1][n + 2] = size / wide;
            // The game's own GetTweakedDiffuseMapCoordinates.
            place[0][n] = whole ? place[1][n] : area[1][n] + .5f / 2048 + place[1][n] * (2047.f / 2048); place[0][n + 2] = place[1][n + 2] * (whole ? 1 : 2047.f / 2048);
        }
    }
    void Forget() { if (landscape) RemasterSlots::landscape = nullptr; landscape.Reset(); wide = 0; }

    Entry& Find(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        const auto known = seen.find(address);
        if (known != seen.end()) return known->second;
        if (seen.size() >= 4096) seen.clear();
        Entry entry; entry.vertex = vertex; entry.pixel = pixel;  // the references keep the addresses unique
        Key v{}, p{};
        const auto row = RemasterMaterial::Identity(vertex, v) && RemasterMaterial::Identity(pixel, p) ? table.find({v, p}) : table.end();
        if (row == table.end()) ++counters.unknown;
        else { entry.known = true; entry.program = row->second.first; entry.kind = row->second.second; ++counters.pairs; }
        return seen.emplace(address, std::move(entry)).first->second;
    }
    IDirect3DPixelShader9* Program(IDirect3DDevice9* device, std::uint32_t n) {
        if (settings.level == Light) n += static_cast<std::uint32_t>(code.size() / 2);
        if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
        return made[n].Get();
    }

public:
    Counters counters;

    bool Open(const std::wstring& programs, const std::wstring& picture, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        if (!Load(programs, 1 << 20, raw) || !Table(raw) || !Load(picture, 8 << 20, image) || !Picture(image)) { Close(); return false; }
        picture_file = picture;
        made.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) { settings = wanted; Frame(); if (settings.level == Off) Forget(); }
    // Each Present, and after a state block or Reset changed the device behind us.
    // A part of the map moves with the camera: its place is only right in its own frame.
    void Frame() { prepared = landscape_seen = false; kind = 0; wide = 0; if (!landscape_whole) Forget(); saved.Reset(); current.Reset(); }

    // A pair seen before that is no far ground. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.known;
    }
    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (settings.level == Off || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(vertex, pixel);
        current.Reset(); saved.Reset();
        if (!entry.known) return false;
        const ComPtr<IDirect3DPixelShader9> replacement = Program(device, entry.program);
        if (!replacement || !Prepare(device) || FAILED(device->GetPixelShader(&saved)) || !saved) return false;
        current = replacement;
        kind = entry.kind; Look(device);
        return Again(device);
    }
    // The game has bound no other program since the last Begin that returned true, nor was there a Frame, Set or
    // Release: the same replacement without a new look. Hundreds of ground tiles follow each other like this.
    bool Again(IDirect3DDevice9* device) {
        if (!current || !saved || !prepared || RemasterSlots::sampler11 != this || broken || FAILED(device->SetPixelShader(current.Get()))) return false;
        ++counters.draws;
        return true;
    }
    // Also at draws for which the program simply stays bound: the game changes picture and place between tiles.
    bool Looking() const noexcept { return kind && !landscape_seen; }
    void Look(IDirect3DDevice9* device) { if (Looking()) See(device, kind == 1); }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
    }

    // Before the device goes away. The bound texture is taken back first.
    void Release(IDirect3DDevice9* device) {
        if (device && land) device->SetTexture(LandSampler, nullptr);
        land.Reset(); no_land = false; Frame(); Forget(); seen.clear();
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close(IDirect3DDevice9* device = nullptr) { Release(device); table.clear(); code.clear(); made.clear(); tried.clear(); image.clear(); broken = false; }
};
}

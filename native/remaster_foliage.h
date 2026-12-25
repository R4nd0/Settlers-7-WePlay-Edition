// Replacement foliage programs in the game process (docs/REMASTER-FOLIAGE.md).
//
// foliage.bin comes from tools/remaster/foliage.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact pair is
// replaced, only for one draw. Every failure leaves the original program. All calls
// come from the device's thread. Its constants belong to nobody else: no shared_owner.
// Small plants also get the game's own vertex program with one more output; both or none.
#pragma once
#include "remaster_material.h"

namespace RemasterFoliage {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr UINT FirstConstant = 208, Constants = 2, FirstPlantConstant = 210, PlantConstants = 5;
constexpr DWORD GroundSampler = 15, GameGroundSampler = 5;  // own; where the game's grass has its colour map of the landscape
constexpr std::uint32_t Trees = 1, Plants = 2, VertexProgram = 4;

struct Settings {
    // Form, light through leaves, soft self shadow, cool shade; warm sun side, bark, form and light of billboards.
    float crown[4] = {1, 1, 1, 1}, tone[4] = {1, 1, 1, 1};
    // Light through blades, dark root, variation, soft edge.
    float plant[4] = {1, 1, 1, 1};
    bool enabled = false, plants = false, dense = true;  // dense: tips and core of a tuft told apart
};
struct Counters { std::uint64_t draws = 0, plant_draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0; };

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class Foliage {
    // ground_replacement: for grass on which the ground materials are at work already.
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex, vertex_replacement; ComPtr<IDirect3DPixelShader9> pixel, replacement, ground_replacement; bool plant = false; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::uint32_t> table, plant_table;
    std::map<Key, std::uint32_t> vertex_table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<ComPtr<IDirect3DVertexShader9>> made_vertex;
    std::vector<bool> tried;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DPixelShader9> saved, current;  // of the last Begin
    ComPtr<IDirect3DVertexShader9> saved_vertex, current_vertex;
    ComPtr<IDirect3DBaseTexture9> landscape;  // the game's, only seen
    float plant_values[PlantConstants][4]{};
    bool plant_prepared = false, light_seen = false, current_ground = false, current_plant = false;
    Settings settings;
    bool prepared = false, broken = false;

    bool Table(const std::vector<char>& raw) {
        using namespace RemasterMaterial;
        FileHeader h{};
        if (raw.size() < sizeof h) return false;
        std::memcpy(&h, raw.data(), sizeof h);
        const char* body = raw.data() + sizeof h;
        const size_t length = raw.size() - sizeof h, start = size_t(h.pairs) * sizeof(FilePair), data = start + size_t(h.programs) * sizeof(FileProgram);
        Key hash{};
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.version != 1 || !h.pairs || h.pairs > 64 || !h.programs || h.programs > 32 || h.bytes != length || data > length
            || !Hash(body, length, hash) || hash != h.body) return false;
        for (std::uint32_t n = 0; n < h.programs; ++n) {
            FileProgram p{}; std::memcpy(&p, body + start + n * sizeof p, sizeof p);
            if (p.bytes < 8 || p.bytes % 4 || p.offset > length - data || p.bytes > length - data - p.offset || !Hash(body + data + p.offset, p.bytes, hash) || hash != p.hash) return false;
            std::vector<DWORD> words(p.bytes / 4); std::memcpy(words.data(), body + data + p.offset, p.bytes);
            if ((words.front() != 0xffff0300 && words.front() != 0xfffe0300) || words.back() != 0xffff) return false;
            code.push_back(std::move(words));
        }
        for (std::uint32_t n = 0; n < h.pairs; ++n) {
            FilePair p{}; std::memcpy(&p, body + n * sizeof p, sizeof p);
            if (p.program >= h.programs || (p.group != Trees && p.group != Plants && p.group != VertexProgram) || (code[p.program].front() == 0xfffe0300) != (p.group == VertexProgram)) return false;
            if (p.group == VertexProgram) vertex_table[p.vertex] = p.program;
            else (p.group == Trees ? table : plant_table)[{p.vertex, p.pixel}] = p.program;
        }
        return true;
    }

    static bool Load(const std::wstring& path, std::vector<char>& out) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        LARGE_INTEGER length{};
        bool good = file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &length) && length.QuadPart > 0 && length.QuadPart <= 1 << 20;
        DWORD got = 0;
        if (good) { out.resize(static_cast<size_t>(length.QuadPart)); good = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size(); }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return good;
    }

    ComPtr<IDirect3DPixelShader9> Pixel(IDirect3DDevice9* device, std::uint32_t n) {
        if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
        return made[n];
    }

    Entry& Find(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        const auto known = seen.find(address);
        if (known != seen.end()) return known->second;
        if (seen.size() >= 4096) seen.clear();
        Entry entry; entry.vertex = vertex; entry.pixel = pixel;  // the references keep the addresses unique
        Key v{}, p{}, ground{}; ground.fill(0xff);
        if (RemasterMaterial::Identity(vertex, v) && RemasterMaterial::Identity(pixel, p)) {
            const auto tree = table.find({v, p}), plant = plant_table.find({v, p}), detailed = plant_table.find({ground, p});
            const auto place = vertex_table.find(v);
            if (tree != table.end()) entry.replacement = Pixel(device, tree->second);
            else if (plant != plant_table.end() && place == vertex_table.end()) { entry.plant = true; entry.replacement = Pixel(device, plant->second); }  // corn: its picture tells the height
            else if (plant != plant_table.end()) {
                entry.plant = true;
                const std::uint32_t n = place->second;
                if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreateVertexShader(code[n].data(), &made_vertex[n]))) ++counters.programs; else ++counters.failed; }
                if (made_vertex[n]) { entry.vertex_replacement = made_vertex[n]; entry.replacement = Pixel(device, plant->second); }
                if (entry.replacement && detailed != plant_table.end()) entry.ground_replacement = Pixel(device, detailed->second);
            }
        }
        if (entry.replacement) ++counters.pairs; else ++counters.unknown;
        return seen.emplace(address, std::move(entry)).first->second;
    }

    bool Upload(IDirect3DDevice9* device) { return SUCCEEDED(device->SetPixelShaderConstantF(FirstPlantConstant, plant_values[0], PlantConstants)); }

    // Once per frame camera and sun, which every plant's vertex program has, and at the first grass the landscape
    // and the share of the light on it. Plants drawn before that use the last frame's: neither moves.
    bool PlantFrame(IDirect3DDevice9* device, bool grass) {
        auto& v = plant_values;
        if (RemasterSlots::sampler15 != this) { plant_prepared = false; RemasterSlots::sampler15 = this; }
        if (!plant_prepared) {
            std::memcpy(v[0], settings.plant, 16);
            float sun[2][4]{};
            if (FAILED(device->GetVertexShaderConstantF(16, v[4], 1)) || FAILED(device->GetVertexShaderConstantF(20, sun[0], 2))) return false;
            std::memcpy(v[2], sun[0], 12); std::memcpy(v[3], sun[1], 12);
            if (!landscape) v[2][3] = v[3][3] = 1;
            v[4][3] = settings.dense ? 1.f : 0.f;
            for (const auto& s : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_CLAMP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_CLAMP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)},
                {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_NONE)}, {D3DSAMP_MIPMAPLODBIAS, DWORD(0)}, {D3DSAMP_SRGBTEXTURE, DWORD(FALSE)}, {D3DSAMP_MAXMIPLEVEL, DWORD(0)}}) if (FAILED(device->SetSamplerState(GroundSampler, s.first, s.second))) return false;
            if (FAILED(device->SetTexture(GroundSampler, landscape.Get())) || !Upload(device) || !RemasterSeason::Bind(device)) return false;
            plant_prepared = true;
        }
        if (grass && !light_seen) {
            float size[4]{}, share[4]{};
            ComPtr<IDirect3DBaseTexture9> bound;
            if (FAILED(device->GetVertexShaderConstantF(73, size, 1)) || FAILED(device->GetPixelShaderConstantF(33, share, 1)) || FAILED(device->GetTexture(GameGroundSampler, &bound))) return false;
            if (bound != landscape) { landscape = bound; if (FAILED(device->SetTexture(GroundSampler, landscape.Get()))) return false; }
            float next[PlantConstants][4]; std::memcpy(next, v, sizeof next);
            std::memcpy(next[1], size, 12); next[1][3] = landscape ? 1.f : 0.f; next[2][3] = share[0]; next[3][3] = share[1];
            if (std::memcmp(next, v, sizeof next)) { std::memcpy(v, next, sizeof next); if (!Upload(device)) return false; }
            light_seen = true;
        }
        return true;
    }

public:
    Counters counters;

    bool Open(const std::wstring& programs, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        if (!Load(programs, raw) || !Table(raw)) { Close(); return false; }
        made.resize(code.size()); made_vertex.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) { settings = wanted; Frame(); }
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = plant_prepared = light_seen = false; Forget(); }
private:
    void Forget() { saved.Reset(); current.Reset(); saved_vertex.Reset(); current_vertex.Reset(); }
public:

    // A pair seen before that is no plant. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && (!known->second.replacement || (known->second.plant && !settings.plants));
    }
    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    // ground: the ground materials have put their program in place of the game's for this draw.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel, bool ground = false) {
        if (!settings.enabled || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        Forget();
        if (!entry.replacement || (entry.plant && !settings.plants) || (ground && !entry.ground_replacement)) return false;
        if (entry.plant) { if (!PlantFrame(device, entry.ground_replacement)) return false; }
        else if (!prepared) {
            float values[Constants][4]; std::memcpy(values[0], settings.crown, 16); std::memcpy(values[1], settings.tone, 16);
            if (FAILED(device->SetPixelShaderConstantF(FirstConstant, values[0], Constants))) return false;
            prepared = true;
        }
        if (FAILED(device->GetPixelShader(&saved)) || !saved) return false;
        if (entry.vertex_replacement && (FAILED(device->GetVertexShader(&saved_vertex)) || !saved_vertex)) return false;
        current = ground ? entry.ground_replacement : entry.replacement; current_vertex = entry.vertex_replacement; current_ground = ground; current_plant = entry.plant;
        return Again(device, ground);
    }
    // The game has bound no other program since the last Begin that returned true, nor was there a Frame, Set or Release.
    bool Again(IDirect3DDevice9* device, bool ground = false) {
        if (!current || !saved || broken || ground != current_ground || !(current_plant ? plant_prepared && RemasterSlots::sampler15 == this : prepared)) return false;
        if (current_vertex && FAILED(device->SetVertexShader(current_vertex.Get()))) return false;
        if (FAILED(device->SetPixelShader(current.Get()))) { if (current_vertex && FAILED(device->SetVertexShader(saved_vertex.Get()))) broken = true; return false; }
        ++(current_plant ? counters.plant_draws : counters.draws);
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
        if (current_vertex && FAILED(device->SetVertexShader(saved_vertex.Get()))) broken = true;
    }

    // Before the device goes away or is reset. The game's own map is given back first.
    void Release(IDirect3DDevice9* device) {
        Frame(); seen.clear();
        if (device && landscape) device->SetTexture(GroundSampler, nullptr);
        landscape.Reset(); std::memset(plant_values, 0, sizeof plant_values);
        for (auto& shader : made) shader.Reset();
        for (auto& shader : made_vertex) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(nullptr); table.clear(); plant_table.clear(); vertex_table.clear(); code.clear(); made.clear(); made_vertex.clear(); tried.clear(); broken = false; }
};
}

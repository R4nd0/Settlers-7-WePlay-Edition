// Replacement programs of roads, paths and yards in the game process (docs/REMASTER-ROADS.md).
//
// roads.bin comes from tools/remaster/roads.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact pair is
// replaced, only for one draw. Every failure leaves the original program. All calls
// come from the device's thread. Constants and sampler belong to nobody else: no shared_owner.
#pragma once
#include "remaster_slots.h"
#include "remaster_material.h"

namespace RemasterRoads {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr UINT FirstConstant = 200, Constants = 3;
constexpr DWORD Sampler = 11, GroundSampler = 15;  // the second for the colour map of the landscape, shared with grass
constexpr UINT FarConstant = 183;  // three

struct Settings {
    // Slope, tone, wheel ruts, small shadows; painted stones: relief, contrast, gain of the game's normal map,
    // calm of the tone; border: height, sharpness, full level.
    float ground[4] = {.48f, .17f, 1, .5f}, paving[4] = {1.8f, .9f, 1.4f, .6f}, edge[4] = {1, 1, 1, 0};
    float mip_bias = .2f;
    bool enabled = false, far_colour = true;  // far_colour: roads take on the colour of the map before they end
};
struct Counters { std::uint64_t draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0; };

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class Roads {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::uint32_t> table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    std::vector<char> image;
    std::wstring picture_file;
    ComPtr<IDirect3DTexture9> detail;
    ComPtr<IDirect3DPixelShader9> saved, current;  // of the last Begin
    Settings settings;
    bool prepared = false, broken = false, no_detail = false;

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
            if (words.front() != 0xffff0300 || words.back() != 0xffff) return false;
            code.push_back(std::move(words));
        }
        for (std::uint32_t n = 0; n < h.pairs; ++n) {
            FilePair p{}; std::memcpy(&p, body + n * sizeof p, sizeof p);
            if (p.program >= h.programs || p.group != 1) return false;
            table[{p.vertex, p.pixel}] = p.program;
        }
        return true;
    }

    static bool Load(const std::wstring& path, std::vector<char>& out) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        LARGE_INTEGER length{};
        bool good = file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &length) && length.QuadPart > 0 && length.QuadPart <= 8 << 20;
        DWORD got = 0;
        if (good) { out.resize(static_cast<size_t>(length.QuadPart)); good = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size(); }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return good;
    }

    static bool Picture(const std::vector<char>& raw) {
        RemasterMaterial::TextureHeader h{};
        if (raw.size() < sizeof h) return false;
        std::memcpy(&h, raw.data(), sizeof h);
        if (std::memcmp(h.magic, "S7ROCK01", 8) || h.size != 1024 || h.levels != 11) return false;
        size_t total = sizeof h;
        for (UINT n = 0; n < h.levels; ++n) total += size_t(h.size >> n) * (h.size >> n) * 4;
        return total == raw.size();
    }

    bool Detail(IDirect3DDevice9* device) {
        if (detail) return true;
        if (no_detail) return false;
        // The file's copy is kept only until the texture exists: address space is short in this process. After a Release it is
        // read again. A failure is remembered, or every draw would try again just when memory is short.
        no_detail = true;
        ++counters.failed;
        if (image.empty() && (!Load(picture_file, image) || !Picture(image))) { std::vector<char>().swap(image); return false; }
        ComPtr<IDirect3DTexture9> texture;  // managed: survives Reset. 5.3 MiB once.
        if (FAILED(device->CreateTexture(1024, 1024, 11, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) return false;
        const char* source = image.data() + sizeof(RemasterMaterial::TextureHeader);
        for (UINT n = 0; n < 11; ++n) {
            const UINT side = 1024 >> n;
            D3DLOCKED_RECT rect{};
            if (FAILED(texture->LockRect(n, &rect, nullptr, 0))) return false;
            for (UINT y = 0; y < side; ++y, source += side * 4) std::memcpy(static_cast<char*>(rect.pBits) + size_t(y) * rect.Pitch, source, side * 4);
            if (FAILED(texture->UnlockRect(n))) return false;
        }
        detail = texture; no_detail = false; --counters.failed;
        std::vector<char>().swap(image);
        return true;
    }

    // The picture into which the roads go over, as grass has it, and the light of the ground. Without the far ground nobody
    // has seen them: then the roads keep the game's end.
    bool Far(IDirect3DDevice9* device) {
        IDirect3DBaseTexture9* const map = settings.far_colour ? RemasterSlots::landscape : nullptr;
        float values[3][4] = {{}, {}, {RemasterSlots::ground_light[0], RemasterSlots::ground_light[1], map ? 1.f : 0.f, 0}}; std::memcpy(values[0], RemasterSlots::landscape_place, 32);
        for (const auto& s : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)},
            {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_NONE)}, {D3DSAMP_MIPMAPLODBIAS, DWORD(0)}, {D3DSAMP_SRGBTEXTURE, DWORD(FALSE)}, {D3DSAMP_MAXMIPLEVEL, DWORD(0)}}) if (FAILED(device->SetSamplerState(GroundSampler, s.first, s.second))) return false;
        return SUCCEEDED(device->SetTexture(GroundSampler, map)) && SUCCEEDED(device->SetPixelShaderConstantF(FarConstant, values[0], 3)) && RemasterSeason::Bind(device);
    }
    // Sampler and constants no program of the game uses; set once per frame.
    bool Prepare(IDirect3DDevice9* device) {
        if (RemasterSlots::sampler11 != this) { prepared = false; RemasterSlots::sampler11 = this; }
        if (RemasterSlots::sampler15 != this) { prepared = false; RemasterSlots::sampler15 = this; }
        if (prepared) return true;
        if (!Detail(device)) return false;
        DWORD bias; std::memcpy(&bias, &settings.mip_bias, 4);
        const std::pair<D3DSAMPLERSTATETYPE, DWORD> states[]{{D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP}, {D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC}, {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR},
            {D3DSAMP_MIPFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MAXANISOTROPY, settings.edge[2] > .5f ? 4u : 2u}, {D3DSAMP_MIPMAPLODBIAS, bias}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}};
        for (const auto& s : states) if (FAILED(device->SetSamplerState(Sampler, s.first, s.second))) return false;
        float values[Constants][4]; std::memcpy(values[0], settings.ground, 16); std::memcpy(values[1], settings.paving, 16); std::memcpy(values[2], settings.edge, 16);
        prepared = SUCCEEDED(device->SetTexture(Sampler, detail.Get())) && SUCCEEDED(device->SetPixelShaderConstantF(FirstConstant, values[0], Constants)) && Far(device);
        return prepared;
    }

    Entry& Find(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        const auto known = seen.find(address);
        if (known != seen.end()) return known->second;
        if (seen.size() >= 4096) seen.clear();
        Entry entry; entry.vertex = vertex; entry.pixel = pixel;  // the references keep the addresses unique
        Key v{}, p{};
        const auto row = RemasterMaterial::Identity(vertex, v) && RemasterMaterial::Identity(pixel, p) ? table.find({v, p}) : table.end();
        if (row == table.end()) ++counters.unknown;
        else {
            const std::uint32_t n = row->second;
            if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
            entry.replacement = made[n];
            ++counters.pairs;
        }
        return seen.emplace(address, std::move(entry)).first->second;
    }

public:
    Counters counters;

    bool Open(const std::wstring& programs, const std::wstring& picture, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        if (!Load(programs, raw) || !Table(raw) || !Load(picture, image) || !Picture(image)) { Close(); return false; }
        picture_file = picture;
        made.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) { settings = wanted; Frame(); }
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = false; saved.Reset(); current.Reset(); }

    // A pair seen before that is no road or yard. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.replacement;
    }
    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!settings.enabled || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        current.Reset(); saved.Reset();
        if (!entry.replacement) return false;
        if (!Prepare(device)) return false;
        if (FAILED(device->GetPixelShader(&saved)) || !saved) return false;
        current = entry.replacement;
        return Again(device);
    }
    // The game has bound no other program since the last Begin that returned true, nor was there a Frame, Set or Release.
    bool Again(IDirect3DDevice9* device) {
        if (!current || !saved || !prepared || RemasterSlots::sampler11 != this || RemasterSlots::sampler15 != this || broken || FAILED(device->SetPixelShader(current.Get()))) return false;
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
    }

    // Before the device goes away. A bound texture is taken back first.
    void Release(IDirect3DDevice9* device) {
        if (device && detail) { device->SetTexture(Sampler, nullptr); device->SetTexture(GroundSampler, nullptr); }
        detail.Reset(); no_detail = false; Frame(); seen.clear();
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(nullptr); image.clear(); table.clear(); code.clear(); made.clear(); tried.clear(); broken = false; }
};
}

// Replacement material programs in the game process (docs/REMASTER-MATERIALS.md).
//
// materials.bin comes from tools/remaster/materials.py on the player's PC and
// names original vertex/pixel pairs by SHA-256 of their executable words. Only
// an exact pair is replaced, only for the duration of one draw. Every failure
// leaves the original program. All calls come from the device's thread.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <d3d9.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace RemasterMaterial {
using Microsoft::WRL::ComPtr;
using Key = std::array<unsigned char, 32>;
constexpr DWORD DetailSampler = 12;
constexpr UINT FirstConstant = 216;
enum Group : std::uint32_t { Rock = 1, Stone = 2 };

#pragma pack(push, 1)
struct FileHeader { char magic[8]; std::uint32_t version, pairs, programs, bytes; Key body; };
struct FilePair { Key vertex, pixel; std::uint32_t program, group; };
struct FileProgram { std::uint32_t offset, bytes; Key hash; };
struct TextureHeader { char magic[8]; std::uint32_t size, levels; };
#pragma pack(pop)
static_assert(sizeof(FileHeader) == 56 && sizeof(FilePair) == 72 && sizeof(FileProgram) == 40 && sizeof(TextureHeader) == 16, "file layout");

inline bool Hash(const void* data, size_t bytes, Key& out) {
    static const BCRYPT_ALG_HANDLE provider = [] { BCRYPT_ALG_HANDLE h = nullptr; BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, 0); return h; }();
    return provider && BCryptHash(provider, nullptr, 0, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(bytes), out.data(), 32) >= 0;
}

// SHA-256 of a shader model 3 program without its comments (as on12_motion_assets.executable).
inline bool Executable(const std::vector<DWORD>& words, Key& out) {
    if (words.size() < 2 || (words[0] != 0xfffe0300 && words[0] != 0xffff0300)) return false;
    std::vector<DWORD> kept{words[0]};
    for (size_t at = 1; at < words.size();) {
        const DWORD token = words[at], op = token & 0xffff;
        if (token == 0xffff) {
            if (at + 1 != words.size()) return false;
            kept.push_back(token);
            return Hash(kept.data(), kept.size() * 4, out);
        }
        const size_t count = op == 0xfffe ? (token >> 16) & 0x7fff : (token >> 24) & 15;
        if (count > words.size() - at - 1) return false;
        if (op != 0xfffe) kept.insert(kept.end(), words.begin() + at, words.begin() + at + count + 1);
        at += count + 1;
    }
    return false;
}

template<class Shader> bool Identity(Shader* shader, Key& out) {
    UINT bytes = 0;
    if (!shader || FAILED(shader->GetFunction(nullptr, &bytes)) || bytes < 8 || bytes % 4 || bytes > 1u << 20) return false;
    std::vector<DWORD> words(bytes / 4);
    return SUCCEEDED(shader->GetFunction(words.data(), &bytes)) && Executable(words, out);
}

struct Settings {
    // Rock: slope, albedo, cavity, second scale. Stone: normal sharpening, highlight, sky reflection, highlight filter.
    float rock[4] = {1.1f, .25f, .8f, 1}, stone[4] = {.8f, 1, .5f, 2};
    float mip_bias = 0;         // log2(render size / output size)
    std::uint32_t groups = 0;   // off: no pair is ever replaced
    std::uint32_t anisotropy = 4;
};

struct Counters { std::uint64_t draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0, frames = 0; };

// Holds Direct3D objects: Release() before the device ends, and never destroy a static
// instance while Windows unloads the DLL (keep it behind a pointer that is not deleted).
class Materials {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; std::uint32_t group = 0; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::pair<std::uint32_t, std::uint32_t>> table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::vector<char> image;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DTexture9> detail;
    ComPtr<IDirect3DPixelShader9> saved;
    Settings settings;
    bool prepared = false, broken = false;

    static bool Load(const std::wstring& path, size_t limit, std::vector<char>& out) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        LARGE_INTEGER size{};
        bool good = file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= static_cast<LONGLONG>(limit);
        DWORD got = 0;
        if (good) { out.resize(static_cast<size_t>(size.QuadPart)); good = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size(); }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return good;
    }

    bool Table(const std::vector<char>& raw) {
        FileHeader h{};
        if (raw.size() < sizeof h) return false;
        std::memcpy(&h, raw.data(), sizeof h);
        const char* body = raw.data() + sizeof h;
        const size_t size = raw.size() - sizeof h, start = size_t(h.pairs) * sizeof(FilePair), data = start + size_t(h.programs) * sizeof(FileProgram);
        Key hash{};
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.version != 1 || !h.pairs || h.pairs > 1024 || !h.programs || h.programs > 256 || h.bytes != size || data > size
            || !Hash(body, size, hash) || hash != h.body) return false;
        for (std::uint32_t n = 0; n < h.programs; ++n) {
            FileProgram p{}; std::memcpy(&p, body + start + n * sizeof p, sizeof p);
            if (p.bytes < 8 || p.bytes % 4 || p.offset > size - data || p.bytes > size - data - p.offset || !Hash(body + data + p.offset, p.bytes, hash) || hash != p.hash) return false;
            std::vector<DWORD> words(p.bytes / 4); std::memcpy(words.data(), body + data + p.offset, p.bytes);
            if (words.front() != 0xffff0300 || words.back() != 0xffff) return false;
            code.push_back(std::move(words));
        }
        for (std::uint32_t n = 0; n < h.pairs; ++n) {
            FilePair p{}; std::memcpy(&p, body + n * sizeof p, sizeof p);
            if (p.program >= h.programs || (p.group != Rock && p.group != Stone)) return false;
            table[{p.vertex, p.pixel}] = {p.program, p.group};
        }
        return true;
    }

    bool Detail(IDirect3DDevice9* device) {
        if (detail) return true;
        TextureHeader h{};
        if (image.size() < sizeof h) return false;
        std::memcpy(&h, image.data(), sizeof h);
        // Managed: survives Reset. 5.3 MiB once.
        ComPtr<IDirect3DTexture9> texture;
        if (FAILED(device->CreateTexture(h.size, h.size, h.levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) return false;
        const char* source = image.data() + sizeof h;
        for (UINT n = 0; n < h.levels; ++n) {
            const UINT side = h.size >> n;
            D3DLOCKED_RECT rect{};
            if (FAILED(texture->LockRect(n, &rect, nullptr, 0))) return false;
            for (UINT y = 0; y < side; ++y, source += side * 4) std::memcpy(static_cast<char*>(rect.pBits) + size_t(y) * rect.Pitch, source, side * 4);
            if (FAILED(texture->UnlockRect(n))) return false;
        }
        detail = texture;
        return true;
    }

    // Sampler and constants no program of the game uses; set once per frame.
    bool Prepare(IDirect3DDevice9* device) {
        if (prepared) return true;
        if (!Detail(device)) return false;
        DWORD bias; std::memcpy(&bias, &settings.mip_bias, 4);
        const std::pair<D3DSAMPLERSTATETYPE, DWORD> states[]{{D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP}, {D3DSAMP_MINFILTER, settings.anisotropy > 1 ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR},
            {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MIPFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MAXANISOTROPY, settings.anisotropy}, {D3DSAMP_MIPMAPLODBIAS, bias}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}};
        for (const auto& s : states) if (FAILED(device->SetSamplerState(DetailSampler, s.first, s.second))) return false;
        float values[8]; std::memcpy(values, settings.rock, 16); std::memcpy(values + 4, settings.stone, 16);
        prepared = SUCCEEDED(device->SetTexture(DetailSampler, detail.Get())) && SUCCEEDED(device->SetPixelShaderConstantF(FirstConstant, values, 2));
        return prepared;
    }

    Entry& Find(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        const auto known = seen.find(address);
        if (known != seen.end()) return known->second;
        if (seen.size() >= 4096) seen.clear();
        Entry entry; entry.vertex = vertex; entry.pixel = pixel;  // the references keep the addresses unique
        Key v{}, p{};
        const auto row = Identity(vertex, v) && Identity(pixel, p) ? table.find({v, p}) : table.end();
        if (row == table.end()) ++counters.unknown;
        else {
            const std::uint32_t n = row->second.first;
            if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
            entry.replacement = made[n]; entry.group = row->second.second;
            ++counters.pairs;
        }
        return seen.emplace(address, std::move(entry)).first->second;
    }

public:
    Counters counters;

    bool Open(const std::wstring& materials, const std::wstring& texture, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        TextureHeader h{};
        bool good = Load(materials, 1u << 20, raw) && Table(raw) && Load(texture, 8u << 20, image) && image.size() > sizeof h;
        if (good) {
            std::memcpy(&h, image.data(), sizeof h);
            size_t total = sizeof h;
            for (std::uint32_t n = 0; n < h.levels && n < 13; ++n) total += size_t(h.size >> n) * (h.size >> n) * 4;
            good = !std::memcmp(h.magic, "S7ROCK01", 8) && h.size >= 64 && h.size <= 1024 && !(h.size & (h.size - 1)) && h.levels && (h.size >> (h.levels - 1)) == 1 && total == image.size();
        }
        if (!good) { Close(); return false; }
        made.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) { settings = wanted; prepared = false; }
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = false; ++counters.frames; }

    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!settings.groups || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        if (!entry.replacement || !(settings.groups & entry.group) || !Prepare(device) || FAILED(device->GetPixelShader(&saved))) return false;
        if (FAILED(device->SetPixelShader(entry.replacement.Get()))) { saved.Reset(); return false; }
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
        saved.Reset();
    }

    // Before the device goes away. A bound texture is taken back first.
    void Release(IDirect3DDevice9* device) {
        if (device && detail) device->SetTexture(DetailSampler, nullptr);
        seen.clear(); detail.Reset(); saved.Reset(); prepared = false;
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(nullptr); table.clear(); code.clear(); made.clear(); tried.clear(); image.clear(); broken = false; }
};

struct Draw {
    Materials* materials; IDirect3DDevice9* device;
    Draw(Materials* m, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p) : materials(m && m->Begin(d, v, p) ? m : nullptr), device(d) {}
    ~Draw() { if (materials) materials->End(device); }
    Draw(const Draw&) = delete;
    Draw& operator=(const Draw&) = delete;
};
}

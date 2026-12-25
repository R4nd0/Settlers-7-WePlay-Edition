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
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>
#include "remaster_slots.h"
#pragma comment(lib, "bcrypt.lib")

namespace RemasterMaterial {
using Microsoft::WRL::ComPtr;
using Key = std::array<unsigned char, 32>;
constexpr DWORD DetailSampler = 12;  // rock, then grass and soil
// Materials and water share samplers 13, 14 and c218-c223: too few are free for both.
// Who set them last; the other one sets its own again before it draws.
inline const void* shared_owner = nullptr;
constexpr unsigned Textures = 3;
constexpr UINT FirstConstant = 216;
enum Group : std::uint32_t { Rock = 1, Stone = 2, Ground = 4, Relief = 8, Few = 16, Surfaces = 32 };  // Relief: a part of the other three; Few: the same with fewer samples; Surfaces: a part of Stone

#pragma pack(push, 1)
struct FileHeader { char magic[8]; std::uint32_t version, pairs, programs, bytes; Key body; };
struct FilePair { Key vertex, pixel; std::uint32_t program, group; };
struct FileProgram { std::uint32_t offset, bytes; Key hash; };
struct TextureHeader { char magic[8]; std::uint32_t size, levels; };
struct ClassHeader { char magic[8]; std::uint32_t width, height, count; };            // then A8L8
struct DrawnHeader { char magic[8]; std::uint32_t width, height, levels; float metres; };  // then every level, A8R8G8B8
#pragma pack(pop)
static_assert(sizeof(FileHeader) == 56 && sizeof(FilePair) == 72 && sizeof(FileProgram) == 40 && sizeof(TextureHeader) == 16 && sizeof(ClassHeader) == 20 && sizeof(DrawnHeader) == 24, "file layout");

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
    // Slope, tone, height blend, colour border in metres; ground: gain of the game's detail, second size, soft, warm tips.
    float meadow[4] = {.5f, .32f, .6f, .3f}, earth[4] = {.55f, .28f, .6f, .3f}, ground[4] = {.8f, .7f, .15f, 0};
    // Relief (needs the switch bit Relief): height range in cm of rock, stone, ground; strength of its sun shadow.
    float relief[4] = {45, 16, 16, .9f};
    float steps[4] = {16, 12, 1.8f, 5};  // samples along the view and toward the sun (Few: 6 and 5), slope gain of rock and stone
    float surface[3] = {1, 1, 1};  // own drawn surfaces (needs the switch bit Surfaces): tone, slope, light
    float mip_bias = 0;         // log2(render size / output size)
    float ground_bias = .4f;    // the same for grass and soil; with less they shimmer more than the ground of the game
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
    std::array<std::vector<char>, Textures> image;  // only until their textures exist
    std::array<std::wstring, Textures> file;        // to read them again after Release; empty: not used
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    std::array<ComPtr<IDirect3DTexture9>, Textures> detail;
    ComPtr<IDirect3DPixelShader9> saved, current;  // of the last Begin
    std::array<std::pair<const void*, const void*>, 512> unchanged{};
    static size_t Slot(const void* v, const void* p) { return ((reinterpret_cast<std::uintptr_t>(v) >> 4) * 31 + (reinterpret_cast<std::uintptr_t>(p) >> 4)) % 512; }
    Settings settings;
    // Own drawn surfaces: class maps and drawings take samplers 13 and 14 while a house is drawn.
    std::array<std::wstring, 2> surface_file;
    std::array<ComPtr<IDirect3DTexture9>, 2> surface;
    float surface_row = 0;     // 1 / height of the class picture
    bool no_surface = false, surface_bound = false;
    bool prepared = false, broken = false, ground = false, no_detail = false;  // no_detail: failed once, not again before Release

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
            if (p.program >= h.programs || (p.group != Rock && p.group != Stone && p.group != Ground)) return false;
            table[{p.vertex, p.pixel}] = {p.program, p.group};
        }
        return true;
    }

    static bool Detail(IDirect3DDevice9* device, const std::vector<char>& image, ComPtr<IDirect3DTexture9>& detail) {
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

    // One of the two pictures of the surfaces, strip by strip into the default pool: 14 and 16 MiB of video memory,
    // no lasting copy in the 32-bit address space. Release() runs before every Reset.
    static bool Picture(IDirect3DDevice9* device, const std::wstring& path, bool classes, ComPtr<IDirect3DTexture9>& out, float& row) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        const auto read = [file](void* to, size_t bytes) { DWORD got = 0; return ReadFile(file, to, static_cast<DWORD>(bytes), &got, nullptr) && got == bytes; };
        LARGE_INTEGER size{};
        UINT width = 0, height = 0, levels = 1;
        std::uint64_t total = 0;
        bool good = GetFileSizeEx(file, &size) != 0;
        if (classes) {
            ClassHeader h{};
            good = good && read(&h, sizeof h) && !std::memcmp(h.magic, "S7CLAS01", 8) && h.width == 2048 && h.height > 1024 && h.height <= 4096 && h.count && h.count < 256;
            width = h.width; height = h.height; total = sizeof h + std::uint64_t(width) * height * 2;
        } else {
            DrawnHeader h{};
            good = good && read(&h, sizeof h) && !std::memcmp(h.magic, "S7SURF01", 8) && h.width == 2048 && h.height == 1536 && h.levels && h.levels <= 8 && h.metres == 2;
            width = h.width; height = h.height; levels = h.levels; total = sizeof h;
            for (UINT n = 0; good && n < levels; ++n) total += std::uint64_t(width >> n) * (height >> n) * 4;
        }
        good = good && total == static_cast<std::uint64_t>(size.QuadPart);
        const D3DFORMAT format = classes ? D3DFMT_A8L8 : D3DFMT_A8R8G8B8;
        const UINT texel = classes ? 2 : 4, strip = 256;
        ComPtr<IDirect3DTexture9> texture;
        good = good && SUCCEEDED(device->CreateTexture(width, height, levels, 0, format, D3DPOOL_DEFAULT, &texture, nullptr));
        for (UINT n = 0; good && n < levels; ++n) {
            const UINT w = width >> n, h = height >> n;
            ComPtr<IDirect3DSurface9> to, from;
            good = SUCCEEDED(texture->GetSurfaceLevel(n, &to)) && SUCCEEDED(device->CreateOffscreenPlainSurface(w, (std::min)(strip, h), format, D3DPOOL_SYSTEMMEM, &from, nullptr));
            for (UINT y = 0; good && y < h; y += strip) {
                const UINT rows = (std::min)(strip, h - y);
                D3DLOCKED_RECT rect{};
                good = SUCCEEDED(from->LockRect(&rect, nullptr, 0));
                for (UINT k = 0; good && k < rows; ++k) good = read(static_cast<char*>(rect.pBits) + size_t(k) * rect.Pitch, size_t(w) * texel);
                if (rect.pBits) good = SUCCEEDED(from->UnlockRect()) && good;
                const RECT part{0, 0, static_cast<LONG>(w), static_cast<LONG>(rows)};
                const POINT at{0, static_cast<LONG>(y)};
                good = good && SUCCEEDED(device->UpdateSurface(from.Get(), &part, to.Get(), &at));
            }
        }
        CloseHandle(file);
        if (!good) return false;
        out = texture;
        if (classes) row = 1.f / height;
        return true;
    }

    bool SurfacesOn() const { return (settings.groups & Surfaces) && surface[0] && surface[1]; }

    // The states of samplers 13 and 14 for the ground or for the houses.
    bool Sampler(IDirect3DDevice9* device, DWORD sampler, IDirect3DBaseTexture9* texture, float bias, bool plain) {
        DWORD bits; std::memcpy(&bits, &bias, 4);
        const DWORD wrap = plain ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP, least = !plain && settings.anisotropy > 1 ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR;
        const std::pair<D3DSAMPLERSTATETYPE, DWORD> states[]{{D3DSAMP_ADDRESSU, wrap}, {D3DSAMP_ADDRESSV, wrap}, {D3DSAMP_MINFILTER, least}, {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR},
            {D3DSAMP_MIPFILTER, plain ? D3DTEXF_NONE : D3DTEXF_LINEAR}, {D3DSAMP_MAXANISOTROPY, settings.anisotropy}, {D3DSAMP_MIPMAPLODBIAS, bits}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}};
        for (const auto& s : states) if (FAILED(device->SetSamplerState(sampler, s.first, s.second))) return false;
        return SUCCEEDED(device->SetTexture(sampler, texture));
    }

    // Houses and ground take turns with samplers 13 and 14; the engine draws each kind in one run.
    bool Turn(IDirect3DDevice9* device, std::uint32_t group) {
        if (group == Ground && surface_bound) {
            for (unsigned n = 1; n < Textures; ++n) if (!detail[n] || !Sampler(device, DetailSampler + n, detail[n].Get(), settings.ground_bias, false)) return false;
            surface_bound = false;
        } else if (group == Stone && !surface_bound && SurfacesOn()) {
            if (!Sampler(device, DetailSampler + 1, surface[0].Get(), 0, true) || !Sampler(device, DetailSampler + 2, surface[1].Get(), settings.mip_bias, false)) return false;
            surface_bound = true;
        }
        return true;
    }

    // Sampler and constants no program of the game uses; set once per frame.
    bool Prepare(IDirect3DDevice9* device) {
        if (prepared) return true;
        // Without memory for a texture everything stays original: no new try with every draw.
        if (no_detail) return false;
        no_detail = true;
        for (unsigned n = 0; n < Textures; ++n) {
            if (file[n].empty() || detail[n]) continue;
            if ((image[n].empty() && !Texture(file[n], image[n])) || !Detail(device, image[n], detail[n])) { image[n] = {}; return false; }
            image[n] = {};  // up to 5.3 MB each in a 32-bit process
        }
        no_detail = false;
        if ((settings.groups & Surfaces) && !no_surface && !surface_file[0].empty() && !SurfacesOn()) {
            // Without them the houses look as they do without this part.
            for (unsigned n = 0; n < 2 && !no_surface; ++n) if (!surface[n] && !Picture(device, surface_file[n], !n, surface[n], surface_row)) { no_surface = true; ++counters.failed; }
            if (no_surface) for (auto& s : surface) s.Reset();
        }
        surface_bound = false;
        DWORD bias, softer; std::memcpy(&bias, &settings.mip_bias, 4); std::memcpy(&softer, &settings.ground_bias, 4);
        const std::pair<D3DSAMPLERSTATETYPE, DWORD> states[]{{D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP}, {D3DSAMP_MINFILTER, settings.anisotropy > 1 ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR},
            {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MIPFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MAXANISOTROPY, settings.anisotropy}, {D3DSAMP_MIPMAPLODBIAS, bias}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}};
        for (unsigned n = 0; n < Textures; ++n) {
            if (!detail[n]) continue;
            for (const auto& s : states) if (FAILED(device->SetSamplerState(DetailSampler + n, s.first, s.second))) return false;
            if (n && FAILED(device->SetSamplerState(DetailSampler + n, D3DSAMP_MIPMAPLODBIAS, softer))) return false;
            if (FAILED(device->SetTexture(DetailSampler + n, detail[n].Get()))) return false;
        }
        float values[8][4]{}; std::memcpy(values[0], settings.rock, 16); std::memcpy(values[1], settings.stone, 16);
        std::memcpy(values[2], settings.meadow, 16); std::memcpy(values[3], settings.earth, 16); std::memcpy(values[4], settings.ground, 16);
        if (settings.groups & Relief) { std::memcpy(values[5], settings.relief, 16); std::memcpy(values[6], settings.steps, 16); if (settings.groups & Few) { values[6][0] = 6; values[6][1] = 5; } }
        if (SurfacesOn()) { std::memcpy(values[7], settings.surface, 12); values[7][3] = surface_row; }
        prepared = SUCCEEDED(device->SetPixelShaderConstantF(FirstConstant, values[0], 8)) && RemasterSeason::Bind(device);
        return prepared;
    }

    Entry& Find(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        const auto known = seen.find(address);
        if (known != seen.end()) return known->second;
        if (seen.size() >= 4096) { seen.clear(); unchanged.fill({}); }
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

private:
    static bool Texture(const std::wstring& path, std::vector<char>& image) {
        TextureHeader h{};
        bool good = Load(path, 8u << 20, image) && image.size() > sizeof h;
        if (good) {
            std::memcpy(&h, image.data(), sizeof h);
            size_t total = sizeof h;
            for (std::uint32_t n = 0; n < h.levels && n < 13; ++n) total += size_t(h.size >> n) * (h.size >> n) * 4;
            good = !std::memcmp(h.magic, "S7ROCK01", 8) && h.size >= 64 && h.size <= 1024 && !(h.size & (h.size - 1)) && h.levels && (h.size >> (h.levels - 1)) == 1 && total == image.size();
        }
        return good;
    }
public:
    // grass, soil: may be missing; then the ground stays as it is.
    bool Open(const std::wstring& materials, const std::wstring& rock, const Settings& wanted, const std::wstring& grass = {}, const std::wstring& soil = {}) {
        Close();
        std::vector<char> raw;
        if (!Load(materials, 1u << 20, raw) || !Table(raw) || !Texture(rock, image[0])) { Close(); return false; }
        ground = !grass.empty() && !soil.empty() && Texture(grass, image[1]) && Texture(soil, image[2]);
        if (!ground) image[1] = image[2] = {};
        file[0] = rock; if (ground) { file[1] = grass; file[2] = soil; }
        made.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    // Own drawn surfaces of the houses: may be missing. Read when the switch bit Surfaces is first used.
    void Drawn(const std::wstring& classes, const std::wstring& drawings) { surface_file = {classes, drawings}; }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) { settings = wanted; prepared = false; saved.Reset(); current.Reset(); }
    // The pictures and the constant of the surfaces for a program of another part (remaster_units.h). false: not on.
    bool Lend(IDirect3DDevice9* device) {
        return (settings.groups & Stone) && (settings.groups & Surfaces) && Ready() && Prepare(device) && SurfacesOn() && Turn(device, Stone);
    }
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = false; saved.Reset(); current.Reset(); ++counters.frames; RemasterSeason::seen = false; }

    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!settings.groups || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        current.Reset(); saved.Reset();
        if (!entry.replacement) unchanged[Slot(vertex, pixel)] = {vertex, pixel};  // seen holds both programs
        if (!entry.replacement || !(settings.groups & entry.group) || (entry.group == Ground && !ground)) return false;
        if (shared_owner != this) { prepared = false; shared_owner = this; }
        if (!Prepare(device) || !Turn(device, entry.group) || (entry.group == Ground && !RemasterSeason::See(device)) || FAILED(device->GetPixelShader(&saved))) return false;
        current = entry.replacement;
        return Again(device);
    }
    // True: a pair already looked up that no group replaces. Integers only, no call into Direct3D.
    bool Unchanged(const void* vertex, const void* pixel) const { const auto& e = unchanged[Slot(vertex, pixel)]; return vertex && e.first == vertex && e.second == pixel; }
    // The game has bound no other program since the last Begin that returned true, nor was there a Frame, Set or
    // Release: the same replacement without a new look. Hundreds of ground layers follow each other like this.
    bool Again(IDirect3DDevice9* device) {
        if (!current || !saved || !prepared || shared_owner != this || broken || FAILED(device->SetPixelShader(current.Get()))) return false;
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
    }

    // Before the device goes away. A bound texture is taken back first.
    void Release(IDirect3DDevice9* device) {
        shared_owner = nullptr;
        for (unsigned n = 0; n < Textures; ++n) { if (device && (detail[n] || surface_bound)) device->SetTexture(DetailSampler + n, nullptr); detail[n].Reset(); }
        for (auto& s : surface) s.Reset();
        seen.clear(); unchanged.fill({}); saved.Reset(); current.Reset(); prepared = no_detail = no_surface = surface_bound = false;
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(nullptr); table.clear(); code.clear(); made.clear(); tried.clear(); for (auto& i : image) i = {}; for (auto& f : file) f.clear(); for (auto& f : surface_file) f.clear(); broken = ground = false; }
};

struct Draw {
    Materials* materials; IDirect3DDevice9* device;
    Draw(Materials* m, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p) : materials(m && m->Begin(d, v, p) ? m : nullptr), device(d) {}
    ~Draw() { if (materials) materials->End(device); }
    Draw(const Draw&) = delete;
    Draw& operator=(const Draw&) = delete;
};
}

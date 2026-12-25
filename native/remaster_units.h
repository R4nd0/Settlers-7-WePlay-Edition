// Replacement unit programs in the game process (docs/REMASTER-UNITS.md).
//
// units.bin comes from tools/remaster/units.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact pair is
// replaced, only for one draw. Every failure leaves the original program. All calls
// come from the device's thread. Its constants belong to nobody else: no shared_owner.
#pragma once
#include "remaster_material.h"

namespace RemasterUnits {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr UINT FirstConstant = 204, Constants = 4;

struct Settings {
    // Soft light, contact, rim, sheen of cloth and fur; warm and cool side, relief, metal, leather.
    float form[4] = {1, 1, 1, 1}, tone[4] = {1, 1, 1, 1};
    // Map units per pixel: full effect up to the first, reduced from the second; third: relief, metal and leather on; fourth: Surfaces().
    float size[4] = {2.5f, 7, 1, 0};
    float surface[4] = {.5f, 1, .5f, 2};  // relief, highlight, sky reflection, highlight filter
    bool enabled = false;
};
constexpr unsigned Subtle = 1, Full = 2;
// Subtle is also the cheap one: without the parts that read the colour map again.
inline Settings Look(unsigned level) {
    Settings s; s.enabled = level != 0;
    if (level == Subtle) s = {{.6f, .6f, .5f, .5f}, {.5f, 0, 0, 0}, {2.5f, 7, 0, 0}, {0, 1, .5f, 2}, true};
    return s;
}
struct Counters { std::uint64_t draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0; };

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class Units {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::uint32_t> table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DPixelShader9> saved, current;  // of the last Begin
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
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.version != 1 || !h.pairs || h.pairs > 128 || !h.programs || h.programs > 64 || h.bytes != length || data > length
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
        bool good = file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &length) && length.QuadPart > 0 && length.QuadPart <= 1 << 20;
        DWORD got = 0;
        if (good) { out.resize(static_cast<size_t>(length.QuadPart)); good = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size(); }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return good;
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

    bool Open(const std::wstring& programs, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        if (!Load(programs, raw) || !Table(raw)) { Close(); return false; }
        made.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) { settings = wanted; Frame(); }
    // Whether the surfaces of remaster_material.h are bound: things without a normal map show them too.
    void Surfaces(bool lent) { if ((settings.size[3] > 0) != lent) { settings.size[3] = lent ? 1.f : 0.f; prepared = false; current.Reset(); } }
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = false; saved.Reset(); current.Reset(); }

    // A pair seen before that is no unit. Integer work only: needs no saved floating-point state.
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
        if (!prepared) {
            float values[Constants][4]; std::memcpy(values[0], settings.form, 16); std::memcpy(values[1], settings.tone, 16); std::memcpy(values[2], settings.size, 16); std::memcpy(values[3], settings.surface, 16);
            if (FAILED(device->SetPixelShaderConstantF(FirstConstant, values[0], Constants))) return false;
            prepared = true;
        }
        if (FAILED(device->GetPixelShader(&saved)) || !saved) return false;
        current = entry.replacement;
        return Again(device);
    }
    // The game has bound no other program since the last Begin that returned true, nor was there a Frame, Set or Release.
    bool Again(IDirect3DDevice9* device) {
        if (!current || !saved || !prepared || broken || FAILED(device->SetPixelShader(current.Get()))) return false;
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
    }

    void Release() {
        Frame(); seen.clear();
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(); table.clear(); code.clear(); made.clear(); tried.clear(); broken = false; }
};
}

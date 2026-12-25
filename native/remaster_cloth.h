// Replacement programs for windows, glowing parts, cloth, building sites and ruins in the
// game process (docs/REMASTER-CLOTH.md).
//
// cloth.bin comes from tools/remaster/cloth.py on the player's PC; it names the original
// vertex/pixel pairs by SHA-256 as materials.bin does. Its second half holds the cheaper
// programs. Only an exact pair is replaced, only for one draw. Every failure leaves the
// original program. All calls come from the device's thread. Its constants belong to
// nobody else: no shared_owner.
#pragma once
#include "remaster_material.h"

namespace RemasterCloth {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr UINT FirstConstant = 188, Constants = 4;
enum Group : std::uint32_t { Glass = 1, Sheet = 2, Site = 4, All = 7, Simple = 8 };  // Simple: the cheaper programs of the groups named

struct Settings {
    std::uint32_t groups = 0;
    // Whole effect, sky and sun in the glass, light from inside, soft light on the frame.
    float glass[4] = {1, 1, 1, 1};
    // Light through cloth, folds, weave, repeats of the weave per texture.
    float cloth[4] = {1, 1, 1, 260};
    // Relief, crisp surface, embers, charcoal; glowing parts, their soft light.
    float site[4] = {.8f, .35f, 1, 1}, glow[4] = {1, 1, 0, 0};
};
struct Counters { std::uint64_t draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0; };

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class Cloth {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    struct Row { std::uint32_t program = 0, group = 0; };
    std::map<std::pair<Key, Key>, Row> table;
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
            if (p.program >= h.programs / 2 || (p.group != Glass && p.group != Sheet && p.group != Site)) return false;
            table[{p.vertex, p.pixel}] = {p.program, p.group};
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
            if (!(settings.groups & row->second.group)) return seen.emplace(address, std::move(entry)).first->second;
            const std::uint32_t n = row->second.program + (settings.groups & Simple ? static_cast<std::uint32_t>(code.size() / 2) : 0);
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
    void Set(const Settings& wanted) { if (wanted.groups != settings.groups) seen.clear(); settings = wanted; Frame(); }
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = false; saved.Reset(); current.Reset(); }

    // A pair seen before that is not replaced. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.replacement;
    }
    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!(settings.groups & All) || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        current.Reset(); saved.Reset();
        if (!entry.replacement) return false;
        if (!prepared) {
            float values[Constants][4]; std::memcpy(values[0], settings.glass, 16); std::memcpy(values[1], settings.cloth, 16); std::memcpy(values[2], settings.site, 16); std::memcpy(values[3], settings.glow, 16);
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

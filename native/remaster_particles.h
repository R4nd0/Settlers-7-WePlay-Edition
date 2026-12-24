// Replacement particle programs in the game process (docs/REMASTER-PARTICLES.md).
//
// particles.bin comes from tools/remaster/particles.py on the player's PC; it
// names the original vertex/pixel pairs by SHA-256 as materials.bin does. Only an
// exact pair is replaced, only for one draw. The programs use nothing but what
// the game has bound, so no texture, sampler or constant is set. Every failure
// leaves the original program. All calls come from the device's thread.
#pragma once
#include "remaster_material.h"

namespace RemasterParticles {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;

struct Counters { std::uint64_t draws = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0; };

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class Particles {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::uint32_t> table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DPixelShader9> saved;
    bool broken = false;

    bool Table(const std::vector<char>& raw) {
        using namespace RemasterMaterial;
        FileHeader h{};
        if (raw.size() < sizeof h) return false;
        std::memcpy(&h, raw.data(), sizeof h);
        const char* body = raw.data() + sizeof h;
        const size_t length = raw.size() - sizeof h, start = size_t(h.pairs) * sizeof(FilePair), data = start + size_t(h.programs) * sizeof(FileProgram);
        Key hash{};
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.version != 1 || !h.pairs || h.pairs > 64 || !h.programs || h.programs > 16 || h.bytes != length || data > length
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
            auto& program = made[row->second];
            if (!program) { if (SUCCEEDED(device->CreatePixelShader(code[row->second].data(), &program))) ++counters.programs; else ++counters.failed; }
            entry.replacement = program;
            ++counters.pairs;
        }
        return seen.emplace(address, std::move(entry)).first->second;
    }

public:
    Counters counters;

    bool Open(const std::vector<char>& raw) {
        Close();
        if (!Table(raw)) { Close(); return false; }
        made.resize(code.size());
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }

    // A pair seen before that is no particle. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.replacement;
    }

    // vertex, pixel: the game's shaders. device: the one that really draws.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        if (!entry.replacement || FAILED(device->GetPixelShader(&saved))) return false;
        if (FAILED(device->SetPixelShader(entry.replacement.Get()))) { saved.Reset(); return false; }
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
        saved.Reset();
    }

    void Release() {
        seen.clear(); saved.Reset();
        for (auto& shader : made) shader.Reset();
    }
    void Close() { Release(); table.clear(); code.clear(); made.clear(); broken = false; }
};
}

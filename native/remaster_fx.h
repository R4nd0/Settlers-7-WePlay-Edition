// Replacement effect programs in the game process: smoke, fire, sky, rain, lightning (docs/REMASTER-EFFECTS.md).
//
// effects.bin comes from tools/remaster/effects.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact pair is
// replaced, only for one draw. Every failure leaves the original program. All calls
// come from the device's thread. Blending, draw order and the game's state stay.
#pragma once
#include "remaster_material.h"
#include <cmath>

namespace RemasterFx {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr UINT FirstConstant = 192, Constants = 4, DrawConstant = 193;
constexpr std::uint32_t Particle = 1, Fullscreen = 2;  // groups of the file

struct Settings {
    float smoke = 1, fire = 1, sky = 1, lightning = 1, rain = 1;  // strengths, 0 = the original
    bool enabled = false, full = true;  // full: light through density and fine structure (more texture reads)
};
struct Counters { std::uint64_t draws = 0, particles = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0, sunless = 0; std::uint64_t pointed = 0; };

// Direction to the sun as the viewer sees it: right, up, toward the viewer. camera: the game's
// vertex constants c12..c15, clip = c12 * x + c13 * y + c14 * z + c15; w grows away from the viewer.
inline bool SunInView(const float (&camera)[4][4], const float (&sun)[4], float (&out)[3]) {
    const float length = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
    if (!(std::fabs(length - 1) <= .01f)) return false;
    const int parts[] = {0, 1, 3};
    for (int n = 0; n < 3; ++n) {
        const float x = camera[0][parts[n]], y = camera[1][parts[n]], z = camera[2][parts[n]], size = std::sqrt(x * x + y * y + z * z);
        if (!(size > 1e-12f && size < 1e12f)) return false;
        out[n] = (x * sun[0] + y * sun[1] + z * sun[2]) / size * (n == 2 ? -1.f : 1.f);
    }
    return true;
}

// Holds Direct3D objects: Release() before the device ends, never destroyed while Windows unloads the DLL.
class Effects {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; bool particle = false; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    std::map<std::pair<Key, Key>, std::pair<std::uint32_t, std::uint32_t>> table;  // program, group
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DPixelShader9> saved;  // of the last Begin
    float drawn[4]{};                     // c204 as it is set
    Settings settings;
    bool pointed = false;                 // the last Begin smoothed the texture of a particle
    bool prepared = false, viewed = false, broken = false;  // viewed: with the camera of a particle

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
            if (p.program >= h.programs || (p.group != Particle && p.group != Fullscreen)) return false;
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
            const std::uint32_t n = row->second.first;
            if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
            entry.replacement = made[n]; entry.particle = row->second.second == Particle;
            ++counters.pairs;
        }
        return seen.emplace(address, std::move(entry)).first->second;
    }

    // Once per frame, at its first effect: where the sun stands and how bright the scene is.
    bool Prepare(IDirect3DDevice9* device, bool particle) {
        float camera[4][4]{}, light[4][4]{};  // vertex c12..c15; pixel c5 sun, c6 its colour, c7, c8 sky
        if (FAILED(device->GetVertexShaderConstantF(12, camera[0], 4)) || FAILED(device->GetPixelShaderConstantF(5, light[0], 4))) return false;
        float values[Constants][4]{}, now[3];
        if (particle && SunInView(camera, light[0], now)) std::memcpy(sun, now, 12);
        else counters.sunless += particle;  // keeps the last one
        std::memcpy(values[0], sun, 12); values[0][3] = settings.full ? 1.f : 0.f;
        values[1][0] = values[1][1] = 1; std::memcpy(drawn, values[1], 16);
        for (int n = 0; n < 3; ++n) values[2][n] = light[3][n] + .71f * light[1][n];
        values[2][3] = settings.rain;
        const float parts[] = {settings.smoke, settings.fire, settings.sky, settings.lightning}; std::memcpy(values[3], parts, 16);
        viewed = particle;
        return prepared = SUCCEEDED(device->SetPixelShaderConstantF(FirstConstant, values[0], Constants));
    }
    // Size of one picture in the texture (the game's vertex constants c40, c41), whether the draw is added to the scene and whether times its alpha.
    bool Describe(IDirect3DDevice9* device) {
        float frame[2][4]{}; DWORD blend = 0, source = 0;
        if (FAILED(device->GetVertexShaderConstantF(40, frame[0], 2)) || FAILED(device->GetRenderState(D3DRS_DESTBLEND, &blend)) || FAILED(device->GetRenderState(D3DRS_SRCBLEND, &source))) return false;
        const bool parts = frame[1][0] > 0 && frame[0][0] > .01f && frame[0][0] <= 1 && frame[0][1] > .01f && frame[0][1] <= 1;
        const float wanted[4] = {parts ? frame[0][0] : 1, parts ? frame[0][1] : 1, blend == D3DBLEND_ONE ? 1.f : 0.f, blend == D3DBLEND_ONE && source == D3DBLEND_SRCALPHA ? 1.f : 0.f};
        if (!std::memcmp(wanted, drawn, 16)) return true;
        std::memcpy(drawn, wanted, 16);
        return SUCCEEDED(device->SetPixelShaderConstantF(DrawConstant, wanted, 1));
    }

public:
    Counters counters;
    bool covers = false;  // the draw since the last Begin is smoke, fog or fire: its alpha hides what lies behind
    float sun[3] = {-.4f, .45f, .8f};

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
    // Each Present, and after a state block or Reset changed the device behind us.
    void Frame() { prepared = viewed = false; saved.Reset(); }

    // A pair seen before that is no effect. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.replacement;
    }
    // vertex, pixel: the game's shaders. device: the one that really draws; its bound program may be another object.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!settings.enabled || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        saved.Reset();
        if (!entry.replacement || ((!prepared || (entry.particle && !viewed)) && !Prepare(device, entry.particle)) || (entry.particle && !Describe(device))) return false;
        if (FAILED(device->GetPixelShader(&saved)) || !saved || FAILED(device->SetPixelShader(entry.replacement.Get()))) return false;
        // Without a filter every texel is a square of several pixels near the camera, plainest in the flames of 32 by 64 texels.
        DWORD filter = 0;
        pointed = entry.particle && settings.full && SUCCEEDED(device->GetSamplerState(1, D3DSAMP_MAGFILTER, &filter)) && filter == D3DTEXF_POINT && SUCCEEDED(device->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR));
        ++counters.draws; counters.particles += entry.particle; counters.pointed += pointed;
        return covers = entry.particle, true;
    }
    void End(IDirect3DDevice9* device) {
        covers = false;
        if (pointed && FAILED(device->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_POINT))) broken = true;
        pointed = false;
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

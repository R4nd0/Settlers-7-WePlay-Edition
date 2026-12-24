// Replacement water programs in the game process (docs/REMASTER-WATER.md).
//
// water.bin comes from tools/remaster/water.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact
// pair is replaced, only for one draw. The first replaced draw of a frame takes
// one copy of the scene without water. Every failure leaves the original
// program. All calls come from the device's thread.
#pragma once
#include "remaster_material.h"

namespace RemasterWater {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr DWORD DetailSampler = 13, SceneSampler = 14;
constexpr UINT FirstConstant = 218, Constants = 6, ViewProjection = 12;
// Only while the additions are on: seconds, the ocean's colour and level (of the game's own constants).
constexpr UINT FirstMore = 212, MoreConstants = 3, GameSeconds = 63, GameSeaFog = 46, GameSeaLevel = 64;
// Rows of the file: the water as it was, the additions calm, the additions strong.
constexpr std::uint32_t GroupBase = 1, GroupCalm = 2, GroupStrong = 3, OceanRow = 16;  // the last a flag

// Clearness, foam, reflection, waves.
struct Settings { float look[4] = {1, 1, 1, 1}; bool enabled = false; float strong = 0; bool more = false; };
struct Counters { std::uint64_t draws = 0, copies = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0, frames = 0; };

// Holds Direct3D objects, one of them in the default pool: Lost() before each Reset,
// Release() before the device ends, never destroyed while Windows unloads the DLL.
class Water {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; bool sea = false; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    struct Row { std::uint32_t program[3] = {~0u, ~0u, ~0u}; bool sea = false; };
    std::map<std::pair<Key, Key>, Row> table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::vector<char> image;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DTexture9> detail, scene;
    ComPtr<IDirect3DPixelShader9> saved;
    D3DSURFACE_DESC size{};
    std::array<float, Constants * 4> sent{};
    std::array<float, MoreConstants * 4> more{};
    Settings settings;
    bool prepared = false, taken = false, copied = false, broken = false;

    static bool Load(const std::wstring& path, size_t limit, std::vector<char>& out) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        LARGE_INTEGER length{};
        bool good = file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &length) && length.QuadPart > 0 && length.QuadPart <= static_cast<LONGLONG>(limit);
        DWORD got = 0;
        if (good) { out.resize(static_cast<size_t>(length.QuadPart)); good = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size(); }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        return good;
    }

    bool Table(const std::vector<char>& raw) {
        using namespace RemasterMaterial;
        FileHeader h{};
        if (raw.size() < sizeof h) return false;
        std::memcpy(&h, raw.data(), sizeof h);
        const char* body = raw.data() + sizeof h;
        const size_t length = raw.size() - sizeof h, start = size_t(h.pairs) * sizeof(FilePair), data = start + size_t(h.programs) * sizeof(FileProgram);
        Key hash{};
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.version != 1 || !h.pairs || h.pairs > 128 || !h.programs || h.programs > 32 || h.bytes != length || data > length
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
            const std::uint32_t group = p.group & ~OceanRow;
            if (p.program >= h.programs || group < GroupBase || group > GroupStrong) return false;
            Row& row = table[{p.vertex, p.pixel}];
            if (row.program[group - 1] != ~0u) return false;
            row.program[group - 1] = p.program;
            row.sea = (p.group & OceanRow) != 0;
        }
        return true;
    }

    bool Detail(IDirect3DDevice9* device) {
        if (detail) return true;
        RemasterMaterial::TextureHeader h{};
        if (image.size() < sizeof h) return false;
        std::memcpy(&h, image.data(), sizeof h);
        ComPtr<IDirect3DTexture9> texture;  // managed: survives Reset, 1.3 MiB once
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

    // The scene as it is before the first water of the frame. Failure: the game's half size copy serves.
    bool Copy(IDirect3DDevice9* device) {
        ComPtr<IDirect3DSurface9> target, to;
        D3DSURFACE_DESC d{};
        if (FAILED(device->GetRenderTarget(0, &target)) || !target || FAILED(target->GetDesc(&d))) return false;
        if (!scene || size.Width != d.Width || size.Height != d.Height || size.Format != d.Format) {
            scene.Reset();
            if (FAILED(device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &scene, nullptr))) return false;
            size = d;
        }
        if (FAILED(scene->GetSurfaceLevel(0, &to)) || FAILED(device->StretchRect(target.Get(), nullptr, to.Get(), nullptr, D3DTEXF_NONE))) return false;
        ++counters.copies;
        return true;
    }

    // Samplers and constants no program of the game uses. Once per frame, the matrix as the game changes it.
    bool Prepare(IDirect3DDevice9* device, bool sea) {
        std::array<float, Constants * 4> values{};
        if (FAILED(device->GetVertexShaderConstantF(ViewProjection, values.data(), 4))) return false;
        std::memcpy(&values[16], settings.look, 16);
        if (!prepared) {
            if (!Detail(device)) return false;
            if (!taken) { taken = true; copied = Copy(device); }
            for (const DWORD slot : {DetailSampler, SceneSampler}) {
                const bool own = slot == DetailSampler;
                const std::pair<D3DSAMPLERSTATETYPE, DWORD> states[]{{D3DSAMP_ADDRESSU, own ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP}, {D3DSAMP_ADDRESSV, own ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP}, {D3DSAMP_MINFILTER, own ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR},
                    {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MIPFILTER, own ? D3DTEXF_LINEAR : D3DTEXF_NONE}, {D3DSAMP_MAXANISOTROPY, 4}, {D3DSAMP_MIPMAPLODBIAS, 0}, {D3DSAMP_SRGBTEXTURE, FALSE}, {D3DSAMP_MAXMIPLEVEL, 0}};
                for (const auto& s : states) if (FAILED(device->SetSamplerState(slot, s.first, s.second))) return false;
            }
            if (FAILED(device->SetTexture(DetailSampler, detail.Get())) || FAILED(device->SetTexture(SceneSampler, copied ? scene.Get() : nullptr))) return false;
        }
        values[20] = copied ? 1.f : 0.f;
        values[21] = settings.strong;
        if (!prepared || values != sent) {
            if (FAILED(device->SetPixelShaderConstantF(FirstConstant, values.data(), Constants))) return false;
            sent = values;
        }
        if (settings.more && (!prepared || sea && more[1] == 0)) {
            float clock[4]{};
            if (FAILED(device->GetVertexShaderConstantF(GameSeconds, clock, 1))) return false;
            more[0] = clock[0];
            if (sea && more[1] == 0) {
                if (FAILED(device->GetPixelShaderConstantF(GameSeaFog, &more[4], 1)) || FAILED(device->GetPixelShaderConstantF(GameSeaLevel, &more[8], 1))) return false;
                more[1] = 1;
            }
            if (FAILED(device->SetPixelShaderConstantF(FirstMore, more.data(), MoreConstants))) return false;
        }
        return prepared = true;
    }

    Entry& Find(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        const auto known = seen.find(address);
        if (known != seen.end()) return known->second;
        if (seen.size() >= 4096) seen.clear();
        Entry entry; entry.vertex = vertex; entry.pixel = pixel;  // the references keep the addresses unique
        Key v{}, p{};
        const auto row = RemasterMaterial::Identity(vertex, v) && RemasterMaterial::Identity(pixel, p) ? table.find({v, p}) : table.end();
        const std::uint32_t n = row == table.end() ? ~0u : row->second.program[!settings.more ? 0 : settings.strong > 0 ? 2 : 1];
        if (n == ~0u) ++counters.unknown;
        else {
            if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
            entry.replacement = made[n];
            entry.sea = row->second.sea;
            ++counters.pairs;
        }
        return seen.emplace(address, std::move(entry)).first->second;
    }

public:
    Counters counters;

    bool Open(const std::wstring& programs, const std::wstring& texture, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        RemasterMaterial::TextureHeader h{};
        bool good = Load(programs, 1u << 20, raw) && Table(raw) && Load(texture, 8u << 20, image) && image.size() > sizeof h;
        if (good) {
            std::memcpy(&h, image.data(), sizeof h);
            size_t total = sizeof h;
            for (std::uint32_t n = 0; n < h.levels && n < 13; ++n) total += size_t(h.size >> n) * (h.size >> n) * 4;
            good = !std::memcmp(h.magic, "S7ROCK01", 8) && h.size >= 64 && h.size <= 1024 && !(h.size & (h.size - 1)) && h.levels && h.levels < 13 && (h.size >> (h.levels - 1)) == 1 && total == image.size();
        }
        if (!good) { Close(); return false; }
        made.resize(code.size()); tried.assign(code.size(), false);
        Set(wanted);
        return true;
    }
    bool Ready() const { return !table.empty() && !broken; }
    void Set(const Settings& wanted) {
        if (wanted.more != settings.more || wanted.strong != settings.strong) seen.clear();  // other rows of the table
        settings = wanted; prepared = false;
    }
    // Each Present: the next water draw takes a new copy of the scene.
    void Frame() { prepared = taken = false; more[1] = 0; ++counters.frames; }
    // After a state block changed the device behind us. The copy of this frame stays: water may be drawn already.
    void Rebind() { prepared = false; }

    // A pair seen before that is not water. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.replacement;
    }

    // vertex, pixel: the game's shaders. device: the one that really draws.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        if (!settings.enabled || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        if (!entry.replacement) return false;
        if (RemasterMaterial::shared_owner != this) { prepared = false; RemasterMaterial::shared_owner = this; }
        if (!Prepare(device, entry.sea) || FAILED(device->GetPixelShader(&saved))) return false;
        if (FAILED(device->SetPixelShader(entry.replacement.Get()))) { saved.Reset(); return false; }
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
        saved.Reset();
    }

    // Before each Reset: the scene copy lives in the default pool.
    void Lost(IDirect3DDevice9* device) {
        RemasterMaterial::shared_owner = nullptr;
        if (device && scene) device->SetTexture(SceneSampler, nullptr);
        scene.Reset(); size = {}; prepared = taken = copied = false;
    }
    void Release(IDirect3DDevice9* device) {
        Lost(device);
        if (device && detail) device->SetTexture(DetailSampler, nullptr);
        seen.clear(); detail.Reset(); saved.Reset();
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(nullptr); table.clear(); code.clear(); made.clear(); tried.clear(); image.clear(); broken = false; }
};

struct Draw {
    Water* water; IDirect3DDevice9* device;
    Draw(Water* w, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p) : water(w && w->Begin(d, v, p) ? w : nullptr), device(d) {}
    ~Draw() { if (water) water->End(device); }
    Draw(const Draw&) = delete;
    Draw& operator=(const Draw&) = delete;
};
}

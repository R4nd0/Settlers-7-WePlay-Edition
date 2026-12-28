// Replacement water programs in the game process (docs/REMASTER-WATER.md).
//
// water.bin comes from tools/remaster/water.py on the player's PC; it names the
// original vertex/pixel pairs by SHA-256 as materials.bin does. Only an exact
// pair is replaced, only for one draw. The first replaced draw of a frame takes
// one copy of the scene without water. Every failure leaves the original
// program. All calls come from the device's thread.
#pragma once
#include "remaster_material.h"
#include <algorithm>

namespace RemasterWater {
using RemasterMaterial::ComPtr;
using RemasterMaterial::Key;
constexpr DWORD DetailSampler = 13, SceneSampler = 14, ShadowSampler = 15;  // the last is lent for one draw
constexpr UINT FirstConstant = 218, Constants = 6, ViewProjection = 12;
// Only while the additions are on: seconds, the ocean's colour and level (of the game's own constants).
constexpr UINT FirstMore = 180, MoreConstants = 3, GameSeconds = 63, GameSeaFog = 46, GameSeaLevel = 64, GameRain = 33;
// Rows of the file: the water as it was, the additions calm, the additions strong.
constexpr std::uint32_t GroupBase = 1, GroupCalm = 2, GroupStrong = 3, OceanRow = 16, DepthRow = 32, FallRow = 64, RainRow = 128;  // the last four are flags; a rain row is only watched, never replaced

// Where falling water lands. The river program churns the water below a fall and has to know the place:
// the lowest edge of each fall model, read once from its vertices, moved by the matrices of the draw.
// Looked for in one frame of sixteen, only among draws whose programs are known as falling water.
struct Feet {
    static constexpr UINT First = 160, Count = 8, Every = 16, World = 68, Stride = 24, Instance = 68;
    struct Point { float x = 0, y = 0, z = 0; };
    struct Mesh { ComPtr<IDirect3DVertexBuffer9> buffer; Point a, b, top; bool good = false; };
    struct Line { float ax, ay, bx, by, low, high; };
    std::array<float, Count * 8> constants{};
    unsigned count = 0;
    bool looking = false;
    std::vector<Line> found;
    std::unordered_map<IDirect3DVertexBuffer9*, Mesh> meshes;

    static float Half(std::uint16_t v) {
        const int exponent = (v >> 10) & 31, part = v & 1023;
        const float size = exponent ? std::ldexp(float(part + 1024), exponent - 25) : std::ldexp(float(part), -24);
        return v & 0x8000 ? -size : size;
    }

    // Vertices of 24 bytes, position first as four half floats. Unused room at the end is zero.
    static bool Edge(const std::vector<Point>& all, Mesh& mesh) {
        if (all.size() < 3) return false;
        float low = all[0].z, high = low;
        for (const Point& p : all) { low = (std::min)(low, p.z); high = (std::max)(high, p.z); }
        if (!(high - low >= 150)) return false;  // a flat sheet lands nowhere
        const float limit = low + .12f * (high - low);
        float n = 0, x = 0, y = 0, xx = 0, xy = 0, yy = 0, tx = 0, ty = 0;
        for (const Point& p : all) { tx += p.x; ty += p.y; if (p.z <= limit) { x += p.x; y += p.y; ++n; } }
        x /= n; y /= n;
        for (const Point& p : all) if (p.z <= limit) { xx += (p.x - x) * (p.x - x); xy += (p.x - x) * (p.y - y); yy += (p.y - y) * (p.y - y); }
        const float turn = .5f * std::atan2(2 * xy, xx - yy), dx = std::cos(turn), dy = std::sin(turn);
        float first = 0, last = 0;
        for (const Point& p : all) if (p.z <= limit) { const float t = (p.x - x) * dx + (p.y - y) * dy; first = (std::min)(first, t); last = (std::max)(last, t); }
        mesh.a = {x + dx * first, y + dy * first, low}; mesh.b = {x + dx * last, y + dy * last, low};
        mesh.top = {tx / all.size(), ty / all.size(), high};
        return true;
    }
    const Mesh& Read(IDirect3DVertexBuffer9* buffer) {
        const auto known = meshes.find(buffer);
        if (known != meshes.end()) return known->second;
        if (meshes.size() >= 64) meshes.clear();
        Mesh mesh; mesh.buffer = buffer;  // the reference keeps the address unique
        D3DVERTEXBUFFER_DESC d{};
        void* data = nullptr;
        if (SUCCEEDED(buffer->GetDesc(&d)) && d.Pool == D3DPOOL_MANAGED && d.Size >= Stride && d.Size <= 1u << 20 && SUCCEEDED(buffer->Lock(0, 0, &data, D3DLOCK_READONLY))) {
            std::vector<Point> all;
            for (UINT at = 0; at + Stride <= d.Size; at += Stride) {
                std::uint16_t v[Stride / 2];
                std::memcpy(v, static_cast<const char*>(data) + at, Stride);
                if (std::all_of(v, v + Stride / 2, [](std::uint16_t w) { return w == 0; })) continue;
                all.push_back({Half(v[0]), Half(v[1]), Half(v[2])});
            }
            buffer->Unlock();
            mesh.good = Edge(all, mesh);
        }
        return meshes.emplace(buffer, std::move(mesh)).first->second;
    }

    // One draw of falling water. Rows of m as the game keeps them: the last one is the place.
    void Add(const Mesh& mesh, const float* m) {
        const auto place = [&](const Point& p) { return Point{p.x * m[0] + p.y * m[4] + p.z * m[8] + m[12], p.x * m[1] + p.y * m[5] + p.z * m[9] + m[13], p.x * m[2] + p.y * m[6] + p.z * m[10] + m[14]}; };
        const Point a = place(mesh.a), b = place(mesh.b), top = place(mesh.top);
        const Line line{a.x, a.y, b.x, b.y, (std::min)(a.z, b.z), top.z};
        for (const float v : {line.ax, line.ay, line.bx, line.by, line.low, line.high}) if (!(std::fabs(v) < 1e7f)) return;
        if (found.size() < 512) found.push_back(line);
    }
    void Look(IDirect3DDevice9* device) {
        ComPtr<IDirect3DVertexBuffer9> shape, places;
        ComPtr<IDirect3DVertexDeclaration9> layout;
        UINT offset = 0, stride = 0, often = 1, other = 1, at = 0, step = 0;
        if (FAILED(device->GetStreamSource(0, &shape, &offset, &stride)) || !shape || offset || stride != Stride || FAILED(device->GetVertexDeclaration(&layout)) || !layout) return;
        D3DVERTEXELEMENT9 parts[MAXD3DDECLLENGTH + 1]{};
        UINT length = MAXD3DDECLLENGTH + 1;
        if (FAILED(layout->GetDeclaration(parts, &length)) || parts[0].Stream || parts[0].Offset || parts[0].Type != D3DDECLTYPE_FLOAT16_4 || parts[0].Usage != D3DDECLUSAGE_POSITION) return;
        const Mesh& mesh = Read(shape.Get());
        if (!mesh.good || FAILED(device->GetStreamSourceFreq(0, &often)) || FAILED(device->GetStreamSourceFreq(1, &other))) return;
        if (!(often & D3DSTREAMSOURCE_INDEXEDDATA)) {
            float world[16]{};
            if (SUCCEEDED(device->GetVertexShaderConstantF(World, world, 4))) Add(mesh, world);
            return;
        }
        const UINT copies = std::min<UINT>(often & 0x3fffffff, 256);
        D3DVERTEXBUFFER_DESC d{};
        void* data = nullptr;
        if (!(other & D3DSTREAMSOURCE_INSTANCEDATA) || FAILED(device->GetStreamSource(1, &places, &at, &step)) || !places || step != Instance || FAILED(places->GetDesc(&d)) || d.Pool != D3DPOOL_MANAGED
            || !copies || at > d.Size || copies * Instance > d.Size - at || FAILED(places->Lock(at, copies * Instance, &data, D3DLOCK_READONLY))) return;
        for (UINT n = 0; n < copies; ++n) { float world[16]; std::memcpy(world, static_cast<const char*>(data) + size_t(n) * Instance, sizeof world); Add(mesh, world); }
        places->Unlock();
    }

    // Falls lie in several layers behind each other: they become one line. The eight nearest count.
    void Settle(const float* eye) {
        const auto size = [](const Line& l) { return std::hypot(l.bx - l.ax, l.by - l.ay); };
        std::stable_sort(found.begin(), found.end(), [&](const Line& p, const Line& q) { return size(p) > size(q); });
        std::vector<Line> kept;
        for (const Line& l : found) {
            const float mx = (l.ax + l.bx) * .5f, my = (l.ay + l.by) * .5f;
            bool joined = false;
            for (Line& k : kept) {
                const float s = (std::max)(size(k), 1.f), dx = (k.bx - k.ax) / s, dy = (k.by - k.ay) / s, t = (mx - k.ax) * dx + (my - k.ay) * dy, away = std::fabs((my - k.ay) * dx - (mx - k.ax) * dy);
                if (t < -200 || t > s + 200 || away > 450 || l.low > k.high || l.high < k.low) continue;
                const float p = (l.ax - k.ax) * dx + (l.ay - k.ay) * dy, q = (l.bx - k.ax) * dx + (l.by - k.ay) * dy, first = (std::min)({0.f, p, q}), last = (std::max)({s, p, q}), x = k.ax, y = k.ay;
                k = {x + dx * first, y + dy * first, x + dx * last, y + dy * last, (std::min)(k.low, l.low), (std::max)(k.high, l.high)};
                joined = true;
                break;
            }
            if (!joined) kept.push_back(l);
        }
        const auto far_ = [&](const Line& l) { return std::hypot((l.ax + l.bx) * .5f - eye[0], (l.ay + l.by) * .5f - eye[1]); };
        std::stable_sort(kept.begin(), kept.end(), [&](const Line& p, const Line& q) { return far_(p) < far_(q); });
        count = static_cast<unsigned>(std::min<size_t>(kept.size(), Count));
        constants.fill(0);
        for (unsigned n = 0; n < count; ++n) { const Line& l = kept[n]; const float row[8] = {l.ax, l.ay, l.bx, l.by, l.low, l.high, 1, 0}; std::memcpy(&constants[size_t(n) * 8], row, sizeof row); }
        found.clear();
    }
    void Clear() { found.clear(); meshes.clear(); constants.fill(0); count = 0; looking = false; }
};

// Clearness, foam, reflection, waves.
struct Settings { float look[4] = {1, 1, 1, 1}; bool enabled = false; float strong = 0; bool more = false; };
struct Counters { std::uint64_t draws = 0, copies = 0; unsigned pairs = 0, unknown = 0, programs = 0, failed = 0, frames = 0, feet = 0; float rain = 0; std::uint64_t shaded = 0; };

// Holds Direct3D objects, one of them in the default pool: Lost() before each Reset,
// Release() before the device ends, never destroyed while Windows unloads the DLL.
class Water {
    struct Entry { ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel, replacement; bool sea = false, flat = false, falls = false, rain = false; };
    struct Address { size_t operator()(const std::pair<void*, void*>& p) const noexcept { return std::hash<void*>()(p.first) * 31 ^ std::hash<void*>()(p.second); } };
    struct Row { std::uint32_t program[3] = {~0u, ~0u, ~0u}; std::uint32_t flags = 0; };
    std::map<std::pair<Key, Key>, Row> table;
    std::vector<std::vector<DWORD>> code;
    std::vector<ComPtr<IDirect3DPixelShader9>> made;
    std::vector<bool> tried;
    std::vector<char> image;
    std::wstring picture;
    bool no_detail = false;
    std::unordered_map<std::pair<void*, void*>, Entry, Address> seen;
    ComPtr<IDirect3DTexture9> detail, scene;
    ComPtr<IDirect3DPixelShader9> saved;
    // The flat ocean of medium quality has no scene distance: lent for its draw, sampler 0 is put back after it.
    static constexpr D3DSAMPLERSTATETYPE lent_states[5] = {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER};
    ComPtr<IDirect3DBaseTexture9> under;
    DWORD under_states[5]{};
    bool lent = false, shaded = false;
    ComPtr<IDirect3DBaseTexture9> beside;
    DWORD beside_states[5]{};
    Feet feet;
    D3DSURFACE_DESC size{};
    std::array<float, Constants * 4> sent{};
    std::array<float, MoreConstants * 4> more{};
    float eye[4]{};
    float falling = 0;  // rain seen in this frame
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
            const std::uint32_t group = p.group & ~(OceanRow | DepthRow | FallRow | RainRow);
            if (p.program >= h.programs || group < GroupBase || group > GroupStrong) return false;
            Row& row = table[{p.vertex, p.pixel}];
            if (row.program[group - 1] != ~0u) return false;
            row.program[group - 1] = p.program;
            row.flags = p.group & (OceanRow | DepthRow | FallRow | RainRow);
        }
        return true;
    }

    // The own picture, checked. It is kept only until its texture exists: memory of a 32-bit process is short.
    bool Picture() {
        RemasterMaterial::TextureHeader h{};
        if (!Load(picture, 8u << 20, image) || image.size() <= sizeof h) return false;
        std::memcpy(&h, image.data(), sizeof h);
        size_t total = sizeof h;
        for (std::uint32_t n = 0; n < h.levels && n < 13; ++n) total += size_t(h.size >> n) * (h.size >> n) * 4;
        return !std::memcmp(h.magic, "S7ROCK01", 8) && h.size >= 64 && h.size <= 1024 && !(h.size & (h.size - 1)) && h.levels && h.levels < 13 && (h.size >> (h.levels - 1)) == 1 && total == image.size();
    }

    bool Detail(IDirect3DDevice9* device) {
        if (detail) return true;
        if (no_detail) return false;  // failed before: hundreds of draws a frame must not try again. Release() allows a new try
        no_detail = true;
        RemasterMaterial::TextureHeader h{};
        if (image.empty() && !Picture()) { std::vector<char>().swap(image); return false; }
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
        no_detail = false;
        std::vector<char>().swap(image);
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
    bool Prepare(IDirect3DDevice9* device, const Entry& entry, bool mask) {
        const bool sea = entry.sea;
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
        values[22] = mask ? 1.f : 0.f;
        if (!prepared || values != sent) {
            if (FAILED(device->SetPixelShaderConstantF(FirstConstant, values.data(), Constants))) return false;
            sent = values;
        }
        if (settings.more && (!prepared || sea && more[1] == 0)) {
            float clock[4]{};
            if (FAILED(device->GetVertexShaderConstantF(GameSeconds, clock, 1))) return false;
            more[0] = clock[0];
            more[2] = static_cast<float>(feet.count);
            if (!prepared && feet.count && FAILED(device->SetPixelShaderConstantF(Feet::First, feet.constants.data(), Feet::Count * 2))) return false;
            if (sea && more[1] == 0) {
                if (FAILED(device->GetPixelShaderConstantF(GameSeaFog, &more[4], 1)) || FAILED(entry.flat ? device->GetVertexShaderConstantF(GameSeaLevel, &more[8], 1) : device->GetPixelShaderConstantF(GameSeaLevel, &more[8], 1))) return false;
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
        else if (row->second.flags & RainRow) entry.rain = true;
        else {
            if (!tried[n]) { tried[n] = true; if (SUCCEEDED(device->CreatePixelShader(code[n].data(), &made[n]))) ++counters.programs; else ++counters.failed; }
            entry.replacement = made[n];
            entry.sea = (row->second.flags & OceanRow) != 0;
            entry.flat = (row->second.flags & DepthRow) != 0;
            entry.falls = (row->second.flags & FallRow) != 0;
            ++counters.pairs;
        }
        return seen.emplace(address, std::move(entry)).first->second;
    }

    bool Lend(IDirect3DDevice9* device, IDirect3DTexture9* distance) {
        if (FAILED(device->GetTexture(0, &under))) return false;
        for (int n = 0; n < 5; ++n) if (FAILED(device->GetSamplerState(0, lent_states[n], &under_states[n]))) { under.Reset(); return false; }
        lent = true;
        bool good = SUCCEEDED(device->SetTexture(0, distance));
        for (int n = 0; n < 5; ++n) good &= SUCCEEDED(device->SetSamplerState(0, lent_states[n], n < 2 ? D3DTADDRESS_CLAMP : n < 4 ? D3DTEXF_POINT : D3DTEXF_NONE));
        if (!good) Return(device);
        return good;
    }
    // The game's shadow of this frame: only for a draw of ours, another part keeps its own picture in that sampler.
    bool LendShadow(IDirect3DDevice9* device, IDirect3DTexture9* mask) {
        if (FAILED(device->GetTexture(ShadowSampler, &beside))) return false;
        for (int n = 0; n < 5; ++n) if (FAILED(device->GetSamplerState(ShadowSampler, lent_states[n], &beside_states[n]))) { beside.Reset(); return false; }
        shaded = true;
        bool good = SUCCEEDED(device->SetTexture(ShadowSampler, mask));
        for (int n = 0; n < 5; ++n) good &= SUCCEEDED(device->SetSamplerState(ShadowSampler, lent_states[n], n < 2 ? D3DTADDRESS_CLAMP : n < 4 ? D3DTEXF_LINEAR : D3DTEXF_NONE));
        if (good) ++counters.shaded; else ReturnShadow(device);
        return good;
    }
    void ReturnShadow(IDirect3DDevice9* device) {
        if (!shaded) return;
        shaded = false;
        bool good = SUCCEEDED(device->SetTexture(ShadowSampler, beside.Get()));
        for (int n = 0; n < 5; ++n) good &= SUCCEEDED(device->SetSamplerState(ShadowSampler, lent_states[n], beside_states[n]));
        if (!good) broken = true;
        beside.Reset();
    }
    void Return(IDirect3DDevice9* device) {
        ReturnShadow(device);
        if (!lent) return;
        lent = false;
        bool good = SUCCEEDED(device->SetTexture(0, under.Get()));
        for (int n = 0; n < 5; ++n) good &= SUCCEEDED(device->SetSamplerState(0, lent_states[n], under_states[n]));
        if (!good) broken = true;
        under.Reset();
    }

public:
    Counters counters;

    bool Open(const std::wstring& programs, const std::wstring& texture, const Settings& wanted) {
        Close();
        std::vector<char> raw;
        picture = texture;
        const bool good = Load(programs, 1u << 20, raw) && Table(raw) && Picture();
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
    void Frame() {
        prepared = taken = false; more[1] = 0; ++counters.frames;
        more[3] += (falling - more[3]) * .04f; if (more[3] < .005f && falling == 0) more[3] = 0;
        counters.rain = more[3]; falling = 0;
        if (feet.looking) { feet.looking = false; feet.Settle(eye); counters.feet = feet.count; }
        else if (settings.enabled && settings.more && counters.frames % Feet::Every == 0) feet.looking = true;
    }
    // After a state block changed the device behind us. The copy of this frame stays: water may be drawn already.
    void Rebind() { prepared = false; }

    // A pair seen before that is not water. Integer work only: needs no saved floating-point state.
    bool Foreign(IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) const noexcept {
        const auto known = seen.find({vertex, pixel});
        return known != seen.end() && !known->second.replacement && !known->second.rain;
    }

    bool covers = false;  // the draw since the last Begin is falling water: its alpha hides what lies behind
    // vertex, pixel: the game's shaders. device: the one that really draws. distance: the scene's of this frame, for the ocean of medium quality.
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel, IDirect3DTexture9* distance = nullptr, IDirect3DTexture9* mask = nullptr) {
        if (!settings.enabled || !Ready() || !vertex || !pixel) return false;
        const Entry& entry = Find(device, vertex, pixel);
        if (entry.rain) {
            // The game's threshold: 1 = no rain. Drawn after the water, so the next frame uses it.
            float limit[4]{};
            if (SUCCEEDED(device->GetPixelShaderConstantF(GameRain, limit, 1)) && limit[0] >= 0 && limit[0] < 1) falling = 1 - limit[0];
            return false;
        }
        if (!entry.replacement || entry.flat && !distance) return false;
        if (entry.falls && feet.looking) { device->GetPixelShaderConstantF(3, eye, 1); feet.Look(device); }
        if (RemasterMaterial::shared_owner != this) { prepared = false; RemasterMaterial::shared_owner = this; }
        const bool dark = mask && settings.more && !entry.falls;
        if (!Prepare(device, entry, dark) || FAILED(device->GetPixelShader(&saved))) return false;
        if (entry.flat && !Lend(device, distance)) { saved.Reset(); return false; }
        if (dark && !LendShadow(device, mask)) { Return(device); saved.Reset(); return false; }
        if (FAILED(device->SetPixelShader(entry.replacement.Get()))) { Return(device); saved.Reset(); return false; }
        ++counters.draws; covers = entry.falls;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        covers = false;
        if (FAILED(device->SetPixelShader(saved.Get()))) broken = true;  // never replace again
        Return(device);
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
        no_detail = false;
        seen.clear(); detail.Reset(); saved.Reset(); under.Reset(); feet.Clear(); counters.feet = 0; more[3] = falling = counters.rain = 0;
        for (auto& shader : made) shader.Reset();
        tried.assign(code.size(), false);
    }
    void Close() { Release(nullptr); table.clear(); code.clear(); made.clear(); tried.clear(); image.clear(); broken = false; }
};

struct Draw {
    Water* water; IDirect3DDevice9* device;
    Draw(Water* w, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p, IDirect3DTexture9* distance = nullptr) : water(w && w->Begin(d, v, p, distance) ? w : nullptr), device(d) {}
    ~Draw() { if (water) water->End(device); }
    Draw(const Draw&) = delete;
    Draw& operator=(const Draw&) = delete;
};
}

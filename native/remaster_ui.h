// Fills the sides of the game's full-screen pictures on screens wider than 16:9 (docs/REMASTER-UI.md).
//
// These pictures have a fixed width. The tech board's wall continues with its own mirrored
// edge, the maps and paintings lie on a blurred, dark copy of themselves. Both are drawn with
// the interface program the game has bound; the picture's own draw is never changed. A picture
// counts only with its texture's content, its slot and its place on the screen; anything
// else leaves the frame as it is. All calls come from the device's thread.
#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <d3d9.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <vector>

namespace RemasterUi {
using Microsoft::WRL::ComPtr;

// The game's interface vertex: place in pixels minus one, texture place, slot and program
// number, rotation centre in tenths of a pixel with sine and cosine, colour.
struct Vertex { float x, y; std::int16_t u, v, slot, program, cx, cy, sine, cosine; std::uint8_t blue, green, red, alpha; };
static_assert(sizeof(Vertex) == 28);
constexpr std::int16_t One = 32767;
constexpr UINT Corners = 6;

// The textures (2048x1024 DXT1) by the content of their first level, and how their sides are filled.
enum class Picture : DWORD { None, Board, WorldMap, TradeMap, Town, Splash, Campaign };
// One place the game gives such a picture, in parts of the screen's height; centre in parts of its width.
// `under`: other things of the same frame are drawn before it, so its sides are, too.
struct Spot { Picture picture; float wide, tall, centre, top, travel; bool under; };
constexpr Spot Spots[] = {
    {Picture::Board, 2, 1, .5f, 0, 0, true},                       // tech board
    {Picture::Board, 2.1f, 1.05f, .5f, -.05f, 0, true},            // credits
    {Picture::WorldMap, 1.6444f, 1, .5f, 0, 0, false},             // loading a map or a save
    {Picture::WorldMap, 2.5f, 1.52f, .5f, 0, .52f, true},          // trade board; the player drags it up and down
    {Picture::TradeMap, 1.7067f, 1, .5f, 0, 0, true},              // trade board, small template
    {Picture::Town, 2, 1, .5f, 0, 0, false},                       // loading without a map's name
    {Picture::Splash, 2, 1, .562f, 0, 0, false},                   // loading the main menu, right of the middle
    {Picture::Campaign, 2, 1, .5f, 0, 0, false}};                  // loading a campaign map
struct Quad { float left = 0, right = 0, top = 0, bottom = 0; std::uint8_t blue = 0, green = 0, red = 0, alpha = 0; bool under = false; };

// By 2 % at least: 1366x768 is a 16:9 screen.
inline bool Wide(UINT wide, UINT tall) { return tall && std::uint64_t(wide) * 900 > std::uint64_t(tall) * 1632; }

// Two triangles that show one whole texture of this slot as a plain, unrotated image.
inline bool Whole(const Vertex* v, int slot) {
    float left = v[0].x, right = left, top = v[0].y, bottom = top;
    for (UINT n = 0; n < Corners; ++n) {
        const auto& c = v[n];
        if (c.slot != slot || c.program || c.sine || c.cosine != One || (c.u && c.u != One) || (c.v && c.v != One)) return false;
        left = (std::min)(left, c.x); right = (std::max)(right, c.x); top = (std::min)(top, c.y); bottom = (std::max)(bottom, c.y);
    }
    if (!(right > left) || !(bottom > top)) return false;
    unsigned seen = 0;
    for (UINT n = 0; n < Corners; ++n) {
        const auto& c = v[n];
        if (c.x != (c.u ? right : left) || c.y != (c.v ? bottom : top)) return false;
        seen |= 1u << ((c.u ? 1 : 0) + (c.v ? 2 : 0));
    }
    return seen == 15;
}

// The picture at one of its places, with an open side.
inline bool Place(const Vertex* v, Picture picture, UINT wide, UINT tall, Quad& out) {
    if (picture == Picture::None || !Wide(wide, tall)) return false;
    float left = v[0].x, right = left, top = v[0].y, bottom = top;
    for (UINT n = 1; n < Corners; ++n) { left = (std::min)(left, v[n].x); right = (std::max)(right, v[n].x); top = (std::min)(top, v[n].y); bottom = (std::max)(bottom, v[n].y); }
    const float w = static_cast<float>(wide), h = static_cast<float>(tall);
    for (const Spot& s : Spots) {
        if (s.picture != picture || std::fabs(right - left - s.wide * h) > 3 || std::fabs(bottom - top - s.tall * h) > 3
            || std::fabs(left + right + 2 - 2 * s.centre * w) > 3) continue;
        if (top + 1 > s.top * h + 1 || top + 1 < (s.top - s.travel) * h - 1) return false;
        if (left < 2 && right > w - 3) return false;
        out = {left, right, top, bottom, v[0].blue, v[0].green, v[0].red, v[0].alpha, s.under};
        return true;
    }
    return false;
}

constexpr UINT Columns = 12, Sides = Columns * Corners * 2;
inline float Ease(float a, float b, float x) { const float t = (std::min)(1.f, (std::max)(0.f, (x - a) / (b - a))); return t * t * (3 - 2 * t); }

// Both sides, in columns so that the colour can follow a curve. `picture` must be a placed one.
inline void Fill(const Quad& quad, Picture picture, UINT wide, UINT tall, std::array<Vertex, Sides>& out) {
    const float w = static_cast<float>(wide), h = static_cast<float>(tall), span = quad.right - quad.left, rise = quad.bottom - quad.top;
    // The copy covers the width of the screen and is cut above and below.
    const float cut = (std::min)(1.f, h * span / rise / w) * .5f;
    size_t at = 0;
    for (int side = 0; side < 2; ++side) {
        // A side that is not open gets no area.
        const float edge = side ? (std::min)(quad.right, w - 1) : (std::max)(quad.left, -1.f), end = side ? w - 1 : -1.f;
        const auto make = [&](float x, bool bottom) {
            const float away = std::fabs(x - edge) / h;
            float u, v = bottom ? 1.f : 0.f, light;
            if (picture == Picture::Board) {
                v = (std::min)(1.f, (std::max)(0.f, ((bottom ? h - 1 : -1.f) - quad.top) / rise));
                u = std::fabs(x - edge) / span; u = u - 2 * std::floor(u / 2); if (u > 1) u = 2 - u;
                if (side) u = 1 - u;
                light = 1 - .62f * Ease(0, .32f, away);
            } else {
                u = (x + 1) / w; v = .5f + (bottom ? cut : -cut);
                light = .16f + .39f * Ease(0, .16f, away);  // darkest at the picture: it stays the edge
            }
            const auto shade = [&](std::uint8_t c) { return static_cast<std::uint8_t>(c * light + .5f); };
            Vertex o{x, bottom ? h - 1 : -1.f, static_cast<std::int16_t>(u * One + .5f), static_cast<std::int16_t>(v * One + .5f), 0, 0, 0, 0, 0, One, shade(quad.blue), shade(quad.green), shade(quad.red), quad.alpha};
            return o;
        };
        for (UINT n = 0; n < Columns; ++n) {
            float a = edge + (end - edge) * n / Columns, b = n + 1 == Columns ? end : edge + (end - edge) * (n + 1) / Columns;
            if (!side) std::swap(a, b);
            const Vertex corner[4]{make(a, false), make(a, true), make(b, false), make(b, true)};
            for (const int k : {0, 1, 2, 2, 1, 3}) out[at++] = corner[k];
        }
    }
}

// Content of a texture's first level, by rows without the padding.
struct Content { std::uint64_t value = 14695981039346656037ull;
    void Row(const void* data, size_t bytes) { auto* p = static_cast<const char*>(data); for (size_t n = 0; n + 8 <= bytes; n += 8) { std::uint64_t w; std::memcpy(&w, p + n, 8); value = (value ^ w) * 1099511628211ull; value ^= value >> 29; } }
};
constexpr UINT TextureWidth = 2048, TextureHeight = 1024;
constexpr struct { std::uint64_t value; Picture picture; } Contents[] = {
    {0xb77c8873e261f51aull, Picture::Board}, {0xad3562dc9fcd6eb7ull, Picture::WorldMap}, {0xe4425c375b465258ull, Picture::TradeMap},
    {0x41aa4848cc87ca3eull, Picture::Town}, {0x05c2a76ac33ad7cbull, Picture::Splash},
    {0xff8c98e2ec2e6de2ull, Picture::Campaign}, {0xb6a926ce5a17bb09ull, Picture::Campaign}, {0xba91f0b3937b7d2bull, Picture::Campaign},
    {0x2cac590cb86be04full, Picture::Campaign}, {0x0e0f28487d470cabull, Picture::Campaign}, {0x6cb24afaf6649a9bull, Picture::Campaign},
    {0xd82b9999bf8f949eull, Picture::Campaign}, {0xac8245695208c19bull, Picture::Campaign}, {0xff879f7bd7604007ull, Picture::Campaign},
    {0xfba7466318a03aa2ull, Picture::Campaign}, {0x1f555c2148d529a7ull, Picture::Campaign}, {0xcbf0a3dd12be1f28ull, Picture::Campaign}};
inline Picture Named(std::uint64_t value) { for (const auto& c : Contents) if (c.value == value) return c.picture; return Picture::None; }

constexpr UINT CopyWidth = 128, CopyHeight = 64;
// The blurred copy: one mean colour for each 16x16 pixels from every second block, then a wide blur.
inline std::vector<std::uint32_t> Blur(const std::uint8_t* bits, size_t pitch) {
    std::vector<std::array<float, 3>> cell(size_t(CopyWidth) * CopyHeight), row(cell.size());
    for (UINT y = 0; y < CopyHeight; ++y) for (UINT x = 0; x < CopyWidth; ++x) {
        std::array<float, 3> sum{};
        for (UINT j = 0; j < 4; j += 2) for (UINT i = 0; i < 4; i += 2) {
            std::uint16_t ends[2]; std::memcpy(ends, bits + (y * 4 + j) * pitch + size_t(x * 4 + i) * 8, 4);
            for (const auto e : ends) { sum[0] += (e & 31) / 31.f; sum[1] += (e >> 5 & 63) / 63.f; sum[2] += (e >> 11) / 31.f; }
        }
        for (int c = 0; c < 3; ++c) cell[size_t(y) * CopyWidth + x][c] = sum[c] / 8;
    }
    constexpr int Reach = 8;
    std::array<float, Reach * 2 + 1> weight{};
    float total = 0;
    for (int n = -Reach; n <= Reach; ++n) total += weight[n + Reach] = std::exp(-n * n / 18.f);
    const auto pass = [&](const std::vector<std::array<float, 3>>& from, std::vector<std::array<float, 3>>& to, int dx, int dy) {
        for (int y = 0; y < int(CopyHeight); ++y) for (int x = 0; x < int(CopyWidth); ++x) {
            std::array<float, 3> sum{};
            for (int n = -Reach; n <= Reach; ++n) {
                const auto& f = from[size_t((std::min)(int(CopyHeight) - 1, (std::max)(0, y + n * dy))) * CopyWidth + (std::min)(int(CopyWidth) - 1, (std::max)(0, x + n * dx))];
                for (int c = 0; c < 3; ++c) sum[c] += f[c] * weight[n + Reach] / total;
            }
            to[size_t(y) * CopyWidth + x] = sum;
        }
    };
    pass(cell, row, 1, 0); pass(row, cell, 0, 1);
    std::vector<std::uint32_t> out(cell.size());
    for (size_t n = 0; n < out.size(); ++n) { std::uint32_t p = 0xff000000u; for (int c = 0; c < 3; ++c) p |= std::uint32_t(cell[n][c] * 255 + .5f) << (c * 8); out[n] = p; }
    return out;
}

// The game's one interface vertex program, as shipped and with the rotation correction of
// ui_rotation_engine.h. Both read the vertex above.
constexpr struct { UINT bytes; unsigned char hash[32]; } Programs[] = {
    {484, {0x0f,0xaf,0xd8,0x56,0x4b,0x81,0x2e,0xf5,0xd8,0x60,0x93,0x29,0x05,0x2d,0xf4,0xbe,0x74,0x1f,0x01,0x5c,0x3c,0x3b,0x51,0xb0,0x94,0x64,0x20,0xe0,0xfe,0x68,0x80,0xf3}},
    {672, {0xff,0xa1,0x68,0x4d,0xd3,0x1f,0x91,0xe2,0xc3,0x71,0xf0,0x26,0x31,0x09,0xd3,0x2b,0xba,0xad,0x5e,0x05,0x55,0x96,0x00,0xc6,0xec,0xa2,0x76,0xa2,0xef,0x1e,0x73,0x04}}};

struct Counters { std::uint64_t boards = 0, loadings = 0; unsigned textures = 0, declined = 0, failed = 0; };

// Holds Direct3D objects: Release() before each Reset and before the device ends, never
// destroyed while Windows unloads the DLL.
class Sidefill {
    ComPtr<IDirect3DTexture9> board, copy, copied;  // copied: the picture the copy was made of
    Quad board_quad;
    Picture board_picture = Picture::None;
    std::uint64_t board_frame = 0, opened = 0, cleared = 0, cleared_at = 0;
    std::array<UINT, 7> hint{};
    ComPtr<IDirect3DVertexShader9> program;
    std::unordered_set<void*> other;  // looked at and not wanted; forgotten often, addresses return

    static const GUID& Tag() { static const GUID id{0x5d1c7b52, 0x3f0e, 0x4c0a, {0x9b, 0x61, 0x2a, 0x7e, 0x14, 0xd0, 0x8c, 0x35}}; return id; }

    Picture Known(IDirect3DBaseTexture9* base) {
        if (!base || other.count(base)) return Picture::None;
        DWORD kind = 0, size = sizeof kind;
        if (SUCCEEDED(base->GetPrivateData(Tag(), &kind, &size)) && size == sizeof kind) return static_cast<Picture>(kind);
        Picture found = Picture::None;
        D3DSURFACE_DESC d{};
        ComPtr<IDirect3DTexture9> texture;
        if (base->GetType() == D3DRTYPE_TEXTURE && SUCCEEDED(base->QueryInterface(IID_PPV_ARGS(&texture))) && SUCCEEDED(texture->GetLevelDesc(0, &d))
            && d.Width == TextureWidth && d.Height == TextureHeight && d.Format == D3DFMT_DXT1) {
            D3DLOCKED_RECT r{};
            if (SUCCEEDED(texture->LockRect(0, &r, nullptr, D3DLOCK_READONLY))) {
                Content content;
                for (UINT y = 0; y < TextureHeight / 4; ++y) content.Row(static_cast<char*>(r.pBits) + ptrdiff_t(y) * r.Pitch, TextureWidth * 2);
                found = Named(content.value);
                texture->UnlockRect(0);
                if (found != Picture::None) { kind = static_cast<DWORD>(found); if (FAILED(base->SetPrivateData(Tag(), &kind, sizeof kind, 0))) found = Picture::None; else ++counters.textures; }
            }
        }
        if (found == Picture::None) other.insert(base);
        return found;
    }

    // The picture's quad in the batch the game is about to draw. It stays at one place there: ask that first.
    bool Find(IDirect3DDevice9* device, Picture picture, int slot, Vertex (&out)[Corners]) {
        ComPtr<IDirect3DVertexBuffer9> buffer;
        UINT offset = 0, stride = 0;
        D3DVERTEXBUFFER_DESC d{};
        if (FAILED(device->GetStreamSource(0, &buffer, &offset, &stride)) || !buffer || stride != sizeof(Vertex) || FAILED(buffer->GetDesc(&d)) || d.Size <= offset) return false;
        constexpr UINT Bytes = sizeof(Vertex) * Corners, Limit = 32;
        const UINT quads = (std::min)((d.Size - offset) / Bytes, Limit);
        UINT& at = hint[static_cast<size_t>(picture)];
        const auto look = [&](UINT first, UINT count) {
            void* data = nullptr;
            if (!count || (FAILED(buffer->Lock(offset + first * Bytes, count * Bytes, &data, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE)))) return false;
            bool good = false;
            for (UINT n = 0; n < count && !good; ++n) { std::memcpy(out, static_cast<char*>(data) + n * Bytes, Bytes); if (Whole(out, slot)) { good = true; at = first + n; } }
            buffer->Unlock();
            return good;
        };
        if (at < quads && look(at, 1)) return true;
        for (UINT n = 0; n < quads; n += 8) if (look(n, (std::min)(8u, quads - n))) return true;
        return false;
    }

    bool Copy(IDirect3DDevice9* device, IDirect3DTexture9* from) {
        if (copy && copied.Get() == from) return true;
        D3DLOCKED_RECT r{};
        if (FAILED(from->LockRect(0, &r, nullptr, D3DLOCK_READONLY))) return false;
        const auto pixels = Blur(static_cast<const std::uint8_t*>(r.pBits), r.Pitch);
        from->UnlockRect(0);
        ComPtr<IDirect3DTexture9> made;
        if (FAILED(device->CreateTexture(CopyWidth, CopyHeight, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &made, nullptr)) || FAILED(made->LockRect(0, &r, nullptr, 0))) return false;
        for (UINT y = 0; y < CopyHeight; ++y) std::memcpy(static_cast<char*>(r.pBits) + ptrdiff_t(y) * r.Pitch, &pixels[size_t(y) * CopyWidth], CopyWidth * 4);
        if (FAILED(made->UnlockRect(0))) return false;
        copy = made; copied = from;
        return true;
    }

    // The sides of one placed picture: the wall with its own texture, everything else with the copy.
    bool Sided(IDirect3DDevice9* device, IDirect3DTexture9* texture, const Quad& quad, Picture picture, const D3DVIEWPORT9& view) {
        if (picture != Picture::Board && !Copy(device, texture)) return false;
        return Paint(device, picture == Picture::Board ? texture : copy.Get(), quad, picture, view.Width, view.Height);
    }

    // With the game's program and state; everything touched is put back for the game's own draw.
    bool Paint(IDirect3DDevice9* device, IDirect3DTexture9* texture, const Quad& quad, Picture picture, UINT wide, UINT tall) {
        std::array<Vertex, Sides> vertices;
        Fill(quad, picture, wide, tall, vertices);
        ComPtr<IDirect3DVertexBuffer9> buffer;
        ComPtr<IDirect3DBaseTexture9> before;
        UINT offset = 0, stride = 0;
        constexpr std::pair<D3DSAMPLERSTATETYPE, DWORD> wanted[]{{D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP}, {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MINFILTER, D3DTEXF_LINEAR}};
        DWORD old[4]{}, scissor = 0;
        if (FAILED(device->GetStreamSource(0, &buffer, &offset, &stride)) || FAILED(device->GetTexture(0, &before)) || FAILED(device->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissor))) return false;
        for (int n = 0; n < 4; ++n) if (FAILED(device->GetSamplerState(0, wanted[n].first, &old[n]))) return false;
        bool good = SUCCEEDED(device->SetTexture(0, texture)) && (!scissor || SUCCEEDED(device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE)));
        for (int n = 0; n < 4; ++n) if (old[n] != wanted[n].second) good = SUCCEEDED(device->SetSamplerState(0, wanted[n].first, wanted[n].second)) && good;
        good = good && SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, Sides / 3, vertices.data(), sizeof(Vertex)));
        for (int n = 0; n < 4; ++n) if (old[n] != wanted[n].second) device->SetSamplerState(0, wanted[n].first, old[n]);
        if (scissor) device->SetRenderState(D3DRS_SCISSORTESTENABLE, scissor);
        device->SetTexture(0, before.Get());
        device->SetStreamSource(0, buffer.Get(), offset, stride);
        return good;
    }

public:
    Counters counters;

    // Is this the game's interface program? The answer for another one is kept until `other` is cleared.
    bool Interface(IDirect3DVertexShader9* shader) {
        if (!shader) return false;
        if (shader == program.Get()) return true;
        if (other.count(shader)) return false;
        UINT bytes = 0;
        std::array<unsigned char, 672> code{};
        unsigned char digest[32]{};
        for (const auto& known : Programs)
            if (SUCCEEDED(shader->GetFunction(nullptr, &bytes)) && bytes == known.bytes && SUCCEEDED(shader->GetFunction(code.data(), &bytes))
                && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, code.data(), bytes, digest, sizeof digest) >= 0 && !std::memcmp(digest, known.hash, sizeof digest)) { program = shader; return true; }
        other.insert(shader);
        return false;
    }

    // Before each interface draw of the game. The sides of a board lie under the whole interface, so that
    // the minimap stays visible: they are drawn at the first draw of a frame if the last one had the board.
    void Before(IDirect3DDevice9* device, std::uint64_t frame) {
        D3DVIEWPORT9 view{};
        const bool first = opened != frame;
        if (first) {
            opened = frame;
            // By time as well: 64 frames of a loading screen can last for seconds, and its picture may lie at a known address.
            const std::uint64_t now = GetTickCount64();
            if (frame >= cleared + 64 || frame < cleared || now >= cleared_at + 500) { cleared = frame; cleared_at = now; other.clear(); }
            if (board && board_frame != frame && board_frame + 1 != frame) board.Reset();
            if (board && board_frame + 1 == frame && SUCCEEDED(device->GetViewport(&view)) && !view.X && !view.Y && Wide(view.Width, view.Height)) {
                if (Sided(device, board.Get(), board_quad, board_picture, view)) ++counters.boards; else ++counters.failed;
            }
        }
        for (int slot = 0; slot < 4; ++slot) {
            ComPtr<IDirect3DBaseTexture9> base;
            if (FAILED(device->GetTexture(slot, &base))) return;
            const auto picture = Known(base.Get());
            if (picture == Picture::None) continue;
            Vertex corner[Corners];
            Quad quad;
            if (FAILED(device->GetViewport(&view)) || view.X || view.Y || !Wide(view.Width, view.Height)) return;
            if (!Find(device, picture, slot, corner) || !Place(corner, picture, view.Width, view.Height, quad)) { ++counters.declined; continue; }
            ComPtr<IDirect3DTexture9> texture;
            if (FAILED(base.As(&texture))) continue;
            if (quad.under) { board = texture; board_quad = quad; board_picture = picture; board_frame = frame; }
            else if (Sided(device, texture.Get(), quad, picture, view)) ++counters.loadings;
            else ++counters.failed;
        }
    }
    void Release() { board.Reset(); copy.Reset(); copied.Reset(); program.Reset(); other.clear(); board_frame = 0; }
};
}

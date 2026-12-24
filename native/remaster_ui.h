// Fills the sides of two full-screen pictures on screens wider than 16:9 (docs/REMASTER-UI.md).
//
// The tech board and the loading map have a fixed width. The board continues with its own
// mirrored edge, the loading map with a blurred copy of itself. Both are drawn with the
// interface program the game has bound; the picture's own draw is never changed. A picture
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

enum class Picture : DWORD { None, Board, Loading };
// Width by tall as the game draws them; the textures themselves are 2:1.
constexpr float BoardShape = 2.f, LoadingShape = 1.6444f;
struct Quad { float left = 0, right = 0; std::uint8_t blue = 0, green = 0, red = 0, alpha = 0; };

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

// The picture at the place the game gives it: full tall, centred, of its own shape, sides open.
inline bool Place(const Vertex* v, Picture picture, UINT wide, UINT tall, Quad& out) {
    if (picture == Picture::None || !Wide(wide, tall)) return false;
    float left = v[0].x, right = left, top = v[0].y, bottom = top;
    for (UINT n = 1; n < Corners; ++n) { left = (std::min)(left, v[n].x); right = (std::max)(right, v[n].x); top = (std::min)(top, v[n].y); bottom = (std::max)(bottom, v[n].y); }
    const float w = static_cast<float>(wide), h = static_cast<float>(tall), shape = picture == Picture::Board ? BoardShape : LoadingShape;
    if (std::fabs(top + 1) > 1 || std::fabs(bottom + 1 - h) > 1 || std::fabs(left + right + 2 - w) > 3 || std::fabs(right - left - shape * h) > 3) return false;
    if (left < 2 || right > w - 3) return false;
    out = {left, right, v[0].blue, v[0].green, v[0].red, v[0].alpha};
    return true;
}

constexpr UINT Columns = 12, Sides = Columns * Corners * 2;
inline float Ease(float a, float b, float x) { const float t = (std::min)(1.f, (std::max)(0.f, (x - a) / (b - a))); return t * t * (3 - 2 * t); }

// Both sides, in columns so that the colour can follow a curve. `picture` must be a placed one.
inline void Fill(const Quad& quad, Picture picture, UINT wide, UINT tall, std::array<Vertex, Sides>& out) {
    const float w = static_cast<float>(wide), h = static_cast<float>(tall), span = quad.right - quad.left;
    // The copy covers the width of the screen and is cut above and below.
    const float cut = (std::min)(1.f, h * LoadingShape / w) * .5f;
    size_t at = 0;
    for (int side = 0; side < 2; ++side) {
        const float edge = side ? quad.right : quad.left, end = side ? w - 1 : -1.f;
        const auto make = [&](float x, bool bottom) {
            const float away = std::fabs(x - edge) / h;
            float u, v = bottom ? 1.f : 0.f, light;
            if (picture == Picture::Board) {
                u = std::fabs(x - edge) / span; u = u - 2 * std::floor(u / 2); if (u > 1) u = 2 - u;
                if (side) u = 1 - u;
                light = 1 - .62f * Ease(0, .32f, away);
            } else {
                u = (x + 1) / w; v = .5f + (bottom ? cut : -cut);
                light = .16f + .39f * Ease(0, .16f, away);  // darkest at the frame: it stays the edge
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
constexpr std::uint64_t BoardContent = 0xb77c8873e261f51aull, LoadingContent = 0xad3562dc9fcd6eb7ull;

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
    ComPtr<IDirect3DTexture9> board, copy;
    Quad board_quad;
    std::uint64_t board_frame = 0, opened = 0, cleared = 0;
    std::array<UINT, 3> hint{};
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
                found = content.value == BoardContent ? Picture::Board : content.value == LoadingContent ? Picture::Loading : Picture::None;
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
        if (copy) return true;
        D3DLOCKED_RECT r{};
        if (FAILED(from->LockRect(0, &r, nullptr, D3DLOCK_READONLY))) return false;
        const auto pixels = Blur(static_cast<const std::uint8_t*>(r.pBits), r.Pitch);
        from->UnlockRect(0);
        ComPtr<IDirect3DTexture9> made;
        if (FAILED(device->CreateTexture(CopyWidth, CopyHeight, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &made, nullptr)) || FAILED(made->LockRect(0, &r, nullptr, 0))) return false;
        for (UINT y = 0; y < CopyHeight; ++y) std::memcpy(static_cast<char*>(r.pBits) + ptrdiff_t(y) * r.Pitch, &pixels[size_t(y) * CopyWidth], CopyWidth * 4);
        if (FAILED(made->UnlockRect(0))) return false;
        copy = made;
        return true;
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

    // Before each interface draw of the game. The wall lies under the whole interface, so that the
    // minimap stays visible: it is drawn at the first draw of a frame if the last one had the board.
    void Before(IDirect3DDevice9* device, std::uint64_t frame) {
        D3DVIEWPORT9 view{};
        const bool first = opened != frame;
        if (first) {
            opened = frame;
            if (frame >= cleared + 64 || frame < cleared) { cleared = frame; other.clear(); }
            if (board && board_frame != frame && board_frame + 1 != frame) board.Reset();
            if (board && board_frame + 1 == frame && SUCCEEDED(device->GetViewport(&view)) && !view.X && !view.Y && Wide(view.Width, view.Height)) {
                if (Paint(device, board.Get(), board_quad, Picture::Board, view.Width, view.Height)) ++counters.boards; else ++counters.failed;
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
            if (picture == Picture::Board) { board = texture; board_quad = quad; board_frame = frame; }
            else if (Copy(device, texture.Get()) && Paint(device, copy.Get(), quad, picture, view.Width, view.Height)) ++counters.loadings;
            else ++counters.failed;
        }
    }
    void Release() { board.Reset(); copy.Reset(); program.Reset(); other.clear(); board_frame = 0; }
};
}

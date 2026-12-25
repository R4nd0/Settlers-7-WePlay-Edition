// Shadow map cascades that flow into each other (docs/REMASTER-FRAME-CONTRACT.md, "Shadow cascades").
//
// The game fills one shadow map per cascade and lays the result over the picture before it
// fills the next: a pixel belongs to the first cascade whose unit box holds it (stencil value =
// number of the cascade), and the border is a hard cut that moves with the camera. Here the draw
// of every further cascade also goes over the part of the cascade before it that lies near the
// faces of that box, with a share that grows to 1 at the face. The program is the
// game's own with a few instructions behind it that write this share as alpha; nothing is stored.
// The end of the shadow range fades over a wider distance.
#pragma once
#include <d3d9.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace RemasterShadow {
constexpr UINT Rows = 200, Look = 203, EyeRow = 81, Fade = 47, Frustum = 72;
constexpr DWORD Float = 0xa0000000, Temp = 0x80000000, Input = 0x90000000, Sampler = 0xa0000800, Out = 0x80000800;
constexpr DWORD X = 0x10000, Y = 0x20000, Z = 0x40000, W = 0x80000, XYZ = 0x70000, XYZW = 0xf0000, Saturate = 0x100000;
constexpr DWORD Same = 0xe40000, XX = 0, YY = 0x550000, ZZ = 0xaa0000, WW = 0xff0000, Minus = 0x1000000;

enum class Kind { Other, Cascade, Range };  // Range: only the end of the range is its business

// The pixel program of a cascade with the share in alpha; empty if this is none we know.
inline std::vector<DWORD> Patch(const std::vector<DWORD>& code, Kind& kind) {
    kind = Kind::Other;
    const auto name = [&](const char* text) {
        const auto* first = reinterpret_cast<const char*>(code.data());
        return std::search(first, first + code.size() * 4, text, text + std::strlen(text) + 1) != first + code.size() * 4;
    };
    if (code.size() < 8 || code.size() > 16384 || code.front() != 0xffff0300 || !name("g_FadeoutTransform") || !name("g_ShadowMap") || !name("g_DepthMap")) return {};
    DWORD temps = 0;
    bool place = false, ray = false, depth = false, eye = false, fade = false, clean = true;
    size_t at = 1;
    while (at < code.size() && code[at] != 0xffff) {
        const DWORD op = code[at] & 0xffff, size = op == 0xfffe ? code[at] >> 16 & 0x7fff : code[at] >> 24 & 15;
        if (at + size >= code.size()) return {};
        if (op == 31 && size == 2) {
            place |= code[at + 1] == 0x80000005 && (code[at + 2] & 0x700018ff) == 0x10000000;
            ray |= code[at + 1] == 0x80010005 && (code[at + 2] & 0x700018ff) == 0x10000001 && (code[at + 2] & XYZ) == XYZ;
            depth |= code[at + 1] == 0x90000000 && (code[at + 2] & 0x700018ff) == 0x20000800;
        } else if (op != 0xfffe && op != 81 && op != 48 && op != 47) {
            for (DWORD n = 1; n <= size; ++n) {
                const DWORD token = code[at + n], type = (token >> 28 & 7) | (token >> 8 & 0x18), index = token & 0x7ff;
                if (type == 0) temps = (std::max)(temps, index + 1);
                if (type == 2) { clean &= index < Rows && !(token & 0x2000); eye |= index == EyeRow; fade |= index == Fade; }
            }
        }
        at += size + 1;
    }
    if (at + 1 != code.size() || !fade || !depth || !place) return {};
    kind = Kind::Range;
    if (!eye || !ray || !clean || temps > 28) return {};
    kind = Kind::Cascade;
    std::vector<DWORD> out(code.begin(), code.end() - 1);
    const DWORD a = Temp | temps, b = a + 1, c = a + 2, d = a + 3, look = Float | Look;
    const auto put = [&](DWORD op, std::initializer_list<DWORD> words) { out.push_back(op | DWORD(words.size()) << 24); out.insert(out.end(), words); };
    enum : DWORD { Mov = 1, Add = 2, Mad = 4, Mul = 5, Dp4 = 9, Min = 10, Tex = 66, Cmp = 88 };
    put(Tex, {a | XYZW, Input | Same, Sampler | Same});
    put(Mad, {b | XYZ, a | XX, Input | 1 | Same, Float | EyeRow | Same});       // place in the box of this cascade
    put(Mov, {b | W, look | XX});
    put(Dp4, {c | X, b | Same, Float | Rows | Same});                           // and in the one before
    put(Dp4, {c | Y, b | Same, Float | (Rows + 1) | Same});
    put(Dp4, {c | Z, b | Same, Float | (Rows + 2) | Same});
    for (const auto& [from, to] : {std::pair<DWORD, DWORD>{c, d}, std::pair<DWORD, DWORD>{b, c}}) {  // to.x = distance to the nearest face, inside positive
        put(Add, {to | XYZ, look | XX, from | Same | Minus});
        put(Min, {to | XYZ, to | Same, from | Same});
        put(Min, {to | X, to | XX, to | YY});
        put(Min, {to | X, to | XX, to | ZZ});
    }
    put(Mul, {d | Y | Saturate, d | XX, look | WW});
    put(Mul, {c | X | Saturate, c | XX, look | WW});
    for (const DWORD r : {d | 0u, c | 0u}) {                                      // smoothstep of d.y and of c.x
        const DWORD part = r == d ? YY : XX, mask = r == d ? Y : X;
        put(Mad, {r | Z, r | part, look | YY, look | ZZ});
        put(Mul, {r | W, r | part, r | part});
        put(Mul, {r | mask, r | WW, r | ZZ});
    }
    put(Add, {d | Y, look | XX, d | YY | Minus});
    put(Mul, {d | Y, d | YY, c | XX});
    put(Cmp, {Out | W, d | XX, d | YY, look | XX});                             // outside the box before: all of it
    out.push_back(0xffff);
    return out;
}

using Rays = std::array<float, 16>;  // place in the light box = depth * ray + eye; one ray per corner of the picture

// Turns places of one box into places of another: three rows for dp4 with (place, 1).
inline bool Between(const Rays& from, const float* from_eye, const Rays& to, const float* to_eye, float (&rows)[12]) {
    double m[3][3], inverse[3][3];
    for (int r = 0; r < 3; ++r) for (int k = 0; k < 3; ++k) m[r][k] = from[k * 4 + r];
    const auto minor = [&](int r, int k) { const int r1 = (r + 1) % 3, r2 = (r + 2) % 3, k1 = (k + 1) % 3, k2 = (k + 2) % 3; return m[r1][k1] * m[r2][k2] - m[r1][k2] * m[r2][k1]; };
    const double whole = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
    double size = 1;
    for (int k = 0; k < 3; ++k) size *= std::sqrt(m[0][k] * m[0][k] + m[1][k] * m[1][k] + m[2][k] * m[2][k]);
    if (!(size > 0) || !(std::fabs(whole) > size * 1e-7)) return false;
    for (int r = 0; r < 3; ++r) for (int k = 0; k < 3; ++k) inverse[k][r] = minor(r, k) / whole;
    for (int r = 0; r < 3; ++r) {
        double offset = to_eye[r];
        for (int k = 0; k < 3; ++k) {
            double value = 0;
            for (int n = 0; n < 3; ++n) value += to[n * 4 + r] * inverse[n][k];
            rows[r * 4 + k] = float(value);
            offset -= value * from_eye[k];
        }
        rows[r * 4 + 3] = float(offset);
    }
    return std::all_of(rows, rows + 12, [](float v) { return std::isfinite(v); });
}

// The game's fade is saturate(depth * x + y): 1 up to a start, 0 at the end. Same end, earlier start.
inline bool Wider(float (&fade)[4], float share) {
    if (!(fade[0] < 0) || !std::isfinite(fade[0]) || !std::isfinite(fade[1])) return false;
    const float end = -fade[1] / fade[0], start = (1 - fade[1]) / fade[0], wanted = end * share;
    if (!(end > 0) || !(start < end) || !(wanted < start)) return false;
    fade[0] = -1 / (end - wanted); fade[1] = end / (end - wanted);
    return true;
}

struct Settings { float band = .22f, fade_start = .55f; };  // share of a box that is blended at each face; where the fade starts
struct Counters { std::uint64_t draws = 0, blended = 0, ranges = 0, lone = 0; unsigned programs = 0, failed = 0; };

class Cascades {
    struct Program { Microsoft::WRL::ComPtr<IDirect3DPixelShader9> original, blend; Kind kind = Kind::Other; };
    struct Box { std::uint64_t frame = 0; DWORD number = 0; Rays rays{}; float eye[4]{}; };
    static constexpr D3DRENDERSTATETYPE Changed[] = {D3DRS_STENCILREF, D3DRS_STENCILFUNC, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_SEPARATEALPHABLENDENABLE,
                                                     D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA};
    std::map<IDirect3DPixelShader9*, Program> programs_;  // the reference keeps the address unique
    Box before_{};
    DWORD states_[std::size(Changed)]{};
    float fade_[4]{}, rows_[16]{};
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> bound_;  // as the device gives it: the game's object can be another one
    bool blending_ = false;

    Program& Known(IDirect3DDevice9* device, IDirect3DPixelShader9* pixel) {
        const auto found = programs_.find(pixel);
        if (found != programs_.end()) return found->second;
        Program p;
        UINT bytes = 0;
        if (SUCCEEDED(pixel->GetFunction(nullptr, &bytes)) && bytes >= 32 && !(bytes % 4) && bytes <= 65536) {
            std::vector<DWORD> code(bytes / 4);
            if (SUCCEEDED(pixel->GetFunction(code.data(), &bytes))) {
                const auto patched = Patch(code, p.kind);
                if (p.kind == Kind::Cascade) { if (SUCCEEDED(device->CreatePixelShader(patched.data(), &p.blend))) ++counters.programs; else { ++counters.failed; p.kind = Kind::Range; } }
            }
        }
        p.original = pixel;
        return programs_.emplace(pixel, std::move(p)).first->second;
    }
public:
    Counters counters;
    Settings settings;

    // A program this module has seen and that is none of the two kinds.
    bool Foreign(IDirect3DPixelShader9* pixel) const { const auto found = programs_.find(pixel); return found != programs_.end() && found->second.kind == Kind::Other; }

    // Before a draw of the game with this pixel program. true: End must follow the draw.
    bool Begin(IDirect3DDevice9* device, IDirect3DPixelShader9* pixel, std::uint64_t frame) {
        const Program& program = Known(device, pixel);
        if (program.kind == Kind::Other || FAILED(device->GetPixelShaderConstantF(Fade, fade_, 1))) return false;
        float wide[4]; std::copy(fade_, fade_ + 4, wide);
        if (!Wider(wide, settings.fade_start)) return false;
        blending_ = false;
        if (FAILED(device->GetPixelShader(&bound_)) || !bound_ || FAILED(device->SetPixelShaderConstantF(Fade, wide, 1))) return false;
        ++counters.draws;
        if (program.kind == Kind::Range) { ++counters.ranges; return true; }
        DWORD test = 0, function = 0, blend = 0;
        Box now; now.frame = frame;
        if (FAILED(device->GetRenderState(D3DRS_STENCILENABLE, &test)) || !test || FAILED(device->GetRenderState(D3DRS_STENCILFUNC, &function)) || function != D3DCMP_EQUAL
            || FAILED(device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend)) || blend || FAILED(device->GetRenderState(D3DRS_STENCILREF, &now.number))
            || FAILED(device->GetVertexShaderConstantF(Frustum, now.rays.data(), 4)) || FAILED(device->GetPixelShaderConstantF(EyeRow, now.eye, 1))) { ++counters.lone; return true; }
        const Box last = before_;
        before_ = now;
        float rows[16]{};
        if (last.frame != frame || now.number < 2 || last.number + 1 != now.number || !Between(now.rays, now.eye, last.rays, last.eye, reinterpret_cast<float(&)[12]>(rows))) { ++counters.lone; return true; }
        rows[12] = 1; rows[13] = -2; rows[14] = 3; rows[15] = 1 / settings.band;
        for (size_t n = 0; n < std::size(Changed); ++n) if (FAILED(device->GetRenderState(Changed[n], &states_[n]))) return true;
        if (FAILED(device->GetPixelShaderConstantF(Rows, rows_, 4))) return true;
        blending_ = true;
        // This cascade and the one before it; later ones are not marked yet.
        const DWORD wanted[] = {now.number - 1, D3DCMP_LESSEQUAL, TRUE, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA, D3DBLENDOP_ADD, TRUE, D3DBLEND_ONE, D3DBLEND_ONE, D3DBLENDOP_MAX};
        bool good = SUCCEEDED(device->SetPixelShaderConstantF(Rows, rows, 4)) && SUCCEEDED(device->SetPixelShader(program.blend.Get()));
        for (size_t n = 0; n < std::size(Changed); ++n) good = SUCCEEDED(device->SetRenderState(Changed[n], wanted[n])) && good;
        if (!good) { ++counters.failed; Restore(device); return true; }
        ++counters.blended;
        return true;
    }
    void Restore(IDirect3DDevice9* device) {
        if (!blending_) return;
        blending_ = false;
        device->SetPixelShader(bound_.Get());
        device->SetPixelShaderConstantF(Rows, rows_, 4);
        for (size_t n = 0; n < std::size(Changed); ++n) device->SetRenderState(Changed[n], states_[n]);
    }
    void End(IDirect3DDevice9* device) {
        Restore(device);
        device->SetPixelShaderConstantF(Fade, fade_, 1);
        bound_.Reset();
    }
    void Release() { bound_.Reset(); programs_.clear(); before_ = {}; }
};
}

// Shadow map cascades that look alike where they meet (docs/REMASTER-FRAME-CONTRACT.md, "Shadow cascades").
//
// The game fills one shadow map per cascade and lays the result over the picture before it
// fills the next: a pixel belongs to the first cascade whose unit box holds it (stencil value =
// number of the cascade). Each further box is three times as wide and its shadow edges two to three
// times as soft, so the border shows as a line that moves with the camera. Both results cannot be mixed there:
// a map leaves out what an earlier one has drawn. Instead the edges of a cascade grow
// softer towards the faces of its box, up to the softness of the next one: the game's own program with
// its step between two samples scaled by the place in the box; nothing is stored.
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
constexpr UINT Look = 203, EyeRow = 81, Fade = 47, Radius = 33, Step = 57, Frustum = 72;
constexpr DWORD Float = 0xa0000000, Temp = 0x80000000, Input = 0x90000000, Sampler = 0xa0000800;
constexpr DWORD X = 0x10000, Y = 0x20000, Z = 0x40000, W = 0x80000, XYZ = 0x70000, XYZW = 0xf0000, Saturate = 0x100000;
constexpr DWORD Same = 0xe40000, XX = 0, YY = 0x550000, ZZ = 0xaa0000, WW = 0xff0000, Minus = 0x1000000;

enum class Kind { Other, Cascade, Range };  // Range: only the end of the range is its business

// The pixel program of a cascade with the scaled step; empty if this is none we know.
inline std::vector<DWORD> Patch(const std::vector<DWORD>& code, Kind& kind) {
    kind = Kind::Other;
    const auto name = [&](const char* text) {
        const auto* first = reinterpret_cast<const char*>(code.data());
        return std::search(first, first + code.size() * 4, text, text + std::strlen(text) + 1) != first + code.size() * 4;
    };
    if (code.size() < 8 || code.size() > 16384 || code.front() != 0xffff0300 || !name("g_FadeoutTransform") || !name("g_ShadowMap") || !name("g_DepthMap")) return {};
    DWORD temps = 0;
    bool place = false, ray = false, depth = false, eye = false, fade = false, clean = true;
    size_t at = 1, start = 1;
    std::vector<size_t> steps;  // where the step between two samples is read
    while (at < code.size() && code[at] != 0xffff) {
        const DWORD op = code[at] & 0xffff, size = op == 0xfffe ? code[at] >> 16 & 0x7fff : code[at] >> 24 & 15;
        if (at + size >= code.size()) return {};
        const bool setup = op == 31 || op == 81 || op == 48 || op == 47;
        if (op == 31 && size == 2) {
            place |= code[at + 1] == 0x80000005 && (code[at + 2] & 0x700018ff) == 0x10000000;
            ray |= code[at + 1] == 0x80010005 && (code[at + 2] & 0x700018ff) == 0x10000001 && (code[at + 2] & XYZ) == XYZ;
            depth |= code[at + 1] == 0x90000000 && (code[at + 2] & 0x700018ff) == 0x20000800;
        } else if (op != 0xfffe && !setup) {
            for (DWORD n = 1; n <= size; ++n) {
                const DWORD token = code[at + n], type = (token >> 28 & 7) | (token >> 8 & 0x18), index = token & 0x7ff;
                if (type == 0) temps = (std::max)(temps, index + 1);
                if (type == 2) { clean &= index < Look && !(token & 0x2000); eye |= index == EyeRow; fade |= index == Fade; if (index == Step) steps.push_back(at + n); }
            }
        }
        at += size + 1;
        if (setup) start = at;
    }
    if (at + 1 != code.size() || !fade || !depth || !place) return {};
    kind = Kind::Range;
    if (!eye || !ray || !clean || steps.empty() || temps > 29) return {};
    kind = Kind::Cascade;
    const DWORD a = Temp | temps, b = a + 1, step = a + 2, look = Float | Look;
    std::vector<DWORD> front;
    const auto put = [&](DWORD op, std::initializer_list<DWORD> words) { front.push_back(op | DWORD(words.size()) << 24); front.insert(front.end(), words); };
    enum : DWORD { Mov = 1, Add = 2, Mad = 4, Mul = 5, Min = 10, Tex = 66 };
    put(Tex, {a | XYZW, Input | Same, Sampler | Same});
    put(Mad, {b | XYZ, a | XX, Input | 1 | Same, Float | EyeRow | Same});  // place in the box
    put(Add, {a | XYZ, look | XX, b | Same | Minus});
    put(Min, {b | XYZ, a | Same, b | Same});
    put(Min, {b | X, b | XX, b | YY});                                     // distance to the nearest side face
    put(Mul, {b | X | Saturate, b | XX, look | YY});
    put(Mad, {b | Y, b | XX, look | ZZ, look | WW});                       // smoothstep
    put(Mul, {b | X, b | XX, b | XX});
    put(Mul, {b | X, b | XX, b | YY});
    put(Mov, {a | X, Float | (Look + 1) | XX});
    put(Mad, {b | X, b | XX, Float | (Look + 1) | YY, a | XX});            // the ratio at the face, 1 inside
    put(Mul, {step | XYZW, b | XX, Float | Step | Same});
    std::vector<DWORD> out = code;
    for (const size_t n : steps) out[n] = (out[n] & ~0x70001fffu) | step;
    out.insert(out.begin() + start, front.begin(), front.end());
    return out;
}

// The game's fade is saturate(depth * x + y): 1 up to a start, 0 at the end. Same end, earlier start.
inline bool Wider(float (&fade)[4], float share) {
    if (!(fade[0] < 0) || !std::isfinite(fade[0]) || !std::isfinite(fade[1])) return false;
    const float end = -fade[1] / fade[0], start = (1 - fade[1]) / fade[0], wanted = end * share;
    if (!(end > 0) || !(start < end) || !(wanted < start)) return false;
    fade[0] = -1 / (end - wanted); fade[1] = end / (end - wanted);
    return true;
}

struct Settings { float band = .3f, fade_start = .55f, most = 4; };  // width of the soft rim as a share of the box; where the fade starts; largest ratio
struct Counters { std::uint64_t draws = 0, softened = 0, ranges = 0, lone = 0; unsigned programs = 0, failed = 0; float ratio = 0; };

class Cascades {
    struct Program { Microsoft::WRL::ComPtr<IDirect3DPixelShader9> original, soft; Kind kind = Kind::Other; };
    struct Box { std::uint64_t frame = 0; float softness = 0; };
    std::map<IDirect3DPixelShader9*, Program> programs_;   // the reference keeps the address unique
    std::array<Box, 8> boxes_{};                           // softness of the edges in the world, by number
    float fade_[4]{}, look_[8]{};
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> bound_;  // as the device gives it: the game's object can be another one
    bool soft_ = false;

    Program& Known(IDirect3DDevice9* device, IDirect3DPixelShader9* pixel) {
        const auto found = programs_.find(pixel);
        if (found != programs_.end()) return found->second;
        Program p;
        UINT bytes = 0;
        if (SUCCEEDED(pixel->GetFunction(nullptr, &bytes)) && bytes >= 32 && !(bytes % 4) && bytes <= 65536) {
            std::vector<DWORD> code(bytes / 4);
            if (SUCCEEDED(pixel->GetFunction(code.data(), &bytes))) {
                const auto patched = Patch(code, p.kind);
                if (p.kind == Kind::Cascade) { if (SUCCEEDED(device->CreatePixelShader(patched.data(), &p.soft))) ++counters.programs; else { ++counters.failed; p.kind = Kind::Range; } }
            }
        }
        p.original = pixel;
        return programs_.emplace(pixel, std::move(p)).first->second;
    }
    // Radius of the samples in the world, up to a factor all cascades share: the light and the camera are the same.
    static float Softness(IDirect3DDevice9* device) {
        float rays[16]{}, radius[4]{}, step[4]{}, size = 0;
        if (FAILED(device->GetVertexShaderConstantF(Frustum, rays, 4)) || FAILED(device->GetPixelShaderConstantF(Radius, radius, 1)) || FAILED(device->GetPixelShaderConstantF(Step, step, 1))) return 0;
        for (int k = 0; k < 4; ++k) size += rays[k * 4] * rays[k * 4];
        const float value = radius[0] * step[0] / std::sqrt(size);
        return size > 0 && std::isfinite(value) && value > 0 ? value : 0;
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
        soft_ = false;
        if (FAILED(device->GetPixelShader(&bound_)) || !bound_ || FAILED(device->SetPixelShaderConstantF(Fade, wide, 1))) { bound_.Reset(); return false; }
        ++counters.draws;
        if (program.kind == Kind::Range) { ++counters.ranges; return true; }
        DWORD test = 0, number = 0;
        const float softness = Softness(device);
        if (!softness || FAILED(device->GetRenderState(D3DRS_STENCILENABLE, &test)) || !test || FAILED(device->GetRenderState(D3DRS_STENCILREF, &number)) || number + 1 >= boxes_.size()) { ++counters.lone; return true; }
        boxes_[number] = {frame, softness};
        // The next cascade comes later in this frame; it was as soft in the last one.
        const Box& next = boxes_[number + 1];
        if (!next.softness || next.frame + 2 < frame || next.softness <= softness * 1.02f) { ++counters.lone; return true; }
        const float ratio = (std::min)(next.softness / softness, settings.most), look[8]{1, 1 / settings.band, -2, 3, ratio, 1 - ratio, 0, 0};
        if (FAILED(device->GetPixelShaderConstantF(Look, look_, 2)) || FAILED(device->SetPixelShaderConstantF(Look, look, 2))) { ++counters.failed; return true; }
        soft_ = true;
        if (FAILED(device->SetPixelShader(program.soft.Get()))) { ++counters.failed; return true; }
        ++counters.softened; counters.ratio = ratio;
        return true;
    }
    void End(IDirect3DDevice9* device) {
        if (soft_) { device->SetPixelShader(bound_.Get()); device->SetPixelShaderConstantF(Look, look_, 2); }
        soft_ = false;
        device->SetPixelShaderConstantF(Fade, fade_, 1);
        bound_.Reset();
    }
    void Release() { bound_.Reset(); programs_.clear(); boxes_ = {}; }
};
}

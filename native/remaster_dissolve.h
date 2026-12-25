// Objects that change their version are drawn as two halves with complementary pixels
// (docs/REMASTER-LOD.md, section 2). The adapter says which pixels a draw keeps: lo <= threshold < hi.
// Every ps_3_0 program can be given the test: two registers it does not use, one declaration, four instructions.
#pragma once
#include <d3d9.h>
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>
#include <wrl/client.h>

// The block the adapter finds through WePlayLodDissolveState.
struct WePlayLodDissolve {
    DWORD size = sizeof(WePlayLodDissolve), version = 1;
    volatile DWORD ready = 0;             // host: 1 while pixels can be left out
    volatile DWORD draw = 0;              // adapter: lo | hi << 8 of the draws that follow, 0 = whole object
    volatile DWORD fading = 0, dropped = 0, native_ready = 0;
    volatile DWORD reserved[9]{};
};
static_assert(sizeof(WePlayLodDissolve) == 64, "LOD dissolve ABI");

namespace RemasterDissolve {
// threshold = (5x + 24y + shift) mod 64: 0 to 63, each once in every window of 8 x 8 pixels wherever it
// lies, and of the patterns of this kind the one with the least coarse structure at any coverage.
constexpr unsigned StepX = 5, StepY = 24;
inline unsigned Threshold(unsigned x, unsigned y, unsigned shift = 0) { return (x * StepX + y * StepY + shift) % 64; }

// The pattern of a frame in a cycle of so many. The step is the one whose first multiples stay furthest from
// where they began, so few frames in a row come close to every share too.
inline unsigned Shift(std::uint64_t frame, unsigned phases) {
    if (phases < 2) return 0;
    static unsigned known = 0, step = 1;
    if (known != phases) {
        unsigned most = 0; known = phases; step = 1;
        for (unsigned s = 1; s < phases; ++s) {
            unsigned a = s, c = phases, least = ~0u;
            while (c) { const unsigned rest = a % c; a = c; c = rest; }
            for (unsigned k = 1; k < 9 && k < phases; ++k) { const unsigned place = k * s % phases; least = (std::min)(least, (std::min)(place, phases - place) * k); }
            if (a == 1 && least > most) { most = least; step = s; }
        }
    }
    return unsigned(frame % phases) * step % phases * 64 / phases;
}

// Nothing else uses this pair: game programs end at c111, replaced ones begin at c160. It is written, never put back.
constexpr UINT OwnConstant = 156;

struct Patched { std::vector<DWORD> code; UINT constant = 0; };  // constant and the one after it hold the test

// The program with the test in front; code stays empty if it cannot carry it.
inline Patched Patch(const std::vector<DWORD>& code) {
    Patched out;
    if (code.size() < 2 || code.size() > 16384 || code.front() != 0xffff0300) return out;
    bool temp[32]{}, constant[224]{}, place = false;
    size_t at = 1, start = 1;
    while (at < code.size() && code[at] != 0xffff) {
        const DWORD op = code[at] & 0xffff, size = op == 0xfffe ? code[at] >> 16 & 0x7fff : code[at] >> 24 & 15;
        if (at + size >= code.size()) return out;
        const bool setup = op == 0xfffe || op == 31 || op == 81 || op == 48 || op == 47;
        if (op == 31 || op == 81) {
            const DWORD token = code[at + (op == 31 ? 2 : 1)], type = (token >> 28 & 7) | (token >> 8 & 0x18), index = token & 0x7ff;
            if (op == 31 && type == 17 && index == 0) place = true;
            if (op == 81) { if (index >= 224) return out; constant[index] = true; }
        } else if (!setup) {
            for (DWORD n = 1; n <= size; ++n) {
                const DWORD token = code[at + n], type = (token >> 28 & 7) | (token >> 8 & 0x18), index = token & 0x7ff;
                if (!(token & 0x80000000)) return out;
                if (type == 0) { if (index >= 32) return out; temp[index] = true; }
                if (type == 2) { if (index >= 224 || token & 0x2000) return out; constant[index] = true; }  // an indexed read could reach any of them
            }
        }
        at += size + 1;
        if (setup && op != 0xfffe) start = at;
    }
    if (at + 1 != code.size()) return out;
    int r = 31, c = constant[OwnConstant] || constant[OwnConstant + 1] ? 222 : int(OwnConstant);
    while (r >= 0 && temp[r]) --r;
    while (c >= 0 && (constant[c] || constant[c + 1])) --c;
    if (r < 0 || c < 0) return out;
    // Declarations may only stand among each other, so the test follows the last of them.
    out.code.assign(code.begin(), code.begin() + start);
    if (!place) out.code.insert(out.code.end(), {0x0200001f, 0x80000000, 0x90031000});                                     // dcl vPos.xy
    else for (size_t n = 1; n < start;) {                                                                                    // it is there: it must give both parts
        const DWORD op = out.code[n] & 0xffff, size = op == 0xfffe ? out.code[n] >> 16 & 0x7fff : out.code[n] >> 24 & 15;
        if (op == 31 && (out.code[n + 2] & 0x70001fff) == 0x10001000) out.code[n + 2] |= 0x30000;
        n += size + 1;
    }
    const DWORD t = 0x80000000u | DWORD(r), first = 0xa0000000u | DWORD(c), second = first + 1;
    out.code.insert(out.code.end(), {0x0400005a, t | 0x10000, 0x90e41000, first | 0xe40000, first | 0xaa0000,             // dp2add t.x, vPos, c.xyyy, c.z
                                     0x02000013, t | 0x10000, t,                                                            // frc t.x, t.x
                                     0x04000004, t | 0xf0000, t, second | 0x440000, second | 0xee0000,                      // mad t, t.x, c1.xyxy, c1.zwzw
                                     0x01000041, t | 0xf0000});                                                             // texkill t
    out.code.insert(out.code.end(), code.begin() + start, code.end());
    out.constant = UINT(c);
    return out;
}
inline void Test(unsigned lo, unsigned hi, unsigned shift, float (&values)[8]) {
    const float v[] = {StepX / 64.f, StepY / 64.f, (float(shift % 64) + .5f) / 64, 0, 64, -64, -float(lo), float(hi)};
    std::copy(v, v + 8, values);
}

struct Counters { std::uint64_t draws = 0, equal = 0, empty = 0, whole = 0; unsigned programs = 0, failed = 0; };  // whole: could not be thinned

class Dissolve {
    struct Program { Microsoft::WRL::ComPtr<IDirect3DPixelShader9> original, thinned; UINT constant = 0; };
    std::map<IDirect3DPixelShader9*, Program> programs_;  // the reference keeps the address unique; nullptr: no pixel program
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> bound_;
    float saved_[8]{};
    UINT constant_ = 0;

    Program& Known(IDirect3DDevice9* device, IDirect3DPixelShader9* pixel) {
        const auto found = programs_.find(pixel);
        if (found != programs_.end()) return found->second;
        Program p; p.original = pixel;
        std::vector<DWORD> code{0xffff0300, 0x05000051, 0xa00f0000, 0, 0, 0, 0, 0x02000001, 0x800f0800, 0xa0e40000, 0xffff};  // black, for draws that write depth only
        UINT bytes = 0;
        bool good = true;
        if (pixel) {
            good = SUCCEEDED(pixel->GetFunction(nullptr, &bytes)) && bytes >= 8 && !(bytes % 4) && bytes <= 65536;
            if (good) { code.resize(bytes / 4); good = SUCCEEDED(pixel->GetFunction(code.data(), &bytes)); }
        }
        if (good) {
            const auto patched = Patch(code);
            good = !patched.code.empty() && SUCCEEDED(device->CreatePixelShader(patched.code.data(), &p.thinned));
            p.constant = patched.constant;
        }
        good ? ++counters.programs : ++counters.failed;
        return programs_.emplace(pixel, std::move(p)).first->second;
    }
public:
    Counters counters;

    // Behind a depth pass only what it left is drawn: nothing to do. Not asked for the depth pass and the shadow maps themselves.
    bool Equal(IDirect3DDevice9* device) {
        DWORD test = 0, function = 0;
        if (FAILED(device->GetRenderState(D3DRS_ZFUNC, &function)) || function != D3DCMP_EQUAL || FAILED(device->GetRenderState(D3DRS_ZENABLE, &test)) || !test) return false;
        ++counters.equal;
        return true;
    }
    // draw is not 0. true: the thinned program is bound; End or Drop must follow the draw, Change may come in between.
    bool Begin(IDirect3DDevice9* device, DWORD draw, unsigned shift) {
        if ((draw & 255) == 0 && (draw >> 8 & 255) >= 64) return false;
        bound_.Reset();
        if (FAILED(device->GetPixelShader(&bound_))) { ++counters.whole; return false; }
        const auto& program = Known(device, bound_.Get());
        constant_ = program.constant;
        const bool shared = constant_ != OwnConstant;
        if (!program.thinned || (shared && FAILED(device->GetPixelShaderConstantF(constant_, saved_, 2))) || !Change(device, draw, shift)) { ++counters.whole; bound_.Reset(); return false; }
        if (FAILED(device->SetPixelShader(program.thinned.Get()))) { if (shared) device->SetPixelShaderConstantF(constant_, saved_, 2); ++counters.whole; --counters.draws; bound_.Reset(); return false; }
        return true;
    }
    // Another range or pattern for the program that is bound.
    bool Change(IDirect3DDevice9* device, DWORD draw, unsigned shift) {
        const unsigned lo = draw & 255, hi = (std::min)(draw >> 8 & 255, 64ul);
        float values[8]; Test(lo, hi, shift, values);
        if (FAILED(device->SetPixelShaderConstantF(constant_, values, 2))) return false;
        if (lo >= hi) ++counters.empty;
        ++counters.draws;
        return true;
    }
    void End(IDirect3DDevice9* device) { device->SetPixelShader(bound_.Get()); Drop(device); }
    // Another program has taken its place already.
    void Drop(IDirect3DDevice9* device) {
        if (constant_ != OwnConstant) device->SetPixelShaderConstantF(constant_, saved_, 2);
        bound_.Reset();
    }
    void Release() { bound_.Reset(); programs_.clear(); }
};
}

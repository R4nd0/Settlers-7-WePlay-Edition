// Verifies WePlayDxbc::Sign against shaders signed by the Microsoft HLSL
// compiler and, when a path is given, against dxbcSigner.dll (local test only;
// the DLL is never shipped).
//
//   on12_dxbc_checksum_fixture.exe [path\to\dxbcSigner.dll]
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <string>
#include <vector>
#include "on12_dxbc_checksum.h"

namespace {
int failures = 0;
void Check(bool condition, const char* what, int index) {
    if (!condition) { std::printf("FAIL %s %d\n", what, index); ++failures; }
}

std::vector<unsigned char> Compile(const std::string& source, const char* target) {
    ID3DBlob *code = nullptr, *errors = nullptr;
    const HRESULT hr = D3DCompile(source.data(), source.size(), "fixture", nullptr, nullptr, "main", target, 0, 0, &code, &errors);
    if (errors) errors->Release();
    if (FAILED(hr) || !code) return {};
    const auto* bytes = static_cast<const unsigned char*>(code->GetBufferPointer());
    std::vector<unsigned char> result(bytes, bytes + code->GetBufferSize());
    code->Release();
    return result;
}
}

int main(int argc, char** argv) {
    using SignDxbc = HRESULT(APIENTRY*)(BYTE*, UINT32);
    SignDxbc reference = nullptr;
    if (argc == 2) {
        const HMODULE signer = LoadLibraryA(argv[1]);
        reference = signer ? reinterpret_cast<SignDxbc>(GetProcAddress(signer, "SignDxbc")) : nullptr;
        if (!reference) { std::printf("FAIL reference signer\n"); return 2; }
    }
    // Shaders of growing size cover both final-block layouts (rest < 56 and >= 56).
    std::vector<std::vector<unsigned char>> shaders;
    const char* targets[] = {"vs_4_0", "ps_4_0", "vs_5_0", "ps_5_0", "cs_5_0"};
    for (int terms = 1; terms <= 40; ++terms) {
        std::string body = "float4 v = c;";
        for (int t = 0; t < terms; ++t) body += " v = v * " + std::to_string(t + 2) + ".5 + sin(v.yzwx * " + std::to_string(t + 1) + ");";
        for (const char* target : targets) {
            std::string source;
            if (target[0] == 'c') source = "RWStructuredBuffer<float4> o; cbuffer B { float4 c; }; [numthreads(8,1,1)] void main(uint i : SV_DispatchThreadID) { " + body + " o[i] = v; }";
            else if (target[0] == 'v') source = "cbuffer B { float4 c; }; float4 main(float4 p : POSITION) : SV_Position { " + body + " return p * v; }";
            else source = "cbuffer B { float4 c; }; float4 main(float4 p : SV_Position) : SV_Target { " + body + " return v; }";
            auto code = Compile(source, target);
            if (!code.empty()) shaders.push_back(std::move(code));
        }
    }
    Check(shaders.size() >= 150, "compiled shader count", static_cast<int>(shaders.size()));
    int short_tail = 0, long_tail = 0, compared = 0;
    for (size_t i = 0; i < shaders.size(); ++i) {
        auto& original = shaders[i];
        ((original.size() - 20) % 64 < 56 ? short_tail : long_tail)++;
        auto ours = original;
        std::memset(ours.data() + 4, 0, 16);
        Check(WePlayDxbc::Sign(ours.data(), static_cast<std::uint32_t>(ours.size())) == 0, "sign", static_cast<int>(i));
        Check(ours == original, "compiler checksum", static_cast<int>(i));
        if (reference) {
            auto theirs = original;
            std::memset(theirs.data() + 4, 0, 16);
            Check(SUCCEEDED(reference(theirs.data(), static_cast<UINT32>(theirs.size()))), "reference sign", static_cast<int>(i));
            Check(theirs == ours, "reference checksum", static_cast<int>(i));
            ++compared;
        }
    }
    Check(short_tail >= 5 && long_tail >= 5, "both final-block layouts", short_tail * 1000 + long_tail);
    unsigned char bad[64]{};
    Check(WePlayDxbc::Sign(bad, sizeof(bad)) != 0, "reject non-DXBC", 0);
    std::memcpy(bad, "DXBC", 4); bad[24] = 63;
    Check(WePlayDxbc::Sign(bad, sizeof(bad)) != 0, "reject size mismatch", 0);
    std::printf("{\"shaders\":%zu,\"short_tail\":%d,\"long_tail\":%d,\"reference_compared\":%d,\"failures\":%d}\n",
                shaders.size(), short_tail, long_tail, compared, failures);
    return failures ? 1 : 0;
}

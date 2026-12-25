// Guards, selection and hooks of the shading of rocks on synthetic memory. No engine code, no game data.
#include "offline_bootstrap.cpp"
#include <cstdio>
void ReportLocalStatus(const char*) {}

namespace {
int checks = 0, failures = 0;
void check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; printf("failed: %s\n", what); } }
unsigned char* At(uintptr_t va) { return PatchAddress(Patch{va, {}, nullptr}); }
// Registers and stack as at the two places of the engine.
uint32_t CallBranch(const void* material, uint32_t level, bool& equal, bool& kept) {
    uint32_t branch = 0, eax_after = 0, edx_after = 0; unsigned char zero = 0;
    __asm {
        push edi
        mov edi, material
        mov edx, level
        mov eax, 12345678h
        call rock_shading::BranchHook
        sete zero
        mov branch, ecx
        mov eax_after, eax
        mov edx_after, edx
        pop edi
    }
    equal = zero != 0; kept = eax_after == 0x12345678 && edx_after == level;
    return branch;
}
uint32_t CallLevel(void* material, uint32_t number, uint32_t level) {
    uint32_t id = 0;
    __asm {
        push edi
        mov edi, material
        mov eax, number
        mov ecx, number
        and ecx, 0fh
        shl ecx, 2
        sub esp, 40h
        mov edx, level
        mov [esp+14h], edx
        call rock_shading::LevelHook
        add esp, 40h
        or ecx, eax
        mov id, ecx
        pop edi
    }
    return id;
}
}

int main() {
    using namespace rock_shading;
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory);
    std::vector<const Patch*> selected;
    SetEnvironmentVariableW(L"S7_ROCK_SHADING", nullptr);
    check(Append(selected) && selected.empty(), "off without the variable, on foreign bytes");
    SetEnvironmentVariableW(L"S7_ROCK_SHADING", L"0"); check(Append(selected) && selected.empty(), "off");
    SetEnvironmentVariableW(L"S7_ROCK_SHADING", L"2"); check(!Append(selected) && selected.empty(), "bad value");
    SetEnvironmentVariableW(L"S7_ROCK_SHADING", L"1"); check(!Append(selected) && selected.empty(), "changed sites are refused");
    for (const auto& guard : Guards) memcpy(At(guard.va), guard.bytes, guard.size);
    for (const auto& site : Sites) memcpy(PatchAddress(site), site.original, 5);
    check(Append(selected) && selected.size() == 4, "selected");
    for (const auto& guard : Guards) for (unsigned n = 0; n < guard.size; ++n) {
        At(guard.va)[n] ^= 1; selected.clear(); check(!Append(selected) && selected.empty(), "each guard counts"); At(guard.va)[n] ^= 1;
    }
    steam_history = true; selected.clear(); check(Append(selected) && selected.empty(), "Steam stays original"); steam_history = false;
    for (const auto& site : Sites) {
        auto* at = PatchAddress(site); int32_t to = 0;
        check(WritePatch(site, false), "patch"); memcpy(&to, at + 1, 4);
        check(at[0] == 0xe8 && at + 5 + to == static_cast<const unsigned char*>(site.replacement), "call target");
        check(WritePatch(site, true) && !memcmp(at, site.original, 5), "restored");
    }

    // A material with everything, then with one part missing at a time.
    static const void* textures[16], * parameters[32], * description[32], * effect[32], * material[64];
    int thing = 0; bool equal = false, kept = false;
    for (int n = 6; n < 10; ++n) textures[n] = &thing;
    parameters[13] = parameters[16] = &thing; description[10] = parameters; effect[24] = description; material[10] = effect; material[11] = textures;
    for (uint32_t level = 0; level < 5; ++level) check(!CallBranch(material, level, equal, kept) && equal && kept, "each level: the nearest branch");
    const void** parts[] = {&textures[6], &textures[7], &textures[8], &textures[9], &parameters[13], &parameters[16], &description[10], &effect[24], &material[10], &material[11]};
    for (const void** part : parts) {
        const void* before = *part; *part = nullptr;
        check(!CallBranch(material, 0, equal, kept) && equal && kept, "level 0 is the engine's own");
        for (uint32_t level = 1; level < 4; ++level) check(CallBranch(material, level, equal, kept) == level && !equal && kept, "incomplete: its own level");
        *part = before;
    }
    // Number and level of the key as the engine's own branches make them, and the level for the host.
    for (uint32_t number : {0u, 5u, 0xab03u, 0x12345607u}) for (uint32_t level = 0; level < 4; ++level) {
        const uint32_t own = ((number * 4 + (std::min)(level, 2u)) & 0x3f) | (number & 0xffffff00);
        material[23] = nullptr;
        check(CallLevel(material, number, level) == own, "sorting key as before");
        check(*reinterpret_cast<const float*>(&material[23]) == static_cast<float>(level), "level for the host");
    }
    printf("rock shading: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

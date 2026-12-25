// Guards, selection, table and hook of the ground level choice on synthetic memory. No engine code, no game data.
#include "offline_bootstrap.cpp"
#include <cstdio>
void ReportLocalStatus(const char*) {}

namespace {
int checks = 0, failures = 0, chosen = 0;
uint32_t table_seen[ground_level::Classes];
void check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; printf("failed: %s\n", what); } }
void __fastcall EngineChoice(unsigned char* renderer) { ++chosen; memcpy(table_seen, renderer + ground_level::Table, sizeof(table_seen)); }
void Fill() {
    using namespace ground_level;
    for (const auto& guard : Guards) memcpy(PatchAddress(Patch{guard.va, {}, nullptr}), guard.bytes, guard.size);
    auto* at = PatchAddress(Patch{0x92821b, {}, nullptr});
    for (uint32_t i = 0; i < Classes; ++i, at += 10) {
        const uint32_t to = static_cast<uint32_t>(Table) + i * 4;
        at[0] = 0xc7; at[1] = 0x87; memcpy(at + 2, &to, 4); memcpy(at + 6, &Original[i], 4);
    }
    memcpy(PatchAddress(Site), Site.original, 5);
}
}

int main() {
    using namespace ground_level;
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory);
    std::vector<const Patch*> selected;
    SetEnvironmentVariableW(L"S7_FINE_GROUND", nullptr); SetEnvironmentVariableW(L"S7_FINE_GROUND_LAB", nullptr);
    check(Append(selected) && selected.empty(), "off without the variable, on foreign bytes");
    SetEnvironmentVariableW(L"S7_FINE_GROUND", L"0");
    check(Append(selected) && selected.empty(), "off");
    for (const wchar_t* bad : {L"", L"2", L"01", L"on"}) {
        SetEnvironmentVariableW(L"S7_FINE_GROUND", bad); check(!Append(selected) && selected.empty(), "bad value");
    }
    SetEnvironmentVariableW(L"S7_FINE_GROUND", L"1");
    check(!Append(selected) && selected.empty(), "changed sites are refused");
    Fill();
    check(Append(selected) && selected.size() == 1 && selected[0] == &Site, "selected");
    for (const auto& guard : Guards) {
        auto* at = PatchAddress(Patch{guard.va, {}, nullptr}); at[1] ^= 1; selected.clear();
        check(!Append(selected) && selected.empty(), "each guard counts"); at[1] ^= 1;
    }
    for (uint32_t i = 0; i < Classes; ++i) {
        auto* at = PatchAddress(Patch{0x92821b + i * 10, {}, nullptr}); at[6] ^= 1; selected.clear();
        check(!Append(selected) && selected.empty(), "each constant counts"); at[6] ^= 1;
    }
    steam_history = true; selected.clear(); check(Append(selected) && selected.empty(), "Steam stays original"); steam_history = false;

    // The call goes to the hook and back.
    auto* site = PatchAddress(Site);
    check(WritePatch(Site, false), "patch");
    int32_t to = 0; memcpy(&to, site + 1, 4);
    check(site[0] == 0xe8 && site + 5 + to == reinterpret_cast<unsigned char*>(&ChooseHook), "call target");
    check(WritePatch(Site, true) && !memcmp(site, Site.original, 5), "restored");

    uint32_t table[Classes]; memcpy(table, Original, sizeof(table));
    check(Apply(table, true) && !memcmp(table, Finest, sizeof(table)), "fine");
    check(Apply(table, true) && !memcmp(table, Finest, sizeof(table)), "stays fine");
    check(!Apply(table, false) && !memcmp(table, Original, sizeof(table)), "off gives the engine's table");
    table[7] = 4; uint32_t other[Classes]; memcpy(other, table, sizeof(table));
    check(!Apply(table, true) && !Apply(table, false) && !memcmp(table, other, sizeof(table)), "a foreign table stays");

    // The hook: table first, then the engine's own choice; counters; live switch.
    auto* entry = PatchAddress(Patch{0x938c70, {}, nullptr}); entry[0] = 0xe9;
    const int32_t jump = static_cast<int32_t>(reinterpret_cast<unsigned char*>(&EngineChoice) - (entry + 5)); memcpy(entry + 1, &jump, 4);
    std::vector<unsigned char> renderer(Table + sizeof(Original) + 64, 0xcd); memcpy(renderer.data() + Table, Original, sizeof(Original));
    alignas(4) unsigned char ring[0x28]{}; const uint32_t used = 123456; memcpy(ring + 0x24, &used, 4);
    ChooseHook(renderer.data());
    check(chosen == 1 && !memcmp(table_seen, Finest, sizeof(table_seen)) && own.active == 1 && own.frames == 1 && !own.peak_index_bytes, "hook without a buffer");
    const unsigned char* pointer = ring; memcpy(PatchAddress(Patch{0x137a028, {}, nullptr}), &pointer, 4);
    control->fine = 0; ChooseHook(renderer.data());
    check(chosen == 2 && !memcmp(table_seen, Original, sizeof(table_seen)) && !own.active && own.peak_index_bytes == used, "hook off");
    check(renderer[Table - 1] == 0xcd && renderer[Table + sizeof(Original)] == 0xcd, "nothing beside the table");
    printf("ground level: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

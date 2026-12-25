// Guards, selection, table and hook of the ground level choice on synthetic memory. No engine code, no game data.
#include "offline_bootstrap.cpp"
#include <cstdio>
void ReportLocalStatus(const char*) {}

namespace {
int checks = 0, failures = 0, chosen = 0;
uint32_t table_seen[ground_level::Classes];
void check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; printf("failed: %s\n", what); } }
unsigned char scene[0x4000];
std::vector<std::vector<unsigned char>> blocks;           // the first in_view of them are drawn
size_t in_view = 0;
unsigned char* __cdecl Scene() { return scene; }
void __fastcall EngineChoice(unsigned char* renderer) {      // the engine's rule for the blocks of the test
    using namespace ground_level;
    ++chosen; memcpy(table_seen, renderer + Table, sizeof(table_seen));
    At<uint32_t>(renderer, 0x1c17a0) = static_cast<uint32_t>(in_view);
    for (auto& block : blocks) {
        const uint32_t level = (std::min)(5u, table_seen[At<uint32_t>(block.data(), 0)] + At<uint32_t>(block.data(), 0x54));
        if (&block - blocks.data() < static_cast<ptrdiff_t>(in_view)) At<unsigned char*>(renderer, 0x1c17a4 + (&block - blocks.data()) * 4) = block.data();
        At<uint32_t>(block.data(), 4) = level; At<uint32_t>(block.data(), 0x58) = (std::min)(3u, 5 - level); block[0x27] = !level;
    }
}
void Jump(uintptr_t from, const void* to) {
    auto* at = PatchAddress(Patch{from, {}, nullptr}); at[0] = 0xe9;
    const int32_t way = static_cast<int32_t>(static_cast<const unsigned char*>(to) - (at + 5)); memcpy(at + 1, &way, 4);
}
void Show(size_t count, uint32_t fine_indices, size_t hidden = 300) {              // blocks in classes 6..24, one layer
    using namespace ground_level;
    in_view = count; count += hidden;
    blocks.assign(count, std::vector<unsigned char>(0x6e0));
    for (size_t i = 0; i < count; ++i) {
        auto* b = blocks[i].data(); At<uint32_t>(b, 0) = 6 + i % 19; At<uint32_t>(b, 0x54) = i % 5 == 0; At<uint64_t>(b, 0x78) = 1ull << (i % 44);
        for (uint32_t d = 0; d < 4; ++d) At<uint32_t>(b, 0x88 + i % 44 * 36 + d * 8) = fine_indices >> 2 * d;
        At<unsigned char*>(scene, 0x234c + i * 4) = b;
    }
    At<uint32_t>(scene, 0x344) = static_cast<uint32_t>(count);
}
uint32_t Used() {                                             // what the engine would put into the buffer
    using namespace ground_level;
    uint32_t sum = 0;
    for (size_t i = 0; i < in_view; ++i) {
        const uint32_t cls = At<uint32_t>(blocks[i].data(), 0), m = i % 44;
        if (m < 36 && cls < 24 && (cls < 18 || m >= 32)) sum += At<uint32_t>(blocks[i].data(), 0x88 + m * 36 + At<uint32_t>(blocks[i].data(), 0x58) * 8) * 2 + 2;
    }
    return sum;
}
void Fill() {
    using namespace ground_level;
    for (const auto& guard : Guards) memcpy(PatchAddress(Patch{guard.va, {}, nullptr}), guard.bytes, guard.size);
    auto* at = PatchAddress(Patch{0x92821b, {}, nullptr});
    for (uint32_t i = 0; i < Classes; ++i, at += 10) {
        const uint32_t to = static_cast<uint32_t>(Table) + i * 4;
        at[0] = 0xc7; at[1] = 0x87; memcpy(at + 2, &to, 4); memcpy(at + 6, &Original[i], 4);
    }
    memcpy(PatchAddress(Sites[0]), OriginalBytes(Sites[0]), 5);
}
}

int main(int arguments, char**) {                                               // with an argument: Steam
    using namespace ground_level;
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory); steam_history = arguments > 1;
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
    check(Append(selected) && selected.size() == 1 && selected[0] == &Sites[0], "selected");
    for (const auto& guard : Guards) {
        auto* at = PatchAddress(Patch{guard.va, {}, nullptr}); at[1] ^= 1; selected.clear();
        check(!Append(selected) && selected.empty(), "each guard counts"); at[1] ^= 1;
    }
    for (uint32_t i = 0; i < Classes; ++i) {
        auto* at = PatchAddress(Patch{0x92821b, {}, nullptr}) + i * 10; at[6] ^= 1; selected.clear();
        check(!Append(selected) && selected.empty(), "each constant counts"); at[6] ^= 1;
    }

    // The call goes to the hook and back.
    auto* site = PatchAddress(Sites[0]);
    check(WritePatch(Sites[0], false), "patch");
    int32_t to = 0; memcpy(&to, site + 1, 4);
    check(site[0] == 0xe8 && site + 5 + to == reinterpret_cast<unsigned char*>(&ChooseHook), "call target");
    check(WritePatch(Sites[0], true) && !memcmp(site, OriginalBytes(Sites[0]), 5), "restored");

    // Reduced tables: from the far end, never below the engine's own.
    uint32_t table[Classes], before[Classes]; memcpy(before, Finest, sizeof(before));
    check(Reduced(0, 22, table) && !memcmp(table, Finest, sizeof(table)), "no step");
    check(Reduced(1, 22, table) && table[21] == 4 && table[20] == 5 && table[22] == 5, "first step at the end of the layers");
    uint32_t steps = 0;
    for (; Reduced(steps, 22, table); ++steps) {
        for (uint32_t c = 0; c < Classes; ++c) check(table[c] >= Original[c] && table[c] <= before[c], "falls, not below the engine");
        memcpy(before, table, sizeof(before));
    }
    check(!memcmp(before, Original, 22 * 4) && steps == 4 + 2 * 4 + 3 * 3 + 1, "ends at the engine's own table");

    // The hook: finest table, the engine's own choice, counters, live switch.
    Jump(0x938c70, &EngineChoice); Jump(0x8a5620, &Scene);
    std::vector<unsigned char> renderer(0x1c5800, 0xcd); memcpy(renderer.data() + Table, Original, sizeof(Original)); At<uint32_t>(renderer.data(), 0x1c57ac) = 18; At<uint32_t>(renderer.data(), 0x1c57b4) = 24;
    alignas(4) unsigned char ring[0x28]{}; const uint32_t used = 123456; memcpy(ring + 0x24, &used, 4);
    Show(100, 6144); ChooseHook(renderer.data());
    check(chosen == 1 && !memcmp(table_seen, Finest, sizeof(table_seen)) && own.active == 1 && own.frames == 1 && !own.peak_index_bytes, "hook without a buffer");
    check(!own.steps && own.needed > 0 && Used() == own.needed, "need is exact");
    const unsigned char* pointer = ring; memcpy(PatchAddress(Patch{0x137a028, {}, nullptr}), &pointer, 4);
    control->fine = 0; ChooseHook(renderer.data());
    check(chosen == 2 && !memcmp(table_seen, Original, sizeof(table_seen)) && !own.active && own.peak_index_bytes == used, "hook off");
    check(renderer[Table - 1] == 0xcd && renderer[Table + sizeof(Original)] == 0xcd, "nothing beside the table");
    control->fine = 1;

    // Too much for the buffer: it still fits, near blocks stay finest, blocks and table agree.
    uint32_t last = 0;
    for (size_t count : {200, 335, 345, 400, 600, 900}) {
        Show(count, 6144); ChooseHook(renderer.data());
        const auto* now = &At<uint32_t>(renderer.data(), Table);
        check(Used() <= IndexBytes - Reserve || !memcmp(now, Original, 24 * 4), "it fits, or it is the engine's own grid"); check(own.steps >= last, "more blocks, more steps"); last = own.steps;
        bool same = true; for (auto& block : blocks) same &= At<uint32_t>(block.data(), 4) == Level(now[At<uint32_t>(block.data(), 0)], At<uint32_t>(block.data(), 0x54));
        check(same, "blocks and table agree"); check(now[6] == 5, "near blocks stay finest");
        check(!memcmp(table_seen, Finest, sizeof(table_seen)), "the count starts from the finest table");
    }
    check(last > 0, "steps were needed");
    // Around a border nothing toggles.
    Show(100, 6144); ChooseHook(renderer.data()); size_t border = 100;
    while (!own.steps && border < 2000) { Show(++border, 6144); ChooseHook(renderer.data()); }
    check(own.steps > 0 && border > 335, "border found");
    uint32_t drops = 0, late = 0; last = own.steps;           // it may rise once to the most that the round needs, then it rests
    for (int i = 0; i < 40; ++i) {
        Show(border - 3 + i % 6, 6144); ChooseHook(renderer.data());
        drops += own.steps < last; late += i >= 6 && own.steps != last; last = own.steps;
    }
    check(!drops && !late, "no toggling");
    Show(100, 6144); ChooseHook(renderer.data()); check(!own.steps && !memcmp(&renderer[Table], Finest, sizeof(Finest)), "back to the finest");
    // A table that somebody else wrote stays.
    At<uint32_t>(renderer.data(), Table + 28) = 4; uint32_t other[Classes]; memcpy(other, &renderer[Table], sizeof(other));
    ChooseHook(renderer.data()); check(!memcmp(&renderer[Table], other, sizeof(other)) && !own.active, "a foreign table stays");
    printf("ground level: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

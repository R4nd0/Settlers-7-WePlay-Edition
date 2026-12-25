// The level of detail parts in the Gold adapter (gold_lod.inc) on synthetic memory: guards, selection, and every
// place where Gold hands over arguments in registers. What the parts do is tested with the History editions.
// Engine functions are replaced by a stub that writes down what it was given; no engine code is executed.
#include "gold_startup.cpp"
#include <cstdio>
#pragma optimize("", off)
#pragma warning(disable: 4731 4740)
using AdapterPatch = Patch;
using namespace gold_render;
static int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)
template<class T> static uint32_t U(T* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
static uint32_t F(float value) { uint32_t bits; memcpy(&bits, &value, 4); return bits; }

// ---- A call with chosen registers, and what is left of them ----
struct Registers { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, xmm0, xmm1, xmm5, stack[8], count, esp; };
static Registers given{}, came{};
static uint32_t own_esp, entry_esp, code_at;
static void __declspec(naked) Back() {
    __asm {
        mov came.eax, eax
        mov came.ecx, ecx
        mov came.edx, edx
        mov came.ebx, ebx
        mov came.esi, esi
        mov came.edi, edi
        mov came.ebp, ebp
        movss came.xmm0, xmm0
        movss came.xmm1, xmm1
        movss came.xmm5, xmm5
        mov came.esp, esp
        mov esp, own_esp
        popad
        ret
    }
}
static void __declspec(naked) Go() {
    __asm {
        pushad
        mov own_esp, esp
        mov ecx, given.count
    more:
        test ecx, ecx
        jz ready
        dec ecx
        push dword ptr given.stack[ecx*4]
        jmp more
    ready:
        mov entry_esp, esp
        movss xmm0, given.xmm0
        movss xmm1, given.xmm1
        movss xmm5, given.xmm5
        mov eax, given.eax
        mov ecx, given.ecx
        mov edx, given.edx
        mov ebx, given.ebx
        mov esi, given.esi
        mov edi, given.edi
        mov ebp, given.ebp
        jmp dword ptr code_at
    }
}
static unsigned char* call_site = nullptr;
// Calls `target`; it has to come back `skipped` bytes behind the call and to have removed `popped` bytes of arguments.
static void Run(const void* target, uint32_t popped, uint32_t skipped = 0) {
    memset(call_site, 0xcc, 64);
    call_site[0] = 0xe8; const uint32_t to = U(target) - U(call_site) - 5; memcpy(call_site + 1, &to, 4);
    call_site[5 + skipped] = 0xe9; const uint32_t back = U(&Back) - U(call_site + 5 + skipped) - 5; memcpy(call_site + 6 + skipped, &back, 4);
    code_at = U(call_site);
    Go();
    CHECK(came.esp - entry_esp == popped);
    CHECK(came.edi == given.edi && came.ebp == given.ebp);
}
static void Clear() { given = {}; given.ebx = 0xb1; given.esi = 0x51; given.edi = 0xd1; given.ebp = 0xe1; given.xmm5 = F(5.5f); }

// ---- Engine functions: written down, then back with what the test wants ----
struct Called { uintptr_t va; uint32_t pops, times, result; Registers seen; };
static Called called[] = {
    {0x7c4b20,0}, {0x7d1150,16}, {0x7d18a0,0}, {0x885580,0}, {0x881560,4}, {0x885270,24}, {0x89d650,4}, {0x420210,12}, {0x7b7fd0,0},
    {0x840e30,4}, {0x757030,12},
};
enum Which { Select, Combo, CollectModel, CollectRock, CollectCliff, Rock, Far, Limit, Sort, Ground, Cell };
static Called* now = nullptr;
static uint32_t pops, back_to, result;
static void __cdecl Write_(uint32_t which, const uint32_t* stack, uint32_t eax, uint32_t ecx, uint32_t edx, uint32_t xmm0, uint32_t xmm1) {
    now = &called[which]; ++now->times;
    now->seen = {}; now->seen.eax = eax; now->seen.ecx = ecx; now->seen.edx = edx; now->seen.xmm0 = xmm0; now->seen.xmm1 = xmm1;
    back_to = stack[0]; memcpy(now->seen.stack, stack + 1, 28);
    pops = now->pops + 4; result = now->result;
}
static void __declspec(naked) Caught() {                                         // number of the function on top of the stack
    __asm {
        sub esp, 8
        movss dword ptr [esp], xmm0
        movss dword ptr [esp+4], xmm1
        push edx
        push ecx
        push eax
        lea eax, [esp+18h]
        push eax
        push dword ptr [esp+18h]
        call Write_
        add esp, 20h
        mov eax, result
        mov ecx, 0badcafeh
        mov edx, 0badcafeh
        xorps xmm1, xmm1
        xorps xmm3, xmm3
        add esp, pops
        jmp dword ptr back_to
    }
}
static void PlaceEngine() {
    for (uint32_t i = 0; i < std::size(called); ++i) {
        auto* at = Native<unsigned char*>(called[i].va);
        at[0] = 0x6a; at[1] = static_cast<unsigned char>(i); at[2] = 0xe9;
        const uint32_t to = U(&Caught) - U(at + 2) - 5; memcpy(at + 3, &to, 4);
    }
}
static const Registers& Seen(Which which) { return called[which].seen; }

static lod_dissolve::HostBlock shared_block{sizeof(lod_dissolve::HostBlock), 1, 1, 0, 0, 0, 0, {}};
static uint32_t drawn_state, drawn_count; static const void* drawn_items;
static void __cdecl FakeDraw(lod_dissolve::Item** items, int count) { drawn_items = items; drawn_count = count; drawn_state = shared_block.draw; }
static uint32_t tree_self, tree_times;
static void __fastcall FakeTreeDraw(void* self, void*, const lod_dissolve::Item*, uint32_t a, uint32_t b, uint32_t c) { tree_self = U(self); if (a == 1 && b == 2 && c == 3) ++tree_times; }

static void Fixture() {
    memset(reinterpret_cast<void*>(image), 0, 0xdc4000);
    auto put = [](uintptr_t va, const void* bytes, size_t size) { memcpy(Native<void*>(va), bytes, size); };
    for (const auto& g : ground_level::Guards) put(g.va, g.bytes, g.size);
    for (const auto& g : keep_props::Guards) put(g.va, g.bytes, g.size);
    for (const auto& g : lod_sites::Guards) put(g.va, g.bytes, g.size);
    for (const auto& p : ground_level::Sites) put(p.va, p.original, 5);
    put(keep_props::Site.va, keep_props::Site.original, 5);
    for (const auto& p : lod_sites::Patches_) put(p.va, p.original, p.pointer_slot ? 4 : p.raw_length ? p.raw_length : 5);
    for (const auto& g : rock_shading::Guards) put(g.va, g.bytes, g.size);
    for (const auto& p : rock_shading::Sites) put(p.va, p.original, 5);
    for (const auto& p : lod_sites::Patches_) {
        if (p.replacement == static_cast<const void*>(&lod_sites::ModelBatchHook)) { const unsigned char tail[] = {0x83,0xc4,0x08}; put(p.va + 5, tail, 3); }
        if (p.replacement == static_cast<const void*>(&lod_sites::GoldInstancedEbx) || p.replacement == static_cast<const void*>(&lod_sites::GoldInstancedEdi)
            || p.replacement == static_cast<const void*>(&lod_sites::GoldInstancedEsi)) { const unsigned char tail[] = {0x0d,0x01,0x00}; put(p.va + 5, tail, 3); }
    }
    const unsigned char registers[] = {0x0e, 0x0e, 0x0e, 0x06, 0x06};
    for (size_t i = 0; i < 5; ++i) {
        const unsigned char mark[] = {0x01,0x75,0x08,0xc6,0x84,registers[i],0x4c,0x13,0x00,0x00,0x01};
        put(ShadowCasterPatches[i].va - 6, mark, sizeof(mark));
    }
    // The table of the ground: numbers by EAX, but 0 from EDX and 3 from ESI.
    auto* at = Native<unsigned char*>(0x83102d); uint32_t loaded = 77;
    for (uint32_t i = 0; i < 32; ++i) {
        const uint32_t value = ground_level::Original[i], to = 0x10b44 + i * 4;
        if (value && value != 3 && value != loaded) { *at = 0xb8; memcpy(at + 1, &value, 4); at += 5; loaded = value; }
        at[0] = 0x89; at[1] = !value ? 0x93 : value == 3 ? 0xb3 : 0x83; memcpy(at + 2, &to, 4); at += 6;
    }
    const unsigned char clock[] = {0xdd,0x05,0,0,0,0,0x8b,0xc6,0xdd,0x5e,0x28}; put(0x75bc90, clock, sizeof(clock));
    *Native<uint32_t*>(0x75bc92) = static_cast<uint32_t>(NativeVA(0x10e6df0));
    *Native<uint32_t*>(0xf62e60) = 0x4e1502f9; *Native<uint32_t*>(0xf6262c) = 0x4e313402;
    *Native<uint32_t*>(0xf629bc) = 0x4ea58579; *Native<uint32_t*>(0xf62a10) = 0x41e49249;
    const uintptr_t draws[] = {0x85ce80,0x85c600,0x85c910,0x85cc00,0x85c7c0,0x85cab0,0x85ce90,0x85cdb0};
    for (int i = 0; i < 8; ++i) Native<uint32_t*>(0xf1f538)[i * 2] = static_cast<uint32_t>(NativeVA(draws[i]));
    for (int i = 0; i < 32; ++i) Native<float*>(0xf1edb8)[i] = 100.f * (i + 1);
}
static const wchar_t* const Flags[] = {L"S7_SHADOW_CASTERS", L"S7_FINE_GROUND", L"S7_KEEP_PROPS", L"S7_LOD_DISSOLVE", L"S7_ROCK_SHADING"};
static void Only(int which) { for (int i = 0; i < 5; ++i) SetEnvironmentVariableW(Flags[i], i == which || which == 5 ? L"1" : nullptr); }

int main() {
    // The adapter's own image is never at this address here: everything has to go through `image`.
    image = reinterpret_cast<uintptr_t>(VirtualAlloc(nullptr, 0xdc4000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    call_site = static_cast<unsigned char*>(VirtualAlloc(nullptr, 64, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!image || !call_site) return 2;
    for (const wchar_t* name : {L"S7_LOD_LAB", L"S7_LOD_LAB_CELLS", L"S7_FINE_GROUND_LAB", L"S7_LOD_DISSOLVE_MS"}) SetEnvironmentVariableW(name, nullptr);
    Fixture();
    // ---- Selection ----
    std::vector<AdapterPatch> patches;
    Only(-1); CHECK(AppendTo(patches) && patches.empty());
    const size_t sizes[] = {5, 3, 1, std::size(lod_sites::Patches_), 3};
    for (int i = 0; i < 5; ++i) { patches.clear(); Only(i); CHECK(AppendTo(patches) && patches.size() == sizes[i]); }
    for (int i = 0; i < 5; ++i) { patches.clear(); Only(-1); SetEnvironmentVariableW(Flags[i], L"2"); CHECK(!AppendTo(patches) && patches.empty()); }
    // A single changed byte of any guard, any patched place or any constant: refused, nothing selected.
    auto refuses = [&](uintptr_t va) { auto* at = Native<unsigned char*>(va); *at ^= 1; patches.clear(); const bool accepted = AppendTo(patches); *at ^= 1; CHECK(!accepted && patches.empty()); };
    Only(0); for (const auto& p : ShadowCasterPatches) for (int i : {-6, -5, -4, -3, -2, -1}) refuses(p.va + i);
    Only(1); for (const auto& g : ground_level::Guards) for (unsigned i = 0; i < g.size; ++i) refuses(g.va + i);
    for (uintptr_t va = 0x83102d; va < 0x83102d + 0xc0; ++va) if (*Native<unsigned char*>(va)) refuses(va);
    Only(2); for (const auto& g : keep_props::Guards) for (unsigned i = 0; i < g.size; ++i) refuses(g.va + i);
    for (int i : {0, 1, 2, 3, 4, 5, 8, 9, 10}) refuses(0x75bc90 + i);
    Only(4); for (const auto& g : rock_shading::Guards) for (unsigned i = 0; i < g.size; ++i) refuses(g.va + i);
    Only(3); for (const auto& g : lod_sites::Guards) for (unsigned i = 0; i < g.size; ++i) refuses(g.va + i);
    for (int i = 0; i < 8; ++i) refuses(0xf1f538 + i * 8);
    refuses(0xf62e60); refuses(0xf6262c); refuses(0xf629be); refuses(0xf62a12);
    // The places themselves: AddBytes compares them one by one.
    for (const auto& p : lod_sites::Patches_) { auto* at = Native<unsigned char*>(p.va); *at ^= 1; patches.clear(); CHECK(!AppendTo(patches)); *at ^= 1; }
    // All of them in and out again.
    Only(5); patches.clear(); CHECK(AppendTo(patches) && patches.size() == 12 + std::size(lod_sites::Patches_));
    std::vector<unsigned char> before(0xdc4000); memcpy(before.data(), reinterpret_cast<void*>(image), before.size());
    for (const auto& p : patches) CHECK(Write(p, true));
    CHECK(memcmp(before.data(), reinterpret_cast<void*>(image), before.size()));
    for (const auto& p : patches) CHECK(Write(p, false));
    CHECK(!memcmp(before.data(), reinterpret_cast<void*>(image), before.size()));
    for (size_t i = 0; i < patches.size(); ++i) for (size_t j = 0; j < i; ++j)
        CHECK(patches[i].at + patches[i].after.size() <= patches[j].at || patches[j].at + patches[j].after.size() <= patches[i].at);

    // Three batch hooks come back further down. That must not be inside another place that is replaced.
    for (const auto& p : lod_sites::Patches_) {
        const uint32_t skip = p.va == 0x7d31e9 || p.va == 0x7d839f ? 0x18 : p.va == 0x7d393a ? 0x1c : 0;
        if (skip) for (const auto& q : lod_sites::Patches_) CHECK(p.va + 5 + skip >= q.va + 5 || p.va + 5 + skip <= q.va);
    }
    // ---- From the shared source into the engine ----
    using namespace lod_sites;
    PlaceEngine();
    static unsigned char node[0x100], renderer[0x1c57c0], cliff[0x200], view[0x24000], frame_memory[0x200]; auto* frame = frame_memory + 0x100;
    auto at32 = [](unsigned char* p, ptrdiff_t offset) -> uint32_t& { return *reinterpret_cast<uint32_t*>(p + offset); };
    auto stack = [](std::initializer_list<uint32_t> values) { given.count = 0; for (const uint32_t v : values) given.stack[given.count++] = v; };
    auto seen = [](Which which, std::initializer_list<uint32_t> values) { size_t n = 0; for (const uint32_t v : values) if (Seen(which).stack[n++] != v) return false; return true; };
    *Native<unsigned char**>(0x10e6818) = view;
    Clear(); called[Select].result = 3; given.ecx = U(node); stack({F(2.f), F(3.f)});
    Run(&CallSelectLod, 8); CHECK(came.eax == 3 && Seen(Select).ecx == U(node) && Seen(Select).xmm1 == F(2.f) && Seen(Select).xmm0 == F(3.f));
    Clear(); given.ecx = 1; stack({2, 3, 4}); Run(&CallAddCombo, 12); CHECK(seen(Combo, {1, 2, 3, 4}));
    Clear(); given.ecx = 1; stack({2, 3}); Run(&CallUpdateCell, 8); CHECK(seen(Cell, {1, 2, 3}));
    Clear(); given.ecx = 1; Run(&CallChooseGround, 0); CHECK(seen(Ground, {1}));
    Clear(); given.ecx = 1; Run(&CallCollectCliffs, 0); CHECK(seen(CollectCliff, {1}));
    Clear(); given.ecx = 1; Run(&CallCollectModels, 0); CHECK(Seen(CollectModel).eax == 1);
    Clear(); given.ecx = 1; Run(&CallCollectRocks, 0); CHECK(Seen(CollectRock).eax == 1);
    Clear(); given.ecx = 1; stack({2, 3, 4, 5, 6, 7, 8}); Run(&CallAddRock, 28); // renderer; node, place, camera, scale, size, flag, passes
    CHECK(Seen(Rock).ecx == 2 && Seen(Rock).eax == 4 && seen(Rock, {1, 3, 5, 6, 7, 8}));
    Clear(); given.ecx = 1; stack({2, 3}); Run(&CallAddFarRocks, 8); CHECK(Seen(Far).edx == 1 && Seen(Far).eax == 2 && seen(Far, {3}));
    Clear(); called[Limit].result = 30; given.ecx = 1; stack({2, 3, 4}); Run(&CallReadLimit, 12); CHECK(came.eax == 30 && Seen(Limit).edx == 2 && seen(Limit, {1, 3, 4}));
    Clear(); given.ecx = 1; stack({0x1000, 0x1050}); Run(&CallSort, 8); CHECK(seen(Sort, {0x1000, 0x1050, 5}));

    // ---- From the engine into the shared source, without a host: everything goes on to the engine ----
    CHECK(models && rocks && cliffs && trees);
    auto kept = [&] { return came.ecx == given.ecx && came.edx == given.edx && came.xmm1 == given.xmm1 && came.xmm5 == given.xmm5 && came.ebx == given.ebx && came.esi == given.esi; };
    for (const void* hook : {static_cast<const void*>(&GoldModelLevel), static_cast<const void*>(&GoldRockLevel)}) {
        Clear(); called[Select].result = 2; given.ecx = U(node); given.edx = 9; given.xmm1 = F(4.f); given.xmm0 = F(6.f);
        Run(hook, 0); CHECK(came.eax == 2 && kept() && Seen(Select).ecx == U(node) && Seen(Select).xmm1 == F(4.f) && Seen(Select).xmm0 == F(6.f));
    }
    Clear(); stack({U(renderer), 2, 3, 4}); Run(&GoldAddCombo, 16); CHECK(seen(Combo, {U(renderer), 2, 3, 4}));
    CHECK(U(model_items) % 16 == 0 && U(rock_items) % 16 == 0);                   // the engine sorts them with aligned moves
    Clear(); given.eax = U(renderer); Run(&GoldCollectModels, 0); CHECK(Seen(CollectModel).eax == U(renderer) && at32(renderer, 0x400) == U(model_items));
    Clear(); given.eax = U(renderer); Run(&GoldCollectRocks, 0); CHECK(Seen(CollectRock).eax == U(renderer) && at32(renderer, 0x38) == U(rock_items) && rock_shadow == RockShadow);
    Clear(); stack({U(cliff)}); Run(&GoldCollectCliffs, 4); CHECK(seen(CollectCliff, {U(cliff)}) && cliff_renderer == cliff);
    for (uint32_t ring : {0u, 1u, 5u, 31u}) { Clear(); given.eax = ring; Run(&GoldListRing, 0); CHECK(came.xmm0 == F(100.f * (ring ? ring : 1)) && came.xmm5 == given.xmm5); }
    struct { const void* hook; uint32_t from, to; } const limits[] = {{&GoldReadLimit<29, 30>, 29, 30}, {&GoldReadLimit<19, 20>, 19, 20}, {&GoldReadLimit<28, 31>, 28, 31}, {&GoldReadLimit<20, 21>, 20, 21}};
    // The engine reads each limit twice, when the view is made and when settings are applied: the last one counts.
    for (const auto& limit : limits) {
        int made = 0, applied = 0;
        for (const auto& p : lod_sites::Patches_) if (p.replacement == limit.hook) ++(p.va < 0x7a6000 ? made : applied);
        CHECK(made == 1 && applied == 1);
    }
    for (const auto& limit : limits) for (const uint32_t value : {limit.from, 12u}) {
        Clear(); called[Limit].result = value; given.edx = 2; stack({1, 3, 4}); Run(limit.hook, 12);
        CHECK(came.eax == (value == 12 ? 12 : limit.to) && Seen(Limit).edx == 2 && seen(Limit, {1, 3, 4}));
    }
    Clear(); given.ecx = U(node); given.eax = 4; stack({U(renderer), 3, 5, 6, 7, 8}); Run(&GoldAddRock, 24);
    CHECK(Seen(Rock).ecx == U(node) && Seen(Rock).eax == 4 && seen(Rock, {U(renderer), 3, 5, 6, 7, 8}));
    Clear(); given.ebp = U(frame); given.edx = 1; given.eax = 2; stack({0x1e}); Run(&GoldFarRocks, 4); CHECK(Seen(Far).edx == 1 && Seen(Far).eax == 2 && seen(Far, {0x1e}));
    Clear(); given.ebp = U(frame); stack({0x1000, 0x1030, 3}); Run(&GoldSortTrees, 0); CHECK(seen(Sort, {0x1000, 0x1030, 3}));
    Clear(); stack({0x1000, 0x1020, 2}); Run(&GoldSortCliffs, 0); CHECK(seen(Sort, {0x1000, 0x1020, 2}));
    Clear(); called[Select].result = 1; given.ebp = U(frame); given.ecx = U(node); given.ebx = U(cliff); given.xmm1 = F(4.f); given.xmm0 = F(6.f);
    Run(&GoldCliffLevel, 0); CHECK(came.eax == 1 && came.ebx == U(cliff) && Seen(Select).ecx == U(node) && Seen(Select).xmm1 == F(4.f) && Seen(Select).xmm0 == F(6.f));

    // Ground: the finest table while the engine chooses.
    memcpy(renderer + 0x10b44, ground_level::Original, 128);
    Clear(); stack({U(renderer)}); Run(&ground_level::GoldChoose, 4);
    CHECK(seen(Ground, {U(renderer)}) && !memcmp(renderer + 0x10b44, ground_level::Finest, 128) && ground_level::own.active == 1);
    // Small things: nothing to mark in a map without kinds, the three arguments arrive.
    static unsigned char map[0x200], cell[0x100]; at32(cell, 0x40) = 5; *Native<double*>(0x10e6df0) = 1000;
    const uint32_t marks = called[Cell].times; Clear(); stack({U(map), U(cell), 1}); Run(&keep_props::GoldUpdate, 12);
    CHECK(called[Cell].times == marks + 1 && seen(Cell, {U(map), U(cell), 1}) && keep_props::marked[5] > 0);

    // ---- Batches ----
    host = &shared_block;
    Item item{ModelTag | 1, 0x80u | 3u << 8 | 9u << 16, node, node}, plain{1, 5, node, node};
    Item* marked[] = {&item}; Item* whole[] = {&plain};
    static unsigned char mesh[0x100];
    for (const ptrdiff_t offset : {0xa0, 0xac, 0xb8}) at32(mesh, offset) = U(&FakeDraw);
    struct Batch { const void* hook; int function; uint32_t skipped; int adds; } const batches[] = {
        {&ModelBatchHook, 'a', 0, 's'}, {&GoldBatchEbx, 'a', 0, 'b'}, {&GoldBatchEdx, 'd', 0, 's'},
        {&GoldBatchA0, 'C', 0x18, 's'}, {&GoldBatchAC, 'C', 0x1c, 's'}, {&GoldBatchB8, 'D', 0x18, 's'},
        {&GoldInstancedEbx, 'a', 3, 'B'}, {&GoldInstancedEdi, 'a', 3, 'I'}, {&GoldInstancedEsi, 'c', 3, 'S'},
        {&GoldInstanced, 'a', 0, 'e'}, {&GoldInstancedEcx, 'c', 0, 'e'},
    };
    static unsigned char counter[0x10e00];
    for (const auto& batch : batches) for (Item** items : {marked, whole}) {
        Clear(); stack({U(items), 1}); at32(counter, 0x10dd8) = 1000; at32(frame, 8) = 0x4321; given.ebp = U(frame);
        (batch.function == 'a' ? given.eax : batch.function == 'c' || batch.function == 'C' ? given.ecx : given.edx) = batch.function < 'a' ? U(mesh) : U(&FakeDraw);
        if (batch.adds == 'B') given.ebx = U(counter); if (batch.adds == 'I') given.edi = U(counter); if (batch.adds == 'S') given.esi = U(counter);
        drawn_items = nullptr; Run(batch.hook, 0, batch.skipped);
        CHECK(drawn_items == items && drawn_count == 1 && drawn_state == (items == marked ? Range(3, 9) : Whole) && shared_block.draw == Whole);
        CHECK(came.esi == given.esi + (batch.adds == 's' ? 8 : 0) && came.ebx == given.ebx + (batch.adds == 'b' ? 8 : 0));
        const uint32_t added = batch.adds == 'B' || batch.adds == 'I' ? 0x51 : batch.adds == 'S' ? 0xd1 : 0;
        CHECK(at32(counter, 0x10dd8) == 1000 + added && (batch.adds != 'e' || came.eax == 0x4321));
    }
    Item stone{100, 0x1f000021u, mesh, node}; Item* stones[] = {&stone};
    rocks->marks.Reset(); rocks->marks.Set(stone, 2, 7);
    at32(frame, 0xc) = 0x9876; Clear(); given.ebp = U(frame); given.edx = U(&FakeDraw); stack({U(stones), 1});
    Run(&GoldRockBatch, 0); CHECK(drawn_items == stones && drawn_state == Range(2, 7) && came.edx == 0x9876 && came.esi == given.esi && shared_block.draw == Whole);
    at32(mesh, 4) = 0x5678; Clear(); given.edx = U(&FakeDraw); given.esi = U(mesh); stack({U(stones), 1});
    Run(&GoldLargeRockBatch, 0); CHECK(drawn_state == Range(2, 7) && came.eax == 0x5678 && came.esi == given.esi);
    // Start of a batch of cliffs: one byte is stepped over, the zero in XMM0 stays.
    Item cliff_item{101, 0x1f000022u, mesh, node}; Item* cliff_list[] = {nullptr, nullptr, &cliff_item};
    cliffs->marks.Reset(); cliffs->marks.Set(cliff_item, 4, 64);
    Clear(); given.ebx = U(cliff_list); given.eax = 2; given.ecx = 8; given.edx = 9; given.xmm0 = F(.5f);
    Run(&GoldCliffBatch, 0, 1); CHECK(came.eax == U(&cliff_item) && came.ebx == U(mesh) && came.ecx == 8 && came.edx == 9 && came.xmm0 == F(.5f) && shared_block.draw == Range(4, 64));
    // Its end: the frame of the engine's function is taken down, its two arguments removed, the state put back.
    {
        static unsigned char body[32]; DWORD old = 0; VirtualProtect(body, sizeof(body), PAGE_EXECUTE_READWRITE, &old);
        const unsigned char begin[] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x38, 0x53, 0x57, 0x33, 0xdb, 0x33, 0xff, 0xe8, 0, 0, 0, 0, 0xcc};
        memcpy(body, begin, sizeof(begin)); const uint32_t to = U(&GoldCliffsDone) - U(body + 12) - 5; memcpy(body + 13, &to, 4);
        Clear(); stack({1, 2}); Run(body, 8); CHECK(came.ebx == given.ebx && came.esi == given.esi && shared_block.draw == Whole);
    }

    // ---- With a host: the offsets of this engine build ----
    for (Clock* clock : {&models->clock, &trees->clock, &rocks->clock, &cliffs->clock}) clock->period = 0;
    // A level of a cliff changes: renderer, cliff, its levels and the passes come from the frame of the engine's function.
    static uint32_t levels[8]; Item cliff_items[4]{};
    at32(frame, -0x18) = U(node); at32(frame, -0x14) = U(levels); at32(frame, -0x1c) = 0xabcdef1f; at32(cliff, 0x1a0) = U(cliff_items); at32(cliff, 0x1a4) = U(cliff_items + 4);
    for (int level = 0; level < 2; ++level) {
        Clear(); stack({U(cliff)}); Run(&GoldCollectCliffs, 4);
        called[Select].result = level; Clear(); given.ebp = U(frame); given.ecx = U(node); given.ebx = U(cliff); given.xmm1 = F(100.f); given.xmm0 = F(1.f);
        Run(&GoldCliffLevel, 0); CHECK(came.eax == static_cast<uint32_t>(level) && cliff_change_count == static_cast<uint32_t>(level));
    }
    CHECK(cliff_changes[0].owner == node && U(cliff_changes[0].levels) == U(levels) + 8 && cliff_changes[0].from == cliff_items && (cliff_changes[0].passes & 0xff) == 0x1f && cliff_changes[0].draw.second == 0);
    cliff_change_count = 0;
    // An object ends where its node says (+b0): far behind that it is gone at once, shortly behind it leaves in time.
    *reinterpret_cast<float*>(node + 0xb0) = 1e6f; *reinterpret_cast<float*>(node + 0xa8) = 1e6f;
    models->active = true; models->phase = 1; models->combo = node; called[Select].result = ~0u;
    models->chosen = false; CHECK(ChooseModelLevel(node, nullptr, 3e6f, 1.f) == -1 && !models->chosen);
    models->chosen = false; ChooseModelLevel(node, nullptr, 1.5e6f, 1.f); CHECK(models->chosen);
    models->phase = 0;
    // Trees: camera in the frame, both kinds of models with their own place of the range.
    static float trees_of[4][12]; static unsigned char kind_one[0x400], kind_two[0x40], range_two[0x100], tree_renderer[0x57100];
    static const void* model[2][2] = {{kind_one, nullptr}, {nullptr, kind_two}}; static const void* model_table[2] = {model[0], model[1]};
    at32(kind_two, 0x28) = U(range_two); static const float camera[3] = {1000, 2000, 0};
    for (float* range : {reinterpret_cast<float*>(kind_one + 0x398), reinterpret_cast<float*>(range_two + 0xa8)}) { range[0] = 1; range[1] = 2; range[2] = 1e6f; }
    Item tree_items[16]{};
    for (int i = 0; i < 4; ++i) {                                                // near and beyond the end of 1000
        trees_of[i][0] = camera[0] + (i & 1 ? 1200.f : 10.f); trees_of[i][1] = camera[1]; trees_of[i][10] = 1; reinterpret_cast<uint32_t*>(trees_of[i])[8] = i >> 1;
        tree_items[i] = {4u << 24 | static_cast<uint32_t>(i), 0x1f000000u, mesh, trees_of[i]};
    }
    *Native<unsigned char**>(0x10e6e6c) = tree_renderer; at32(tree_renderer, 0x804) = U(model_table); at32(tree_renderer, 8) = U(tree_items);
    at32(tree_renderer, 0xc) = U(tree_items + 16); at32(tree_renderer, 0x10) = U(tree_items + 4); at32(frame, -0x58) = U(camera);
    *reinterpret_cast<ShadowBand*>(tree_renderer + 0x57058) = {1 / (18000.f * 18000.f - 9000.f * 9000.f), -1.f / 3};
    Clear(); given.ebp = U(frame); stack({U(tree_items), U(tree_items + 4), 4}); Run(&GoldSortTrees, 0);
    CHECK(seen(Sort, {U(tree_items), U(tree_items + 4), 4}) && at32(tree_renderer, 0x10) == U(tree_items + 4));
    for (int i = 0; i < 4; ++i) CHECK(tree_items[i].bits >> 24 == (i & 1 ? 0u : 0x1fu));     // beyond the end: in no pass
    // Beside the longest band of the engine a tree's shadow has no end by it any more; with a shorter one it keeps it.
    CHECK(*shadow_slope == 0 && *shadow_start == 0);
    const float shorter = 1 / (13500.f * 13500.f - 9000.f * 9000.f); *reinterpret_cast<float*>(tree_renderer + 0x57058) = shorter;
    SortTrees(nullptr, frame, tree_items, tree_items); CHECK(*shadow_slope == shorter && *shadow_start == -1.f / 3);
    // The draws of the trees go through the table.
    for (auto& draw : tree_draws_original) draw.draw = reinterpret_cast<TreeBatch>(&FakeTreeDraw);
    for (const auto& draw : tree_draws) draw.draw(tree_renderer, tree_items, 1, 2, 3);
    CHECK(tree_times == 8 && tree_self == U(tree_renderer));
    // A far cell: the rock whose mesh its group has no room for comes as a single one.
    static unsigned char versions[24 * 8], version_owner[0x40], cells[80 * 8], place[0x20], far_cell[0x20], models_owner[0x40], rock[0x40];
    static const void* cell_list; static const void* nodes[2]; static uint32_t mesh_list[2]; static const void* level_list[4];
    cell_list = cells; *Native<const void**>(0x10e6fb0) = &cell_list; *Native<unsigned char**>(0x10e682c) = version_owner; *Native<unsigned char**>(0x10e6834) = models_owner;
    at32(version_owner, 0x34) = U(versions); at32(models_owner, 0x28) = U(nodes); nodes[1] = node; at32(node, 0xa4) = U(level_list);
    level_list[2] = mesh_list; mesh_list[0] = 1; mesh_list[1] = U(mesh); at32(place, 0) = 3; at32(far_cell, 0x10) = U(place);
    at32(cells, 3 * 80 + 8) = U(rock); at32(rock, 0x2c) = 1; *reinterpret_cast<float*>(rock + 0x1c) = 1.f; *reinterpret_cast<float*>(rock + 0x20) = 2.f; rock[0x30] = 1;
    at32(frame, -0xc) = U(camera); at32(frame, -8) = 0xcdcdcd01; called[Select].result = 0; *reinterpret_cast<float*>(node + 0xa8) = 1e9f; at32(renderer, 0x3c) = 0;
    const uint32_t singles = called[Rock].times;
    Clear(); given.ebp = U(frame); given.edx = U(renderer + 0x8268); given.eax = U(far_cell); stack({1}); Run(&GoldFarRocks, 4);
    CHECK(called[Rock].times == singles + 1 && Seen(Rock).ecx == U(node) && Seen(Rock).eax == U(camera) && seen(Rock, {U(renderer), U(rock), F(1.f), F(2.f), 1, 1}));
    at32(renderer + 0x8268, 0x5c) = 1; at32(renderer + 0x8268, 0x14) = U(mesh);                  // now the group has it
    Clear(); given.ebp = U(frame); given.edx = U(renderer + 0x8268); given.eax = U(far_cell); stack({1}); Run(&GoldFarRocks, 4);
    CHECK(called[Rock].times == singles + 2);                                    // the same version of the cell: nothing read again
    at32(versions, 3 * 24 + 0x14) = 9;
    Clear(); given.ebp = U(frame); given.edx = U(renderer + 0x8268); given.eax = U(far_cell); stack({1}); Run(&GoldFarRocks, 4);
    CHECK(called[Rock].times == singles + 2);
    // Its shadow: for the shadow maps only, by the mask of the cell in the frame, also when the cell is out of the picture.
    const float near_by = far_cell_near; far_cell_near = 0; at32(versions, 3 * 24 + 0x14) = 10; at32(frame, -8) = 0xcdcdcd3e; rocks->active = true;
    *reinterpret_cast<float*>(rock) = 1010.f; *reinterpret_cast<float*>(rock + 4) = 2000.f;
    Clear(); given.ebp = U(frame); given.edx = U(renderer + 0x8268); given.eax = U(far_cell); stack({0}); Run(&GoldFarRocks, 4);
    CHECK(called[Rock].times == singles + 3 && seen(Rock, {U(renderer), U(rock), F(1.f), F(2.f), 1, 0x3e}) && seen(Far, {0}));
    far_cell_near = near_by;

    // ---- Rock shading: material in EAX, level in ESI, zero in XMM0 ----
    static const void* textures[16], * parameters[32], * description[32], * effect[32], * material[64]; static int thing;
    for (int n = 6; n < 10; ++n) textures[n] = &thing;
    parameters[0x48 / 4] = parameters[0x38 / 4] = &thing; description[10] = parameters; effect[0x70 / 4] = description; material[10] = effect; material[11] = textures;
    const void** parts[] = {nullptr, &textures[6], &textures[7], &textures[8], &textures[9], &parameters[0x38 / 4], &parameters[0x48 / 4], &description[10], &effect[0x70 / 4], &material[10], &material[11]};
    for (const void** part : parts) for (uint32_t level = 0; level < 4; ++level) {
        const void* kept_part = part ? *part : nullptr; if (part) *part = nullptr;
        Clear(); given.eax = U(material); given.ecx = 7; given.esi = level; Run(&rock_shading::BranchHook, 0); if (part) *part = kept_part;
        CHECK(came.edx == (part ? level : 0) && came.eax == U(material) && came.ecx == 7 && came.esi == level && !came.xmm0 && came.xmm5 == given.xmm5);
    }
    for (uint32_t number : {0u, 5u, 0xab03u, 0x12345607u}) for (uint32_t level = 0; level < 4; ++level) {
        Clear(); given.eax = U(material); given.ecx = given.edx = number; stack({1, 2, 3, level}); Run(&rock_shading::LevelHook, 0, 2);
        CHECK(((came.edx | (came.ecx & 0xffffff00)) == (((number * 4 + (std::min)(level, 2u)) & 0x3f) | (number & 0xffffff00))));
        CHECK(*reinterpret_cast<const float*>(&material[23]) == static_cast<float>(level) && came.eax == U(material) && came.ecx == number);
    }

    std::printf("gold level of detail: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}

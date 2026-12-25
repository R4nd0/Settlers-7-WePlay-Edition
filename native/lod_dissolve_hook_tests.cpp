// The sites of the LOD dissolve on synthetic memory: guards, selection, calling conventions and the order of
// the draw state. Engine functions are replaced by small ones of our own; no engine code is executed.
#include "offline_bootstrap.cpp"
void ReportLocalStatus(const char*) {}
using namespace lod_sites;
#pragma optimize("", off)
static int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)

static void Jump(uintptr_t va, const void* to) {
    auto* at = Native<unsigned char*>(va);
    at[0] = 0xe9;
    const uint32_t relative = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(to) - reinterpret_cast<uintptr_t>(at) - 5);
    memcpy(at + 1, &relative, 4);
}
static int fake_level = 0, added = 0;
static HostBlock fake_block{sizeof(HostBlock), 1, 1, 0, 0, 0, 0, {}};
static Item fake_list[256];
static unsigned char fake_renderer[0x10500], fake_node[0x100], fake_combo[0x24], fake_camera[12];
static int fake_mesh[4];
static std::vector<uint32_t> seen_states;
static uint32_t select_ecx = 0;

int __fastcall FakeLevel(const void*, void*, float, float) { return fake_level; }
__declspec(naked) int __cdecl CallSelect(const void*, float, float) {
    __asm {
        push ebp
        mov ebp, esp
        push dword ptr [ebp+16]
        push dword ptr [ebp+12]
        mov ecx, [ebp+8]
        call SelectLodHook
        mov select_ecx, ecx
        pop ebp
        ret
    }
}
// Like the engine: ask for the fake_level, write one item for it and one into a fake_list that belongs to the object once.
void __fastcall FakeAdd(unsigned char* r, void*, unsigned char* c, const float*, uint32_t passes) {
    ++added;
    const int chosen = CallSelect(fake_node, 100.f * 100.f, 1.f);
    CHECK(select_ecx == reinterpret_cast<uintptr_t>(fake_node));
    if (chosen < 0) return;
    auto& count = *reinterpret_cast<uint32_t*>(r + 0x3fc);
    fake_list[count++] = {static_cast<uint32_t>(1000 + chosen), passes << 24 | 0x5a5a00 | 5, &fake_mesh[chosen], c};
    ++*reinterpret_cast<uint32_t*>(r + 0x10410);
}
void __fastcall FakeCollect(unsigned char* r, void*) {
    *reinterpret_cast<uint32_t*>(r + 0x3fc) = 0; *reinterpret_cast<uint32_t*>(r + 0x10410) = 0;
    AddComboHook(r, nullptr, fake_combo, reinterpret_cast<const float*>(fake_camera), 0x1f);
}
void __cdecl FakeDraw(Item** items, int count) { seen_states.push_back(uint32_t{fake_block.draw}); CHECK(count == 3 && items[0]); }
void __fastcall FakeTreeDraw(void* self, void*, const Item* item, uint32_t a, uint32_t b, uint32_t c) {
    seen_states.push_back(uint32_t{fake_block.draw}); CHECK(self == fake_renderer && item && a == 1 && b == 2 && c == 3);
}
static uint32_t esi_after, esp_before, esp_after;
static void CallBatch(Item** items) {
    void* draw = &FakeDraw;
    __asm {
        push esi
        mov esi, 100
        mov esp_before, esp
        push 3
        push items
        mov eax, draw
        call ModelBatchHook
        add esp, 8
        mov esp_after, esp
        mov esi_after, esi
        pop esi
    }
    CHECK(esi_after == 108 && esp_before == esp_after);
}
// The instanced call as it stands in the executable: MOV EAX,[EBP-5034] / ADD ESI,8 / ADD ESP,8 behind it.
#pragma warning(disable: 4731)                    // EBP is the engine's there, and is put back
static uint32_t eax_after;
static void CallInstanced(Item** items) {
    static unsigned char frame[0x5100];
    *reinterpret_cast<uint32_t*>(frame + 0x5080 - 0x5034) = 0x1234567;
    void* top = frame + 0x5080; void* draw = &FakeDraw; void* hook = &InstancedBatchHook;
    static unsigned char* code = nullptr;
    if (!code) {
        code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 64, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        const unsigned char body[] = {0xe8,0,0,0,0, 0xaf,0xff,0xff, 0x83,0xc6,0x08, 0x83,0xc4,0x08, 0xc3};
        memcpy(code, body, sizeof(body));
        const uint32_t relative = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hook) - reinterpret_cast<uintptr_t>(code) - 5);
        memcpy(code + 1, &relative, 4);
    }
    void* site = code; void* back = nullptr;
    __asm {
        push esi
        push ebp
        mov esi, 100
        mov esp_before, esp
        mov ecx, site
        mov eax, draw
        mov edx, items
        mov ebp, top
        push offset done
        push 3
        push edx
        jmp ecx
    done:
        mov esp_after, esp
        mov esi_after, esi
        mov eax_after, eax
        pop ebp
        pop esi
    }
    (void)back;
    CHECK(esi_after == 108 && esp_before == esp_after && eax_after == 0x1234567);
}
void* __fastcall FakeCreate(void* memory) { return memory; }
static int sorted = 0;
void __fastcall FakeSort(void*, void*, Item* begin, Item* end) { sorted = static_cast<int>(end - begin); }

int main() {
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory);
    // Original bytes of all sites.
    for (const auto& guard : lod_sites::Guards) memcpy(Native<void*>(guard.va), guard.bytes, guard.size);
    const uint32_t draws[] = {0x4fd100,0x94def0,0x94e1e0,0x94e4a0,0x94e0a0,0x94e360,0x94e710,0x94e640};
    *Native<uint32_t*>(0x115eaf0) = 0x4e1502f9; *Native<uint32_t*>(0x115eaf4) = 0x4e313402;   // as in the executable
    for (int i = 0; i < 8; ++i) Native<uint32_t*>(0x1120690)[i * 2] = static_cast<uint32_t>(image_base + draws[i] - PreferredBase);
    for (const auto& patch : Patches_) {
        auto* at = PatchAddress(patch);
        if (patch.pointer_slot) { const uint32_t value = OriginalPointer(patch); memcpy(at, &value, 4); }
        else memcpy(at, patch.original, 5);
        if (patch.replacement == static_cast<const void*>(&ModelBatchHook)) {
            const unsigned char before[] = {0x8b,0x80,0x90,0,0,0}, after[] = {0x83,0xc4,0x08,0x3b,0xf7};
            memcpy(at - 6, before, 6); memcpy(at + 5, after, 5);
        }
        if (patch.replacement == static_cast<const void*>(&InstancedBatchHook)) {
            const unsigned char before[] = {0x8b,0x80,0xa4,0,0,0}, after[] = {0xaf,0xff,0xff,0x83,0xc6,0x08,0x83,0xc4,0x08};
            memcpy(at - 6, before, 6); memcpy(at + 5, after, 9);
        }
    }
    std::vector<const Patch*> selected;
    SetEnvironmentVariableW(L"S7_LOD_DISSOLVE", nullptr);
    CHECK(Append(selected) && selected.empty());
    SetEnvironmentVariableW(L"S7_LOD_DISSOLVE", L"2"); CHECK(!Append(selected) && selected.empty());
    SetEnvironmentVariableW(L"S7_LOD_DISSOLVE", L"1");
    steam_history = true; CHECK(Append(selected) && selected.empty()); steam_history = false;
    auto refuses = [&](uintptr_t va) {
        auto* at = Native<unsigned char*>(va); *at ^= 1; selected.clear();
        CHECK(!Append(selected) && selected.empty()); *at ^= 1;
    };
    for (const auto& guard : lod_sites::Guards) for (unsigned i = 0; i < guard.size; ++i)
        if (guard.va + i != 0x94f0cf) refuses(guard.va + i);
    for (int i = 0; i < 8; ++i) refuses(0x1120690 + i * 8);
    refuses(0x115eaf0); refuses(0x115eaf4);
    refuses(0x8d7026 - 6); refuses(0x8f3e45 + 9);
    for (const uintptr_t va : {0x8d6fa9, 0x8d72a9}) for (int i : {-6, -5, -4, -3, -2, -1, 5, 6, 7, 8, 9, 10, 11, 12, 13}) refuses(va + i);
    SetEnvironmentVariableW(L"S7_LOD_DISSOLVE_MS", L"400");
    CHECK(Append(selected) && selected.size() == std::size(Patches_));
    for (const auto* patch : selected) CHECK(WritePatch(*patch, false));
    for (const auto* patch : selected) { CHECK(WritePatch(*patch, true));
        if (!patch->pointer_slot) CHECK(!memcmp(PatchAddress(*patch), patch->original, 5)); }

    CHECK(models->clock.period == Period && trees->clock.period == Period);
    models->clock.period = trees->clock.period = 0;                            // the cases below change at once

    // Room of the far groups: only the size the executable has is changed.
    static unsigned char fake_big[0x5a300];
    Jump(0x941fd0, &FakeCreate); Jump(0x96f170, &FakeCreate);
    auto room = [&](size_t offset) -> uint32_t& { return *reinterpret_cast<uint32_t*>(fake_big + offset); };
    room(0x52ffc) = 0x100000; room(0x5a278) = 0x200000;
    CHECK(CreateTreesHook(fake_big) == fake_big && room(0x52ffc) == 0x400000 && room(0x5a278) == 0x200000);
    CHECK(CreateRocksHook(fake_big) == fake_big && room(0x5a278) == 0x800000);
    room(0x52ffc) = 77; CHECK(CreateTreesHook(fake_big) == fake_big && room(0x52ffc) == 77 && !CreateTreesHook(nullptr));

    // Models.
    Jump(0x8c95f0, &FakeLevel); Jump(0x8d52a0, &FakeAdd); Jump(0x8d5990, &FakeCollect); Jump(0x8bda20, &FakeSort);
    *reinterpret_cast<Item**>(fake_renderer + 0x400) = fake_list;
    auto number = [&] { return *reinterpret_cast<uint32_t*>(fake_renderer + 0x3fc); };
    auto children = [&] { return *reinterpret_cast<uint32_t*>(fake_renderer + 0x10410); };
    CollectModelsHook(fake_renderer);
    CHECK(number() == 1 && fake_list[0].key == 1000 && !models->active);        // no host: the engine's fake_list
    host = &fake_block;
    CollectModelsHook(fake_renderer); CHECK(number() == 1 && fake_list[0].key == 1000 && added == 2);
    fake_level = 1; CollectModelsHook(fake_renderer);
    CHECK(number() == 2 && children() == 1 && added == 4);
    CHECK(fake_list[0].mesh == &fake_mesh[1] && fake_list[1].mesh == &fake_mesh[0] && fake_list[0].key != fake_list[1].key);
    CHECK((fake_list[0].bits & 0xff) == 0x85 && fake_list[0].bits >> 24 == 0x1f && fake_list[1].bits >> 24 == 0x1f);
    CHECK((fake_list[0].bits >> 16 & 255) == (fake_list[1].bits >> 8 & 255) && (fake_list[0].bits >> 8 & 255) == 0 && (fake_list[1].bits >> 16 & 255) == 64);
    Item* pair[2][3] = {{&fake_list[0], &fake_list[0], &fake_list[0]}, {&fake_list[1], &fake_list[1], &fake_list[1]}};
    Item plain{1000, 5, fake_mesh, fake_combo}; Item* whole[3] = {&plain, &plain, &plain};
    CallBatch(pair[0]); CHECK(fake_block.draw == 0); CallBatch(pair[1]); CallBatch(whole);
    CHECK(seen_states.size() == 3 && (seen_states[0] & 255) == 0 && seen_states[0] >> 8 == (seen_states[1] & 255) && seen_states[1] >> 8 == 64 && seen_states[2] == 0);
    CallInstanced(pair[0]); CHECK(fake_block.draw == 0); CallInstanced(whole);
    CHECK(seen_states.size() == 5 && seen_states[3] == seen_states[0] && seen_states[4] == 0);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1 && fake_list[0].key == 1001);
    // End of the range: the object leaves and comes back in time, alone.
    auto bits = [&](int shift) { return fake_list[0].bits >> shift & 255; };
    *reinterpret_cast<float*>(fake_node + 0xa8) = 90.f * 90.f;
    fake_level = -1; CollectModelsHook(fake_renderer);
    CHECK(number() == 1 && fake_list[0].mesh == &fake_mesh[1] && bits(8) >= 1 && bits(8) < 40 && bits(16) == 64);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 0);
    fake_level = 1; CollectModelsHook(fake_renderer);
    CHECK(number() == 1 && fake_list[0].mesh == &fake_mesh[1] && bits(8) == 0 && bits(16) >= 1 && bits(16) < 40);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1 && fake_list[0].key == 1001);
    fake_level = -1; *reinterpret_cast<float*>(fake_node + 0xa8) = 10.f * 10.f;   // far beyond: at once
    CollectModelsHook(fake_renderer); CHECK(number() == 0);
    fake_block.ready = 0; fake_level = 0; CollectModelsHook(fake_renderer); CHECK(number() == 1 && fake_list[0].key == 1000); fake_block.ready = 1;

    // Trees.
    alignas(16) unsigned char tree[0x40]{}; unsigned char speedtree[0x400]{}; const void* resource[2] = {speedtree, nullptr}; const void* resources[1] = {resource};
    *reinterpret_cast<float*>(tree + 0x28) = 1; const float eye[2] = {}; const float* stack[8] = {eye};
    void* self = fake_renderer; *Native<void**>(0x137a254) = self;
    *reinterpret_cast<const void***>(fake_renderer + 0x804) = resources;
    *reinterpret_cast<Item**>(fake_renderer + 8) = fake_list; *reinterpret_cast<Item**>(fake_renderer + 0xc) = fake_list + 256;
    auto sort = [&](uint32_t lod) {
        fake_list[0] = {1u << 24 | lod << 16, 1u << 24 | 84 << 8 | 0x33, nullptr, tree};
        *reinterpret_cast<Item**>(fake_renderer + 0x10) = fake_list + 1;
        SortTrees(nullptr, reinterpret_cast<const unsigned char*>(stack) + 0x1c, fake_list, fake_list + 1);
    };
    sort(0); CHECK(sorted == 1 && (fake_list[0].bits & 0xff) == 0);
    sort(1); CHECK(sorted == 2 && *reinterpret_cast<Item**>(fake_renderer + 0x10) == fake_list + 2 && fake_block.fading == 1);
    for (auto& draw : tree_draws_original) draw.draw = reinterpret_cast<TreeBatch>(&FakeTreeDraw);
    seen_states.clear();
    const Item plain_tree{1u << 24, 1u << 24, nullptr, tree};
    for (const auto* item : {static_cast<const Item*>(&fake_list[0]), static_cast<const Item*>(&fake_list[1]), &plain_tree}) {
        tree_draws[1].draw(fake_renderer, item, 1, 2, 3); CHECK(fake_block.draw == 0); }
    CHECK(seen_states.size() == 3 && (seen_states[0] & 255) == 0 && seen_states[0] >> 8 == (seen_states[1] & 255) && seen_states[1] >> 8 == 64 && seen_states[2] == 0);
    std::printf("%d lod-dissolve site checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

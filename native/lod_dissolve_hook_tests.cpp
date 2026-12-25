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
static int level = 0, added = 0;
static HostBlock fake_block{sizeof(HostBlock), 1, 1, 0, 0, 0, 0, {}};
static Item list[256];
static unsigned char renderer[0x10500], node[0x100], combo[0x24], camera[12];
static int mesh[4];
static std::vector<uint32_t> states;
static uint32_t select_ecx = 0;

int __fastcall FakeLevel(const void*, void*, float, float) { return level; }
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
// Like the engine: ask for the level, write one item for it and one into a list that belongs to the object once.
void __fastcall FakeAdd(unsigned char* r, void*, unsigned char* c, const float*, uint32_t passes) {
    ++added;
    const int chosen = CallSelect(node, 100.f * 100.f, 1.f);
    CHECK(select_ecx == reinterpret_cast<uintptr_t>(node));
    if (chosen < 0) return;
    auto& count = *reinterpret_cast<uint32_t*>(r + 0x3fc);
    list[count++] = {static_cast<uint32_t>(1000 + chosen), passes << 24 | 0x5a5a00 | 5, &mesh[chosen], c};
    ++*reinterpret_cast<uint32_t*>(r + 0x10410);
}
void __fastcall FakeCollect(unsigned char* r, void*) {
    *reinterpret_cast<uint32_t*>(r + 0x3fc) = 0; *reinterpret_cast<uint32_t*>(r + 0x10410) = 0;
    AddComboHook(r, nullptr, combo, reinterpret_cast<const float*>(camera), 0x1f);
}
void __cdecl FakeDraw(Item** items, int count) { states.push_back(uint32_t{fake_block.draw}); CHECK(count == 3 && items[0]); }
void __fastcall FakeTreeDraw(void* self, void*, const Item* item, uint32_t a, uint32_t b, uint32_t c) {
    states.push_back(uint32_t{fake_block.draw}); CHECK(self == renderer && item && a == 1 && b == 2 && c == 3);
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
static int sorted = 0;
void __fastcall FakeSort(void*, void*, Item* begin, Item* end) { sorted = static_cast<int>(end - begin); }

int main() {
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory);
    // Original bytes of all sites.
    for (const auto& guard : lod_sites::Guards) memcpy(Native<void*>(guard.va), guard.bytes, guard.size);
    const uint32_t draws[] = {0x4fd100,0x94def0,0x94e1e0,0x94e4a0,0x94e0a0,0x94e360,0x94e710,0x94e640};
    for (int i = 0; i < 8; ++i) Native<uint32_t*>(0x1120690)[i * 2] = static_cast<uint32_t>(image_base + draws[i] - PreferredBase);
    for (const auto& patch : Patches_) {
        auto* at = PatchAddress(patch);
        if (patch.pointer_slot) { const uint32_t value = OriginalPointer(patch); memcpy(at, &value, 4); }
        else memcpy(at, patch.original, 5);
        if (patch.replacement == static_cast<const void*>(&ModelBatchHook)) {
            const unsigned char before[] = {0x8b,0x80,0x90,0,0,0}, after[] = {0x83,0xc4,0x08,0x3b,0xf7};
            memcpy(at - 6, before, 6); memcpy(at + 5, after, 5);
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
    refuses(0x8d7026 - 6); refuses(0x8f3e45 + 9);
    SetEnvironmentVariableW(L"S7_LOD_DISSOLVE_MS", L"400");
    CHECK(Append(selected) && selected.size() == std::size(Patches_));
    for (const auto* patch : selected) CHECK(WritePatch(*patch, false));
    for (const auto* patch : selected) { CHECK(WritePatch(*patch, true));
        if (!patch->pointer_slot) CHECK(!memcmp(PatchAddress(*patch), patch->original, 5)); }

    // Models.
    Jump(0x8c95f0, &FakeLevel); Jump(0x8d52a0, &FakeAdd); Jump(0x8d5990, &FakeCollect); Jump(0x8bda20, &FakeSort);
    *reinterpret_cast<Item**>(renderer + 0x400) = list;
    auto number = [&] { return *reinterpret_cast<uint32_t*>(renderer + 0x3fc); };
    auto children = [&] { return *reinterpret_cast<uint32_t*>(renderer + 0x10410); };
    CollectModelsHook(renderer);
    CHECK(number() == 1 && list[0].key == 1000 && !models->active);        // no host: the engine's list
    host = &fake_block;
    CollectModelsHook(renderer); CHECK(number() == 1 && list[0].key == 1000 && added == 2);
    level = 1; CollectModelsHook(renderer);
    CHECK(number() == 2 && children() == 1 && added == 4);
    CHECK(list[0].mesh == &mesh[1] && list[1].mesh == &mesh[0] && list[0].key != list[1].key);
    CHECK((list[0].bits & 0xff) == 0x85 && list[0].bits >> 24 == 0x1f && list[1].bits >> 24 == 0x1f);
    CHECK((list[0].bits >> 16 & 255) == (list[1].bits >> 8 & 255) && (list[0].bits >> 8 & 255) == 0 && (list[1].bits >> 16 & 255) == 64);
    Item* pair[2][3] = {{&list[0], &list[0], &list[0]}, {&list[1], &list[1], &list[1]}};
    Item plain{1000, 5, mesh, combo}; Item* whole[3] = {&plain, &plain, &plain};
    CallBatch(pair[0]); CHECK(fake_block.draw == 0); CallBatch(pair[1]); CallBatch(whole);
    CHECK(states.size() == 3 && (states[0] & 255) == 0 && states[0] >> 8 == (states[1] & 255) && states[1] >> 8 == 64 && states[2] == 0);
    Sleep(420); CollectModelsHook(renderer); CHECK(number() == 1 && list[0].key == 1001);
    *reinterpret_cast<float*>(node + 0xa0) = 1; *reinterpret_cast<float*>(node + 0xa4) = 2; *reinterpret_cast<float*>(node + 0xa8) = 104.f * 104.f;
    CollectModelsHook(renderer);                                             // 100 of 104: within the last 8 %
    CHECK(number() == 1 && (list[0].bits & 0x80) && (list[0].bits >> 8 & 255) == 0 && (list[0].bits >> 16 & 255) == 30);
    *reinterpret_cast<float*>(node + 0xa8) = 100.f * 100.f; CollectModelsHook(renderer); CHECK(number() == 0);
    fake_block.ready = 0; level = 0; CollectModelsHook(renderer); CHECK(number() == 1 && list[0].key == 1000); fake_block.ready = 1;

    // Trees.
    alignas(16) unsigned char tree[0x40]{}; unsigned char speedtree[0x400]{}; const void* resource[2] = {speedtree, nullptr}; const void* resources[1] = {resource};
    *reinterpret_cast<float*>(tree + 0x28) = 1; const float eye[2] = {}; const float* stack[8] = {eye};
    void* self = renderer; *Native<void**>(0x137a254) = self;
    *reinterpret_cast<const void***>(renderer + 0x804) = resources;
    *reinterpret_cast<Item**>(renderer + 8) = list; *reinterpret_cast<Item**>(renderer + 0xc) = list + 256;
    auto sort = [&](uint32_t lod) {
        list[0] = {1u << 24 | lod << 16, 1u << 24 | 84 << 8 | 0x33, nullptr, tree};
        *reinterpret_cast<Item**>(renderer + 0x10) = list + 1;
        SortTrees(nullptr, reinterpret_cast<const unsigned char*>(stack) + 0x1c, list, list + 1);
    };
    sort(0); CHECK(sorted == 1 && (list[0].bits & 0xff) == 0);
    sort(1); CHECK(sorted == 2 && *reinterpret_cast<Item**>(renderer + 0x10) == list + 2 && fake_block.fading == 1);
    for (auto& draw : tree_draws_original) draw.draw = reinterpret_cast<TreeBatch>(&FakeTreeDraw);
    states.clear();
    const Item plain_tree{1u << 24, 1u << 24, nullptr, tree};
    for (const auto* item : {static_cast<const Item*>(&list[0]), static_cast<const Item*>(&list[1]), &plain_tree}) {
        tree_draws[1].draw(renderer, item, 1, 2, 3); CHECK(fake_block.draw == 0); }
    CHECK(states.size() == 3 && (states[0] & 255) == 0 && states[0] >> 8 == (states[1] & 255) && states[1] >> 8 == 64 && states[2] == 0);
    std::printf("%d lod-dissolve site checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

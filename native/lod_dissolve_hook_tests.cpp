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
static int fake_level = 0, fake_true_level = -2, added = 0;
static HostBlock fake_block{sizeof(HostBlock), 1, 1, 0, 0, 0, 0, {}};
static Item fake_list[256];
static unsigned char fake_renderer[0x57020], fake_node[0x100], fake_combo[0x24], fake_camera[12];
static int fake_mesh[4];
static std::vector<uint32_t> seen_states;
static uint32_t select_ecx = 0;

static float fake_border = 0, fake_end = 0;               // with a border the level follows the distance
int __fastcall FakeLevel(const void*, void*, float square, float) {
    if (fake_border) return square > fake_end * fake_end ? -1 : square > fake_border * fake_border;
    return fake_true_level != -2 && square < 1e6f ? fake_true_level : fake_level;
}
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
    (*reinterpret_cast<Item**>(r + 0x400))[count++] = {static_cast<uint32_t>(1000 + chosen), passes << 24 | 0x5a5a00 | 5, &fake_mesh[chosen], c};
    ++*reinterpret_cast<uint32_t*>(r + 0x10410);
}
void __fastcall FakeCollect(unsigned char* r, void*) {
    *reinterpret_cast<uint32_t*>(r + 0x3fc) = 0; *reinterpret_cast<uint32_t*>(r + 0x10410) = 0;
    AddComboHook(r, nullptr, fake_combo, reinterpret_cast<const float*>(fake_camera), 0x1f);
}
static uint32_t fake_limit = 0;
uint32_t __fastcall FakeReadLimit(void* file, void*, const char* section, const char* name, uint32_t otherwise) {
    CHECK(file && *section == 'a' && *name == 'b' && otherwise == 77);
    return fake_limit;
}
void __cdecl FakeDraw(Item** items, int count) { seen_states.push_back(uint32_t{fake_block.draw}); CHECK(count == 3 && items[0]); }
void __fastcall FakeTreeDraw(void* self, void*, const Item* item, uint32_t a, uint32_t b, uint32_t c) {
    seen_states.push_back(uint32_t{fake_block.draw}); CHECK(self == fake_renderer && item && a == 1 && b == 2 && c == 3);
}
static uint32_t edx_after, esi_after, esp_before, esp_after;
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
// `below`: where the engine's own load behind the call reads; `rest`: bytes of it that stay behind the hook.
static void CallInstanced(Item** items, void* hook = &InstancedBatchHook, uint32_t below = 0x5034, uint32_t rest = 3, bool in_edx = false) {
    static unsigned char frame[0x5100];
    *reinterpret_cast<uint32_t*>(frame + 0x5080 - below) = 0x1234567;
    void* top = frame + 0x5080; void* draw = &FakeDraw;
    unsigned char* code = nullptr;
    {
        code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 64, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        const unsigned char body[] = {0xe8,0,0,0,0, 0xaf,0xff,0xff, 0x83,0xc6,0x08, 0x83,0xc4,0x08, 0xc3};
        memcpy(code, body, sizeof(body));
        if (!rest) memmove(code + 5, code + 8, 7);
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
        mov edx_after, edx
        pop ebp
        pop esi
    }
    (void)back;
    VirtualFree(code, 0, MEM_RELEASE);
    CHECK(esi_after == 108 && esp_before == esp_after && (in_edx ? edx_after : eax_after) == 0x1234567);
}
void* __fastcall FakeCreate(void* memory) { return memory; }
static int sorted = 0;
void __fastcall FakeSort(void*, void*, Item* begin, Item* end) { sorted = static_cast<int>(end - begin); }

// Rocks and cliffs: small stand-ins for the engine's code around each site.
static unsigned char fake_rocks[0x5e2b0], fake_cliffs[0x200];
static int fake_place[2][4];
static uint32_t rock_calls = 0;
static bool far_check = false;
static float* fake_stone = nullptr;                      // a rock with a real distance, single or in a far cell
static const unsigned char* fake_far_cell = nullptr;
int __cdecl CallFarRocks(void*, const void*, uint32_t, const void*);
static uint32_t fake_meshes[3][2] = {{100, 0x21}, {101, 0x22}, {102, 0x23}};
static const void* fake_levels[4];                       // count, then the lists of the levels
static const void* fake_lists[2][2] = {{reinterpret_cast<void*>(1), fake_meshes[0]}, {reinterpret_cast<void*>(1), fake_meshes[1]}};
__declspec(naked) int __cdecl CallSelectRock(const void*, float, float) {
    __asm {
        push ebp
        mov ebp, esp
        push dword ptr [ebp+16]
        push dword ptr [ebp+12]
        mov ecx, [ebp+8]
        call SelectRockHook
        mov select_ecx, ecx
        pop ebp
        ret
    }
}
void __fastcall FakeAddRock(unsigned char* self, void*, const void* node, const float* place, const float* camera, float scale, float size, int flag, uint32_t passes) {
    ++rock_calls;
    CHECK(node == fake_node && camera == reinterpret_cast<const float*>(fake_camera) && scale == 1.f && size == 2.f && flag == 1 && passes == (!far_check ? 0x1fu : passes & 1 ? 1u : 0x3eu));
    const float away = fake_stone ? place[0] - camera[0] : 100.f;
    const int level = CallSelectRock(node, away * away, scale);
    if (level < 0) return;
    auto& count = *reinterpret_cast<uint32_t*>(self + 0x3c);
    (*reinterpret_cast<Item**>(self + 0x38))[count] = {fake_meshes[level][0], (passes & 1 ? 0x1fu : passes) << 24 | count << 8 | fake_meshes[level][1], fake_meshes[level], place};
    ++count;
}
void __fastcall FakeCollectRocks(unsigned char* self, void*) {
    *reinterpret_cast<uint32_t*>(self + 0x3c) = 0;
    if (fake_far_cell) { CallFarRocks(self + 0x8268, fake_far_cell, 1, fake_camera); return; }
    if (fake_stone) { AddRockHook(self, nullptr, fake_node, fake_stone, reinterpret_cast<const float*>(fake_camera), 1.f, 2.f, 1, 0x1f); return; }
    AddRockHook(self, nullptr, fake_node, reinterpret_cast<const float*>(fake_place[0]), reinterpret_cast<const float*>(fake_camera), 1.f, 2.f, 1, 0x1f);
}
// A far cell: the engine's stack with the two arguments on top and the camera's place at +34.
static uint32_t far_entries = 0, far_passes = 0, far_mask = 0xcdcdcd01;
void __fastcall FakeAddFar(unsigned char*, void*, const unsigned char*, uint32_t passes) { ++far_entries; far_passes = passes; }
__declspec(naked) int __cdecl CallFarRocks(void*, const void*, uint32_t, const void*) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 38h
        mov eax, [ebp+20]
        mov [esp+34h], eax
        mov eax, far_mask
        mov [esp+0ch], eax
        push dword ptr [ebp+16]
        push dword ptr [ebp+12]
        mov ecx, [ebp+8]
        call FarRocksHook
        lea eax, [ebp-38h]
        sub eax, esp
        mov esp, ebp
        pop ebp
        ret
    }
}
// The engine's stack at the level choice: +10 renderer, +14 passes, +1c owner, +24 levels.
static uint32_t cliff_frame[12];
__declspec(naked) int __cdecl CallSelectCliff() {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        push edi
        sub esp, 30h
        mov ecx, 12
        lea esi, cliff_frame
        mov edi, esp
        rep movsd
        push 3f800000h
        push 461c4000h
        lea ecx, fake_node
        call SelectCliffHook
        mov select_ecx, ecx
        add esp, 30h
        pop edi
        pop esi
        pop ebp
        ret
    }
}
void __fastcall FakeCollectCliffs(unsigned char* self, void*) {
    auto& last = *reinterpret_cast<Item**>(self + 0x1a0);
    last = fake_list;
    cliff_frame[4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(self)); cliff_frame[5] = 0xabcdef1f;
    cliff_frame[7] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fake_place[1])); cliff_frame[9] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fake_levels));
    const int level = CallSelectCliff();
    CHECK(select_ecx == reinterpret_cast<uintptr_t>(fake_node));
    if (level >= 0) *last++ = {fake_meshes[level][0], 0x1f5a5a00u | fake_meshes[level][1], fake_meshes[level], fake_place[1]};
    SortCliffsHook(nullptr, nullptr, fake_list, last);
}
static void CallRockBatch(Item** items) {
    void* draw = &FakeDraw;
    __asm {
        push esi
        mov esp_before, esp
        push 3
        push items
        mov eax, draw
        call RockBatchHook
        mov esp_after, esp
        mov esp, esp_before
        pop esi
    }
    CHECK(esp_before == esp_after);
    uint32_t loaded[2] = {0, 0x1234};
    __asm {
        push esi
        lea esi, loaded
        mov esp_before, esp
        push 3
        push items
        mov eax, draw
        call LargeRockBatchHook
        add esp, 8
        mov esp_after, esp
        mov esp, esp_before
        mov eax_after, eax
        pop esi
    }
    CHECK(esp_before == esp_after && eax_after == 0x1234);
}
// One batch as in the engine: a byte is left over behind the call, which must not be executed.
static uint32_t cliff_mesh, cliff_item, cliff_state;
__declspec(naked) void __cdecl CallCliffBatch(Item**, uint32_t) {
    __asm {
        push ebp
        mov ebp, esp
        push esi
        mov esi, [ebp+8]
        mov ecx, [ebp+12]
        call CliffBatchHook
        _emit 0cch
        mov cliff_mesh, esi
        mov cliff_item, eax
        mov eax, fake_block.draw
        mov cliff_state, eax
        pop esi
        pop ebp
        ret
    }
}
__declspec(naked) void DoneBody() {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 34h
        push ebx
        push esi
        push edi
        xor ebx, ebx
        xor esi, esi
        xor edi, edi
        mov eax, 77h
        call CliffsDoneHook
        int 3
    }
}
__declspec(naked) int __cdecl CallCliffsDone() {
    __asm {
        push ebx
        push esi
        push edi
        mov ebx, 11h
        mov esi, 22h
        mov edi, 33h
        push 7
        push 8
        call DoneBody
        cmp ebx, 11h
        jne wrong
        cmp esi, 22h
        jne wrong
        cmp edi, 33h
        je right
    wrong:
        xor eax, eax
    right:
        pop edi
        pop esi
        pop ebx
        ret
    }
}

// With an argument: the same on the Steam addresses and original bytes.
int main(int arguments, char**) {
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory); steam_history = arguments > 1;
    // Original bytes of all sites.
    for (const auto& guard : lod_sites::Guards) memcpy(Native<void*>(guard.va), guard.bytes, guard.size);
    const auto profile = static_cast<uint32_t>(NativeVA(0x4c0e10));
    for (const uintptr_t va : {0x972157, 0x9721ec}) memcpy(Native<unsigned char*>(va) + 1, &profile, 4);
    const uintptr_t draws[] = {0x4fd100,0x94def0,0x94e1e0,0x94e4a0,0x94e0a0,0x94e360,0x94e710,0x94e640};
    *Native<uint32_t*>(0x115eaf0) = 0x4e1502f9; *Native<uint32_t*>(0x115eaf4) = 0x4e313402;   // as in the executable
    *Native<uint32_t*>(0x115eafc) = 0x4ea58579; *Native<uint32_t*>(0x115e8f8) = 0x41e49249;
    for (int i = 0; i < 8; ++i) Native<uint32_t*>(0x1120690)[i * 2] = static_cast<uint32_t>(NativeVA(draws[i]));
    for (const auto& patch : Patches_) {
        auto* at = PatchAddress(patch);
        if (patch.pointer_slot) { const uint32_t value = OriginalPointer(patch); memcpy(at, &value, 4); }
        else memcpy(at, OriginalBytes(patch), patch.raw_length ? patch.raw_length : 5);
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
    auto refuses = [&](uintptr_t va, int offset = 0) {
        auto* at = Native<unsigned char*>(va) + offset; *at ^= 1; selected.clear();
        CHECK(!Append(selected) && selected.empty()); *at ^= 1;
    };
    for (const auto& guard : lod_sites::Guards) for (unsigned i = 0; i < guard.size; ++i)
        if (guard.va + i != 0x94f0cf) refuses(guard.va, i);
    for (int i = 0; i < 8; ++i) refuses(0x1120690, i * 8);
    refuses(0x115eaf0); refuses(0x115eaf4); *Native<float*>(0x115e8f8) = 30.f; selected.clear(); CHECK(!Append(selected)); *Native<uint32_t*>(0x115e8f8) = 0x41e49249; *Native<float*>(0x115eafc) = 1e9f; selected.clear(); CHECK(!Append(selected)); *Native<float*>(0x115eafc) = GroupRockSquare;
    refuses(0x8d7026, -6); refuses(0x8f3e45, 9); refuses(0x972157, 1); refuses(0x9721ec, 4);
    for (const uintptr_t va : {0x8d6fa9, 0x8d72a9}) for (int i : {-6, -5, -4, -3, -2, -1, 5, 6, 7, 8, 9, 10, 11, 12, 13}) refuses(va, i);
    SetEnvironmentVariableW(L"S7_LOD_DISSOLVE_MS", L"400");
    CHECK(Append(selected) && selected.size() == std::size(Patches_));
    for (const auto* patch : selected) CHECK(WritePatch(*patch, false));
    for (const auto* patch : selected) { CHECK(WritePatch(*patch, true));
        if (!patch->pointer_slot) CHECK(!memcmp(PatchAddress(*patch), OriginalBytes(*patch), patch->raw_length ? patch->raw_length : 5)); }

    CHECK(models->clock.period == Period && trees->clock.period == Period && rocks->clock.period == Period && cliffs->clock.period == Period);
    for (Clock* clock : {&models->clock, &trees->clock, &rocks->clock, &cliffs->clock}) clock->period = 0;    // the cases below change at once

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
    CHECK(number() == 1 && model_items[0].key == 1000 && !models->active);        // no host: the engine's list
    host = &fake_block;
    CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1000 && added == 2);
    fake_level = 1; CollectModelsHook(fake_renderer);
    CHECK(number() == 2 && children() == 1 && added == 4);
    CHECK(model_items[0].mesh == &fake_mesh[1] && model_items[1].mesh == &fake_mesh[0] && model_items[0].key != model_items[1].key);
    CHECK((model_items[0].bits & 0xff) == 0x85 && model_items[0].bits >> 24 == 0x1f && model_items[1].bits >> 24 == 0x1f);
    CHECK((model_items[0].bits >> 16 & 255) == (model_items[1].bits >> 8 & 255) && (model_items[0].bits >> 8 & 255) == 0 && (model_items[1].bits >> 16 & 255) == 64);
    Item* pair[2][3] = {{&model_items[0], &model_items[0], &model_items[0]}, {&model_items[1], &model_items[1], &model_items[1]}};
    Item plain{1000, 5, fake_mesh, fake_combo}; Item* whole[3] = {&plain, &plain, &plain};
    CallBatch(pair[0]); CHECK(fake_block.draw == 0); CallBatch(pair[1]); CallBatch(whole);
    CHECK(seen_states.size() == 3 && (seen_states[0] & 255) == 0 && seen_states[0] >> 8 == (seen_states[1] & 255) && seen_states[1] >> 8 == 64 && seen_states[2] == 0);
    CallInstanced(pair[0]); CHECK(fake_block.draw == 0); CallInstanced(whole);
    {
        const auto mark = seen_states.size(); const uint32_t range = seen_states[mark - 2];
        CallInstanced(pair[0], &InstancedPassHook, 0x5030); CallInstanced(whole, &InstancedPassHook, 0x5030);
        CallInstanced(pair[0], &InstancedNearHook, 0xc, 0, true); CallInstanced(whole, &InstancedNearHook, 0xc, 0, true);
        CallInstanced(pair[0], &InstancedMovingHook, 0x1c, 0); CallInstanced(whole, &InstancedMovingHook, 0x1c, 0);
        CHECK(range && seen_states.size() == mark + 6 && fake_block.draw == 0);
        for (size_t i = 0; i < 6; ++i) CHECK(seen_states[mark + i] == (i % 2 ? 0 : range));
        seen_states.resize(mark);
    }
    CHECK(seen_states.size() == 5 && seen_states[3] == seen_states[0] && seen_states[4] == 0);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1001);
    // End of the range: the object leaves and comes back in time, alone.
    auto bits = [&](int shift) { return model_items[0].bits >> shift & 255; };
    *reinterpret_cast<float*>(fake_node + 0xa8) = 90.f * 90.f;
    fake_level = -1; CollectModelsHook(fake_renderer);
    CHECK(number() == 1 && model_items[0].mesh == &fake_mesh[1] && bits(8) >= 1 && bits(8) < 40 && bits(16) == 64);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 0);
    fake_level = 1; CollectModelsHook(fake_renderer);
    CHECK(number() == 1 && model_items[0].mesh == &fake_mesh[1] && bits(8) == 0 && bits(16) >= 1 && bits(16) < 40);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1001);
    fake_level = -1; *reinterpret_cast<float*>(fake_node + 0xa8) = 10.f * 10.f;   // far beyond: at once
    CollectModelsHook(fake_renderer); CHECK(number() == 0);
    fake_block.ready = 0; fake_level = 0; CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1000); fake_block.ready = 1;

    // End of the cells of a kind: gone before the engine leaves out the cell, whatever the object's own range is.
    static unsigned char fake_view[0x300];
    auto limit = [&](size_t kind) -> uint32_t& { return *reinterpret_cast<uint32_t*>(fake_view + 0x228 + kind * 4); };
    auto* rings = Native<float*>(0x1120a70);
    rings[2] = 50.f; rings[3] = 105.f; rings[4] = 200.f; rings[31] = 1000.f;
    CHECK(CellEnd(Characters) == (std::numeric_limits<float>::max)());
    *Native<unsigned char**>(0x13799c0) = fake_view;
    CHECK(CellEnd(Characters) == (std::numeric_limits<float>::max)());
    limit(Characters) = 33; CHECK(CellEnd(Characters) == (std::numeric_limits<float>::max)());
    limit(Characters) = 32; CHECK(CellEnd(Characters) == 1000.f * BeforeCells);
    limit(Buildings) = 5; limit(Doodads) = 5; limit(Characters) = 4;
    fake_level = 0; *reinterpret_cast<float*>(fake_node + 0xa8) = 1e12f;
    for (int group : {0, 2, 3}) { fake_combo[0x18] = static_cast<unsigned char>(group); Sleep(420); CollectModelsHook(fake_renderer); Sleep(420);
        CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1000); }
    fake_combo[0x18] = 1; CollectModelsHook(fake_renderer);                          // 100 away, characters end at 96.6
    CHECK(number() == 1 && model_items[0].mesh == &fake_mesh[0] && bits(8) >= 1 && bits(8) < 40 && bits(16) == 64);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 0);
    limit(Characters) = 3; CollectModelsHook(fake_renderer); CHECK(number() == 0);    // far beyond
    limit(Characters) = 5; CollectModelsHook(fake_renderer); CollectModelsHook(fake_renderer); CHECK(number() == 1);
    Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1000);
    // The four lists: the distance of the ring before, EDX (the counter of the loop) stays.
    unsigned char* ring_distance = Native<unsigned char*>(0x8c97d0); const auto table = reinterpret_cast<uint32_t>(rings);
    ring_distance[0] = 0xd9; ring_distance[1] = 0x04; ring_distance[2] = 0x8d; memcpy(ring_distance + 3, &table, 4); ring_distance[7] = 0xc3;
    rings[0] = 7.f; rings[1] = 9.f;
    for (uint32_t ring : {0u, 1u, 2u, 3u, 5u}) {
        float distance = 0; uint32_t kept = 0;
        __asm {
            mov ecx, ring
            mov edx, 1234h
            call ListRingHook
            fstp distance
            mov kept, edx
        }
        CHECK(distance == rings[ring ? ring - 1 : 0] && kept == 0x1234);
    }
    *Native<unsigned char**>(0x13799c0) = nullptr; fake_combo[0x18] = 0;

    // About 3 pixels: size over distance, never larger than on a screen of 1080 lines.
    CHECK(std::fabs(std::sqrt(TinySquare(1080)) * 1080 / PictureHeight - 3) < 1e-3f && TinySquare(600) == TinySquare(1080));
    CHECK(std::fabs(TinySquare(2160) * 4 / TinySquare(1080) - 1) < 1e-3f && tiny > 0 && tiny <= TinySquare(1080));
    fake_combo[0x18] = 0; *reinterpret_cast<float*>(fake_node + 0xa8) = 90.f * 90.f;
    for (float size : {.01f, 50.f}) {                                                // 100 away
        *reinterpret_cast<float*>(fake_node + 0xa0) = size * size;
        fake_level = 0; CollectModelsHook(fake_renderer); Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1);
        fake_level = 1; CollectModelsHook(fake_renderer); CHECK(number() == (size < 1 ? 1u : 2u));
        Sleep(420); CollectModelsHook(fake_renderer); CHECK(number() == 1 && model_items[0].key == 1001);
    }
    // The record of the laboratory: what is in the list, and how much of it is in the picture.
    static Record fake_record; record = &fake_record;
    CollectModelsHook(fake_renderer); RecordFrame(5); model_items[0].bits &= 0xfeffffffu; CountModels(fake_renderer); RecordFrame(6);
    CHECK(fake_record.frames == 2 && fake_record.ring[0].models == 1 && fake_record.ring[0].seen == 1 && fake_record.ring[0].trees == 5);
    CHECK(fake_record.ring[1].frame == 1 && fake_record.ring[1].seen == 0 && fake_record.ring[1].trees == 6);
    CHECK(models_collected == 2); record = nullptr;
    engine_cells = true; Jump(0x4ebf20, &FakeReadLimit); fake_limit = 28;
    CHECK((ReadLimitHook<28, 31>(fake_view, nullptr, "a", "b", 77)) == 28); engine_cells = false;

    // Limits of the cells as they are read from the game's settings.
    Jump(0x4ebf20, &FakeReadLimit);
    for (uint32_t limit_read : {19u, 20u, 21u, 28u, 31u}) {
        fake_limit = limit_read;
        CHECK((ReadLimitHook<28, 31>(fake_view, nullptr, "a", "b", 77)) == (limit_read == 28 ? 31 : limit_read));
        CHECK((ReadLimitHook<20, 21>(fake_view, nullptr, "a", "b", 77)) == (limit_read == 20 ? 21 : limit_read));
    }

    // Single rocks.
    fake_level = 0; *reinterpret_cast<float*>(fake_node + 0xa8) = 1e12f;
    Jump(0x971380, &FakeAddRock); Jump(0x971670, &FakeCollectRocks); Jump(0x96e540, &FakeCollectCliffs);
    *reinterpret_cast<Item**>(fake_rocks + 0x38) = fake_list;
    auto stones = [&] { return *reinterpret_cast<uint32_t*>(fake_rocks + 0x3c); };
    auto rock_range = [&](int i) { return rocks->marks.Get(rock_items[i]); };
    auto cliff_range = [&](int i) { return cliffs->marks.Get(fake_list[i]); };
    CollectRocksHook(fake_rocks); CHECK(stones() == 1 && rock_items[0].key == 100 && rock_calls == 1 && !rock_range(0));
    CHECK(rock_shadow == WideRockShadow); fake_block.ready = 0; CollectRocksHook(fake_rocks); CHECK(rock_shadow == RockShadow); fake_block.ready = 1; CollectRocksHook(fake_rocks); rock_calls = 1;
    {   // the shadow of a tree ends later than its model, but only with the longest band of the engine
        auto band = [](float from, float to) { return ShadowBand{1 / (to * to - from * from), -from * from / (to * to - from * from)}; };
        CHECK(LongShadows(band(9000, 18000)) && !LongShadows(band(9000, 13500)) && !LongShadows(band(6000, 9000)) && !LongShadows({}));
        uint32_t last = Levels, end = Levels;
        for (float d = 9000; d < 24000; d += 20) {                               // never more than an eighth at once, none at the end
            const uint32_t now = LongShadowLeft(d * d), own = ShortShadowLeft(shadow_band, d * d);
            CHECK(now <= last && last - now <= 8 && (now == 0) == (d >= ShadowTo));
            CHECK(own <= end && end - own <= 8 && (own == 0) == (d >= 18000)); last = now; end = own;
        }
        CHECK(LongShadowLeft(16900.f * 16900.f) == Levels && ShortShadowLeft(shadow_band, 15000.f * 15000.f) == Levels);
    }
    {   // the shadow of a rock gets thinner in four steps before it ends
        const float end = 2.f * rock_shadow; uint32_t last = Levels;
        for (int n = 0; n <= 100; ++n) {
            const float d = end * (.75f + n * .0024f); const uint32_t left = ShadowLeft(d * d, 2.f);
            CHECK(left <= last && left && (d >= end * .8f || left == Levels)); last = left;
        }
        CHECK(last == Levels / 5 && ShadowLeft(end * end * 1.01f, 2.f) == Levels);
        const Item saved[3] = {rock_items[0], rock_items[1], rock_items[2]}; auto& count = *reinterpret_cast<uint32_t*>(fake_rocks + 0x3c); const uint32_t had = count;
        const float here[3] = {}; float there[3] = {end * .99f, 0, 0};
        auto thin = [&](uint32_t bits) { rock_items[0] = {5, bits, fake_meshes[0], nullptr}; count = 1; ThinShadow(fake_rocks, 0, here, there, 2.f); };
        thin(0x3f000712u);
        CHECK(count == 2 && rock_items[0].bits == 0x01000712u && rock_items[0].key == 5 && rock_items[1].bits == 0x3e000712u);
        CHECK(rocks->marks.Get(rock_items[1]) == Range(0, Levels / 5) && rocks->marks.Get(rock_items[0]) == Whole && rock_items[1].mesh == fake_meshes[0]);
        thin(0x41000712u); CHECK(count == 1 && rock_items[0].bits == 0x41000712u);
        there[0] = end * .5f; thin(0x3f000712u); CHECK(count == 1 && rock_items[0].bits == 0x3f000712u);
        std::copy(saved, saved + 3, rock_items); count = had; rocks->marks.Reset();
    }
    fake_level = 1; CollectRocksHook(fake_rocks);
    CHECK(stones() == 2 && rock_calls == 3 && rock_items[0].mesh == fake_meshes[1] && rock_items[1].mesh == fake_meshes[0]);
    CHECK((rock_items[0].bits & 0xffffff) == 0x22 && (rock_items[1].bits & 0xffffff) == 0x121 && rock_items[0].key != rock_items[1].key);   // matrix number untouched
    CHECK((rock_range(0) & 255) == 0 && rock_range(0) >> 8 == (rock_range(1) & 255) && rock_range(1) >> 8 == 64);
    Item foreign = rock_items[0]; foreign.mesh = fake_meshes[2]; CHECK(!rocks->marks.Get(foreign));
    seen_states.clear();
    Item* stone_batch[3] = {&rock_items[1], &rock_items[1], &rock_items[1]}; CallRockBatch(stone_batch); CallRockBatch(whole);
    CHECK(seen_states.size() == 4 && seen_states[0] && seen_states[0] == seen_states[1] && !seen_states[2] && !seen_states[3] && !fake_block.draw);
    Sleep(420); CollectRocksHook(fake_rocks); CHECK(stones() == 1 && rock_items[0].key == 101);
    fake_level = -1; CollectRocksHook(fake_rocks); CHECK(stones() == 1 && rock_range(0) >> 8 == 64);
    fake_block.ready = 0; CollectRocksHook(fake_rocks); CHECK(stones() == 0);
    fake_level = 0; CollectRocksHook(fake_rocks); CHECK(stones() == 1 && rock_items[0].key == 100); fake_block.ready = 1;

    // Rocks of far cells: what their group has no kind for is added singly.
    {
        static unsigned char big[0x8268 + 256 * GroupBytes], node[0x100], cell[0x20], versions[8 * 24], view[0x40], heads[8 * 80], stones_[3][0x40];
        static uint32_t where[8] = {5, 0, 0, 0, 0, 6, 9, 0}, mesh_a[2] = {1, 0xa0}, mesh_b[2] = {1, 0xb0}, none[1] = {0};
        static const void* levels[5] = {reinterpret_cast<void*>(3), nullptr, mesh_a, mesh_b, none};
        static const void* models_[2] = {fake_node, node};
        static const void* first_cell = heads;
        auto word = [](unsigned char* at, size_t offset) -> uint32_t& { return *reinterpret_cast<uint32_t*>(at + offset); };
        auto address = [](const void* at) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(at)); };
        auto* group = big + 0x8268 + (2 * 16 + 1) * GroupBytes;
        word(big, 0x38) = address(fake_list); word(cell, 0x10) = address(where);
        *Native<const void**>(0x1379ef8) = &first_cell; *Native<const void**>(0x13799d0) = view; *Native<const void**>(0x13799d8) = view;
        word(view, 0x2c) = address(versions); word(view, 0x28) = address(models_);
        word(heads, 5 * 80 + 8) = address(stones_[0]); word(versions, 5 * 24 + 0x14) = 3;
        const uint32_t old_levels = word(fake_node, 0x9c);
        word(fake_node, 0x9c) = address(levels);
        for (int i = 0; i < 3; ++i) {
            *reinterpret_cast<float*>(stones_[i] + 0x1c) = 1.f; *reinterpret_cast<float*>(stones_[i] + 0x20) = 2.f;
            stones_[i][0x30] = 1; word(stones_[i], 0x34) = i < 2 ? address(stones_[i + 1]) : 0;
        }
        Jump(0x984610, &FakeAddFar); fake_level = 0;
        auto run = [&](uint32_t passes) { word(big, 0x3c) = 0; far_rocks = 0; far_entries = 0; return CallFarRocks(big + 0x8268, cell, passes, fake_camera); };
        far_check = true;
        CHECK(run(0) == 0 && far_entries == 1 && !far_rocks);                    // out of the picture
        CHECK(run(1) == 0 && far_entries == 1 && far_passes == 1 && far_rocks == 3 && word(big, 0x3c) == 3);   // group not made yet
        word(group, 0x5c) = 2; word(group, 0x14) = 0x77; word(group, 0x18) = 0xa0; word(group, 0x8) = 7u << 16;
        CHECK(run(1) == 0 && far_entries == 1 && !far_rocks);                    // its kind is in the group
        fake_level = 1; CHECK(run(1) == 0 && !far_rocks);                        // nothing new: not looked at again
        // By its true distance it would be gone or of another level: it takes the level of the group, whole, without the budget.
        word(versions, 5 * 24 + 0x14) = 40; fake_true_level = -1;
        CHECK(run(1) == 0 && far_rocks == 3 && word(big, 0x3c) == 3 && fake_list[0].mesh == fake_meshes[1] && !rock_range(0) && !rocks->phase);
        fake_true_level = -2;
        word(versions, 5 * 24 + 0x14) = 4; CHECK(run(1) == 0 && far_rocks == 3); // the cell has changed: another kind
        word(big, 0x3c) = FarRockLimit; far_rocks = far_left_out = 0; CallFarRocks(big + 0x8268, cell, 1, fake_camera); CHECK(!far_rocks && far_left_out == 3);
        word(group, 0x5c) = 40; word(group, 0x14 + 18 * 4) = 0xb0; CHECK(run(1) == 0 && far_rocks == 3);       // 18 at most
        {   // under three pixels: left out, and looked at again when the camera is nearer
            const float size = *reinterpret_cast<float*>(fake_node + 0xa0), place = *reinterpret_cast<float*>(stones_[1]);
            *reinterpret_cast<float*>(fake_node + 0xa0) = 100.f * 100.f; *reinterpret_cast<float*>(stones_[1]) = 60000.f;
            CHECK(run(1) == 0 && far_rocks == 2);
            *reinterpret_cast<float*>(stones_[1]) = place; CHECK(run(1) == 0 && far_rocks == 3);
            *reinterpret_cast<float*>(fake_node + 0xa0) = size;
        }
        fake_level = 2; word(group, 0x5c) = 2; ForgetFarCells(); CHECK(run(1) == 0 && !far_rocks); fake_level = -1; ForgetFarCells(); CHECK(run(1) == 0 && !far_rocks);
        // A new map may have the same numbers: when the engine makes all groups anew, nothing of the old one is used.
        fake_level = 1; ForgetFarCells(); CHECK(run(1) == 0 && far_rocks == 3); far_check = false; fake_rocks[0x5e2a4] = 1; CollectRocksHook(fake_rocks); fake_rocks[0x5e2a4] = 0; far_check = true; CHECK(far_cells[5].rocks.empty() && !far_cells[5].first);
        {   // the shadows of a far cell: single items for the shadow maps only, also out of the picture
            fake_level = 1; word(group, 0x5c) = 2; far_mask = 0xcdcdcd3f;
            ForgetFarCells(); CHECK(run(0) == 0 && word(big, 0x3c) == 0 && far_cells[5].shadows.empty());    // too small for a shadow that far away
            const float near_by = far_cell_near; far_cell_near = 0; ForgetFarCells();
            const bool active = rocks->active; rocks->active = true;
            CHECK(run(0) == 0 && word(big, 0x3c) == 3 && !far_rocks && far_entries == 1 && !rocks->phase);
            for (int i = 0; i < 3; ++i) CHECK(!(fake_list[i].bits & 0xc1000000u) && (fake_list[i].bits & ShadowPasses));
            CHECK(run(1) == 0 && word(big, 0x3c) == 3u + far_rocks);
            fake_level = -1; ForgetFarCells(); CHECK(run(0) == 0 && word(big, 0x3c) == 0); fake_level = 1; ForgetFarCells();
            const float saved = rock_shadow; rock_shadow = 1.f;                 // the first stone beyond the end of its shadow
            float& x = *reinterpret_cast<float*>(stones_[0]); const float was = x; x += 100.f;
            CHECK(run(0) == 0 && word(big, 0x3c) == 2); x = was; rock_shadow = saved;
            word(big, 0x3c) = FarRockLimit; CallFarRocks(big + 0x8268, cell, 0, fake_camera); CHECK(word(big, 0x3c) == FarRockLimit);
            far_mask = 0xcdcdcd01; CHECK(run(0) == 0 && word(big, 0x3c) == 0); far_cell_near = near_by; ForgetFarCells(); rocks->active = active;
        }
        {   // From single to group and back, at every step of the detail setting (it moves the border of the level, not that of the group).
            auto* own = fake_rocks + 0x8268 + (2 * 16 + 1) * GroupBytes;
            word(own, 0x5c) = 2; word(own, 0x14) = 0xa0; word(own, 0x18) = 0xb0;
            const uint32_t next = word(stones_[0], 0x34); word(stones_[0], 0x34) = 0;
            const float was = *reinterpret_cast<float*>(stones_[0]);
            fake_stone = reinterpret_cast<float*>(stones_[0]); *reinterpret_cast<float*>(fake_node + 0xa0) = 1e6f;       // not one of a few pixels
            auto frame = [&](float distance, bool far_away) {
                *fake_stone = reinterpret_cast<const float*>(fake_camera)[0] + distance; ++word(versions, 5 * 24 + 0x14);
                far_check = far_away; fake_far_cell = far_away ? cell : nullptr; CollectRocksHook(fake_rocks); return word(fake_rocks, 0x3c);
            };
            auto still = [&](float distance, bool far_away) { frame(distance, far_away); Sleep(420); return frame(distance, far_away); };
            for (const float end : {1e6f, 36000.f}) for (const float step : {1.f, 1.5f, 2.f, 2.5f, 3.f, 5.f}) {
                fake_border = 11000 * step; fake_end = end; *reinterpret_cast<float*>(fake_node + 0xa8) = end * end;
                const int fine = 20000 > fake_border, coarse = GroupRockSquare > end * end ? -1 : GroupRockSquare > fake_border * fake_border;
                const uint32_t left = coarse >= 0;                            // single rocks once the group's form is reached
                Sleep(1100);                                                  // nothing is known any more
                CHECK(frame(20000, false) == 1 && rock_items[0].mesh == fake_meshes[fine] && !rock_range(0));
                CHECK(still(30900, false) == 1 && !rock_range(0));            // not yet the group's form
                const int before = 30900 > fake_border;
                CHECK(frame(31500, false) == (coarse >= 0 && coarse != before ? 2u : 1u) && (coarse == before) == !rock_range(0));
                CHECK(still(31500, false) == left && (!left || rock_items[0].mesh == fake_meshes[coarse] && !rock_range(0)));
                CHECK(frame(35500, true) == 0);                               // the group shows the same
                CHECK(frame(34500, false) == left && (!left || rock_items[0].mesh == fake_meshes[coarse] && !rock_range(0)));
                // A leap of the camera over the border: what was shown dissolves above the group.
                CHECK(still(20000, false) == 1 && rock_items[0].mesh == fake_meshes[fine] && !rock_range(0));
                CHECK(frame(36000, true) == (coarse != fine ? 1u : 0u));
                if (coarse != fine) {
                    CHECK(rock_items[0].mesh == fake_meshes[fine] && rock_range(0) >> 8 == 64 && (rock_range(0) & 0xff));
                    Sleep(200); CHECK(frame(36000, true) == 1 && (rock_range(0) & 0xff) > 16);
                }
                CHECK(still(36000, true) == 0);
                // And back: it begins with the form of the group.
                CHECK(frame(20000, false) == (coarse >= 0 && coarse != fine ? 2u : 1u) && (coarse == fine) == !rock_range(0));
                CHECK(still(20000, false) == 1 && rock_items[0].mesh == fake_meshes[fine] && !rock_range(0));
                CHECK(frame(46000, true) == 0 && frame(20000, false) == 1);  // far from the border nobody follows it
                if (coarse != fine) {                                         // switched off: the engine's own hard change
                    fake_block.ready = 0;
                    CHECK(frame(34500, false) == 1 && rock_items[0].mesh == fake_meshes[34500 > fake_border] && frame(35500, true) == 0);
                    CHECK(frame(20000, false) == 1 && !rock_range(0)); fake_block.ready = 1;
                }
            }
            *reinterpret_cast<float*>(fake_node + 0xa0) = 50.f * 50.f; *reinterpret_cast<float*>(fake_node + 0xa8) = 1e12f; fake_border = 0; fake_stone = nullptr; fake_far_cell = nullptr; far_check = true;
            *reinterpret_cast<float*>(stones_[0]) = was; word(stones_[0], 0x34) = next; ForgetFarCells();
        }
        where[0] = 5000; fake_level = 1; CHECK(run(1) == 0 && !far_rocks);
        far_check = false; fake_level = 0; word(fake_node, 0x9c) = old_levels;
    }

    // Cliffs.
    fake_levels[0] = reinterpret_cast<void*>(2); fake_levels[2] = fake_lists[0]; fake_levels[3] = fake_lists[1];
    auto& cliffs_end = *reinterpret_cast<Item**>(fake_cliffs + 0x1a0);
    auto& cliffs_room = *reinterpret_cast<Item**>(fake_cliffs + 0x1a4);
    cliffs_room = fake_list + 256;
    limit(5) = 3;                                                                    // the engine never ends a cliff with its cell
    fake_level = 0; CollectCliffsHook(fake_cliffs); CHECK(cliffs_end == fake_list + 1 && sorted == 1 && fake_list[0].key == 100);
    fake_level = 1; CollectCliffsHook(fake_cliffs);
    CHECK(cliffs_end == fake_list + 2 && sorted == 2 && fake_list[0].mesh == fake_meshes[1] && fake_list[1].mesh == fake_meshes[0]);
    CHECK(fake_list[1].owner == fake_place[1] && fake_list[1].bits == 0x1f000021u && (fake_list[0].bits & 0xff) == 0x22);
    CHECK(cliff_range(0) && cliff_range(0) >> 8 == (cliff_range(1) & 255) && cliff_range(1) >> 8 == 64);
    Item* row[3] = {&fake_list[1], &plain, &fake_list[0]};
    CallCliffBatch(row, 0); CHECK(cliff_state == cliff_range(1) && cliff_mesh == reinterpret_cast<uintptr_t>(fake_meshes[0]) && cliff_item == reinterpret_cast<uintptr_t>(&fake_list[1]));
    CallCliffBatch(row, 1); CHECK(cliff_state == 0);
    CallCliffBatch(row, 2); CHECK(cliff_state && fake_block.draw); CHECK(CallCliffsDone() == 0x77 && fake_block.draw == 0);
    cliffs_room = fake_list + 1; CollectCliffsHook(fake_cliffs); CHECK(cliffs_end == fake_list + 1); cliffs_room = fake_list + 256;   // list full
    Sleep(420); CollectCliffsHook(fake_cliffs); CHECK(cliffs_end == fake_list + 1 && fake_list[0].key == 101);
    fake_level = -1; CollectCliffsHook(fake_cliffs); CHECK(cliffs_end == fake_list + 1 && cliff_range(0) >> 8 == 64);
    fake_block.ready = 0; fake_level = 0; CollectCliffsHook(fake_cliffs); CHECK(cliffs_end == fake_list + 1 && fake_list[0].key == 100); fake_block.ready = 1;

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

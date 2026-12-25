// Sites of the LOD dissolve (docs/REMASTER-LOD.md) in the Ubisoft History image. Render lists only: no
// simulation, picking, save or transport state is read for a decision or written.
// The engine collects models in a job of its own thread pool and trees on the render thread; the two halves
// below share nothing that is written. The draw state is written on the render thread, after both.

namespace lod_sites {
using namespace ::lod_dissolve;
constexpr uint32_t ModelTag = 0xD1000000u;        // top byte of a tagged model item's sort key, with bit 7 behind it
constexpr uint32_t Period = 100;                   // ms between the frames in which changes begin: few ranges, large batches
constexpr float TreeEnd = .2f;                     // share of the range in which trees leave
// Beyond 25000 the engine draws ready-made groups of cards per map cell, without the trees that end before
// 27262.5. Those have to be gone when their cell changes over; a cell measures its own distance.
constexpr float GroupEnd = 27262.5f, BeforeGroups = 23500.f;
uint32_t duration = 400;
HostBlock idle_block{sizeof(HostBlock), 1, 0, 0, 0, 0, 0, {}};
HostBlock* volatile host = &idle_block;           // never null; the idle block swallows writes

uint32_t Now() {
    LARGE_INTEGER count{}, frequency{};
    QueryPerformanceCounter(&count); QueryPerformanceFrequency(&frequency);
    return static_cast<uint32_t>(count.QuadPart / frequency.QuadPart * 1000 + count.QuadPart % frequency.QuadPart * 1000 / frequency.QuadPart);
}
// One look per frame until the host is there. The host stays loaded for the life of the process.
bool HostReady() {
    if (host == &idle_block) {
        const HMODULE module = GetModuleHandleW(L"WePlayOn12SpatialLab.dll");
        const auto get = module ? reinterpret_cast<HostBlock*(__cdecl*)()>(GetProcAddress(module, "WePlayLodDissolveState")) : nullptr;
        HostBlock* block = get ? get() : nullptr;
        if (!block || block->size < sizeof(HostBlock) || block->version != 1) return false;
        block->native_ready = 1;
        host = block;
    }
    return host->ready != 0;
}

// ---- Models (buildings, props, people, animals, carts) ----
using Collect = void(__thiscall*)(void*);
using AddCombo = void(__thiscall*)(unsigned char*, unsigned char*, const float*, uint32_t);
using SelectLod = int(__thiscall*)(const unsigned char*, float, float);
struct Models {
    Table<ModelEntry> table{1u << 14};
    Keys keys;
    Clock clock;
    Budget budget;
    bool active = false;
    // The object in work. phase 1: the engine's own pass, 2: the extra pass for the old version.
    const unsigned char* combo = nullptr;
    int phase = 0, forced = -1;
    bool chosen = false;
    ModelDraw draw{};
};
Models* models = nullptr;

// Level for the object in work. ECX is the engine's level node and stays the same.
int __fastcall ChooseModelLevel(const unsigned char* node, void*, float square, float scale) {
    const int wanted = Native<SelectLod>(0x8c95f0)(node, square, scale);
    auto& m = *models;
    if (!m.phase) return wanted;
    if (m.phase == 2) return m.forced;
    // Beyond the end of its range an object is "gone". That is a version like the others, so it leaves and comes back
    // in time, not over a distance: nothing stays half dissolved under a resting camera. Far beyond nobody has to know.
    if (wanted < 0 && square > *reinterpret_cast<const float*>(node + 0xa8) * scale * scale * 2.25f) return wanted;
    bool fresh = false;
    auto* entry = m.table.Get(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(m.combo)), m.clock.frame, fresh);
    if (!entry) return wanted;
    m.draw = Draw(Choose(*entry, fresh, node, wanted < 0 ? Gone : wanted, m.clock, duration, m.budget));
    m.chosen = true;
    return m.draw.first;
}
__declspec(naked) void SelectLodHook() {
    __asm {
        push ecx
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call ChooseModelLevel
        pop ecx
        ret 8
    }
}

uint32_t& Count(unsigned char* renderer, size_t offset) { return *reinterpret_cast<uint32_t*>(renderer + offset); }
void TagModels(unsigned char* renderer, uint32_t from, uint32_t to, uint32_t lo, uint32_t hi) {
    auto* items = *reinterpret_cast<Item**>(renderer + 0x400);
    for (uint32_t i = from; i < to; ++i) {
        items[i].key = ModelTag | models->keys.Get(items[i].mesh, lo | hi << 8, models->clock.frame, ~0u);
        items[i].bits = (items[i].bits & 0xff00007fu) | 0x80u | lo << 8 | hi << 16;
    }
}
void __fastcall AddComboHook(unsigned char* renderer, void*, unsigned char* combo, const float* camera, uint32_t passes) {
    const auto add = Native<AddCombo>(0x8d52a0);
    auto& m = *models;
    if (!m.active) { add(renderer, combo, camera, passes); return; }
    const uint32_t before = Count(renderer, 0x3fc);
    m.combo = combo; m.chosen = false; m.phase = 1;
    add(renderer, combo, camera, passes);
    m.phase = 0;
    const uint32_t middle = Count(renderer, 0x3fc);
    if (!m.chosen || middle == before) return;
    if (!m.draw.lo && m.draw.hi >= Levels) return;
    TagModels(renderer, before, middle, m.draw.lo, m.draw.hi);
    if (m.draw.second < 0) return;
    // Everything but the main list belongs to the object once, not to its version.
    constexpr size_t once[] = {0x10408,0x10410,0x10418,0x10420,0x10428,0x10430,0x10438,0x10448};
    uint32_t saved[std::size(once)];
    for (size_t i = 0; i < std::size(once); ++i) saved[i] = Count(renderer, once[i]);
    m.forced = m.draw.second; m.phase = 2;
    add(renderer, combo, camera, passes);
    m.phase = 0;
    for (size_t i = 0; i < std::size(once); ++i) Count(renderer, once[i]) = saved[i];
    TagModels(renderer, middle, Count(renderer, 0x3fc), m.draw.hi, Levels);
}
void __fastcall CollectModelsHook(void* renderer) {
    auto& m = *models;
    m.active = HostReady();
    m.clock.Next(Now()); m.budget.Reset(); m.keys.Reset();
    Native<Collect>(0x8d5990)(renderer);
}

using ModelBatch = void(__cdecl*)(Item**, int);
void __cdecl DrawModelBatch(Item** items, int count, ModelBatch draw) {
    const uint32_t bits = items[0]->bits;
    if (!(bits & 0x80) || items[0]->key >> 24 != ModelTag >> 24) { draw(items, count); return; }
    HostBlock* block = host;
    block->draw = Range(bits >> 8 & 0xff, bits >> 16 & 0xff);
    draw(items, count);
    block->draw = Whole;
}
// Replaces CALL EAX / ADD ESI,8. The two arguments stay for the engine's own ADD ESP,8.
__declspec(naked) void ModelBatchHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawModelBatch
        add esp, 0ch
        add esi, 8
        ret
    }
}

// The same for the engine's instanced call (batches from 8 on). It replaces CALL EAX and the first three bytes of
// MOV EAX,[EBP-5034]; the hook does the load and returns behind it.
__declspec(naked) void InstancedBatchHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawModelBatch
        add esp, 0ch
        add dword ptr [esp], 3
        mov eax, dword ptr [ebp-5034h]
        ret
    }
}

// ---- Room for the groups of far cells ----
// Beyond 25000 trees are drawn from one buffer per map, which the engine divides evenly among the 4 x 4 cell blocks:
// 1 MiB / 24 bytes / 196 blocks = 222 trees. What a block has beyond that it leaves out, by a random number made of the
// position, so a wood lost up to a quarter of its trees when its cell changed over. Rocks have a buffer of their own.
// The sizes are read later, when the device makes the buffers; the engine's own limit is 2048 objects a block.
using Create = unsigned char*(__thiscall*)(void*);
constexpr size_t TreeRoom = 0x52ffc, RockRoom = 0x5a278;
constexpr uint32_t TreeBytes = 0x100000, RockBytes = 0x200000, MoreTreeBytes = 4u << 20, MoreRockBytes = 8u << 20;
unsigned char* MoreRoom(unsigned char* renderer, size_t offset, uint32_t from, uint32_t to) {
    if (renderer) { auto& bytes = *reinterpret_cast<uint32_t*>(renderer + offset); if (bytes == from) bytes = to; }
    return renderer;
}
unsigned char* __fastcall CreateTreesHook(void* memory) { return MoreRoom(Native<Create>(0x941fd0)(memory), TreeRoom, TreeBytes, MoreTreeBytes); }
unsigned char* __fastcall CreateRocksHook(void* memory) { return MoreRoom(Native<Create>(0x96f170)(memory), RockRoom, RockBytes, MoreRockBytes); }

// ---- Trees ----
using SortItems = void(__thiscall*)(void*, Item*, Item*);
using TreeBatch = void(__thiscall*)(void*, const Item*, uint32_t, uint32_t, uint32_t);
struct TreeDraw { TreeBatch draw; uint32_t name; };
TreeDraw tree_draws[8]{}, tree_draws_original[8]{};
Trees* trees = nullptr;

// `frame` is the stack frame of the engine's collection; 0x1c below it is the camera position it used.
void __fastcall SortTrees(void* self, const unsigned char* frame, Item* begin, Item* end) {
    auto* renderer = *Native<unsigned char**>(0x137a254);
    auto& t = *trees;
    if (HostReady() && renderer && *reinterpret_cast<Item**>(renderer + 8) == begin && *reinterpret_cast<Item**>(renderer + 0x10) == end) {
        t.clock.Next(Now());
        const auto* const* models_of = *reinterpret_cast<const unsigned char* const* const**>(renderer + 0x804);
        const auto* camera = *reinterpret_cast<const float* const*>(frame - 0x1c);
        const auto room = static_cast<uint32_t>(*reinterpret_cast<Item**>(renderer + 0xc) - begin);
        const uint32_t count = t.Frame(begin, static_cast<uint32_t>(end - begin), room, duration, [&](const void* owner) {
            const auto* tree = static_cast<const float*>(owner);
            const auto* const* model = models_of[reinterpret_cast<const uint32_t*>(tree)[8]];
            // size squared, smallest size squared with an end, end squared
            const unsigned char* range = model[0] ? model[0] + 0x398
                : *reinterpret_cast<const unsigned char* const*>(model[1] + 0x28) + 0xa0;
            const auto* limits = reinterpret_cast<const float*>(range);
            const float scale = tree[10], x = tree[0] - camera[0], y = tree[1] - camera[1], square = x * x + y * y;
            TreeFacts facts{model, Levels};
            if (limits[0] * scale * scale < limits[1]) {
                float last = std::sqrt(limits[2]) * scale;
                if (last > BeforeGroups && last < GroupEnd) last = BeforeGroups;
                const float full = last * (1 - TreeEnd);
                if (square > full * full) facts.end = EndCoverage(std::sqrt(square), last, TreeEnd);
            }
            return facts;
        });
        end = begin + count;
        *reinterpret_cast<Item**>(renderer + 0x10) = end;
        host->fading = t.budget.used + models->budget.used;
        host->dropped = t.budget.waiting + models->budget.waiting;
    }
    Native<SortItems>(0x8bda20)(self, begin, end);
}
__declspec(naked) void SortTreesHook() { __asm { mov edx, ebp } __asm { jmp SortTrees } }
template<uint32_t KindIndex> void __fastcall TreeBatchHook(void* self, void*, const Item* item, uint32_t first, uint32_t count, uint32_t pass) {
    const uint32_t range = TreeRange(item->bits & 0xff);
    HostBlock* block = host;
    if (range) block->draw = range;
    tree_draws_original[KindIndex].draw(self, item, first, count, pass);
    if (range) block->draw = Whole;
}

// ---- Sites ----
const Patch Patches_[] = {
    {0x8bdb88, {0xe8,0x03,0x7e,0x01,0x00}, &CollectModelsHook},
    {0x8d5894, {0xe8,0x07,0xfa,0xff,0xff}, &AddComboHook},
    {0x8d53e3, {0xe8,0x08,0x42,0xff,0xff}, &SelectLodHook},
    {0x94c20e, {0xe8,0x0d,0x18,0xf7,0xff}, &SortTreesHook},
    {0x941f65, {0xe8,0x66,0x00,0x00,0x00}, &CreateTreesHook},
    {0x96f0cf, {0xe8,0x9c,0x00,0x00,0x00}, &CreateRocksHook},
    {0x94f0cf, {0x90,0x06,0x12,0x01}, tree_draws, true},
    // Model batches: colour, shadow map, depth and the two passes over near and moving things.
    {0x8d7026, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8d731a, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8d786a, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8d7b4a, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8f3985, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8f3c34, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8f3e45, {0xff,0xd0,0x83,0xc6,0x08}, &ModelBatchHook},
    {0x8d6fa9, {0xff,0xd0,0x8b,0x85,0xcc}, &InstancedBatchHook},                // colour and shadow map, 8 and more
    {0x8d72a9, {0xff,0xd0,0x8b,0x85,0xcc}, &InstancedBatchHook},
};
struct Guard { uintptr_t va; unsigned char size, bytes[12]; };
const Guard Guards[] = {
    {0x8c95f0, 9, {0x55,0x8b,0xec,0x51,0xf3,0x0f,0x10,0x55,0x0c}},          // level choice: distance squared, scale
    {0x8d52a0, 11, {0x55,0x8b,0xec,0x83,0xec,0x38,0x53,0x56,0x8b,0xf1,0x57}}, // one object into the lists
    {0x8d5450, 10, {0x81,0xbe,0xfc,0x03,0x00,0x00,0x00,0x20,0x00,0x00}},     // main list and its limit
    {0x8d5990, 11, {0x55,0x8b,0xec,0x83,0xec,0x24,0x53,0x56,0x57,0x8b,0xf9}},
    {0x8bda20, 9, {0x55,0x8b,0xec,0x83,0xec,0x0c,0x89,0x4d,0xf4}},
    {0x94c206, 8, {0xff,0x73,0x10,0x8b,0xce,0xff,0x73,0x08}},                // list of the trees
    {0x94f0cc, 3, {0x8b,0x04,0xc5}}, {0x94f0d3, 1, {0x53}}, {0x94f0dd, 6, {0xff,0xd0,0x8b,0x54,0x24,0x10}},
    {0x94aca0, 5, {0xf3,0x0f,0x5c,0x58,0x04}},                                // distance on the ground, from the camera
    {0x94c1f3, 3, {0x8b,0x75,0xcc}}, {0x94ac8b, 3, {0x8b,0x75,0xe4}},
    {0x94adc8, 8, {0xf3,0x0f,0x59,0x80,0xa0,0x03,0x00,0x00}},                 // end, sizes and kind of a tree's model
    {0x94add5, 8, {0xf3,0x0f,0x10,0x80,0x9c,0x03,0x00,0x00}}, {0x94ac60, 8, {0x8b,0x10,0x8b,0x40,0x04,0x89,0x55,0xf0}},
    {0x8c9617, 8, {0xf3,0x0f,0x10,0x89,0xa0,0x00,0x00,0x00}}, {0x8c961f, 8, {0xf3,0x0f,0x10,0x81,0xa4,0x00,0x00,0x00}},
    {0x942956, 10, {0xc7,0x83,0xf8,0x2f,0x05,0x00,0x18,0x00,0x00,0x00}}, {0x942960, 10, {0xc7,0x83,0xfc,0x2f,0x05,0x00,0x00,0x00,0x10,0x00}},
    {0x96f4a2, 10, {0xc7,0x86,0x74,0xa2,0x05,0x00,0x1c,0x00,0x00,0x00}}, {0x96f4ac, 10, {0xc7,0x86,0x78,0xa2,0x05,0x00,0x00,0x00,0x20,0x00}},
    {0x94b6b1, 2, {0xd9,0x05}}, {0x94c26e, 4, {0xf3,0x0f,0x10,0x1d}},          // the two distances of the card groups
    {0x94b6e0, 9, {0x8b,0x4e,0x20,0x8b,0x83,0x04,0x08,0x00,0x00}},           // model table and number of a tree
};
bool SitesMatch() {
    for (const auto& guard : Guards) if (memcmp(Native<const void*>(guard.va), guard.bytes, guard.size)) return false;
    // Each batch call: the function in EAX comes from the mesh, two arguments are removed after it.
    for (const auto& patch : Patches_) {
        if (patch.replacement == static_cast<const void*>(&InstancedBatchHook)) {
            const auto* at = Native<const unsigned char*>(patch.va);
            const unsigned char head[] = {0x8b,0x80,0xa4,0x00,0x00,0x00}, rest[] = {0xaf,0xff,0xff,0x83,0xc6,0x08,0x83,0xc4,0x08};
            if (memcmp(at - 6, head, sizeof(head)) || memcmp(at + 5, rest, sizeof(rest))) return false;
        }
        if (patch.replacement != static_cast<const void*>(&ModelBatchHook)) continue;
        const auto* at = Native<const unsigned char*>(patch.va);
        const unsigned char tail[] = {0x83,0xc4,0x08,0x3b,0xf7};
        if (at[-6] != 0x8b || at[-5] != 0x80 || at[-3] || at[-2] || at[-1] || memcmp(at + 5, tail, sizeof(tail))) return false;
    }
    if (*Native<const float*>(0x115eaf0) != 6.25e8f || *Native<const float*>(0x115eaf4) != GroupEnd * GroupEnd) return false;
    const uint32_t draws[] = {0x4fd100,0x94def0,0x94e1e0,0x94e4a0,0x94e0a0,0x94e360,0x94e710,0x94e640};
    const auto* table = Native<const uint32_t*>(0x1120690);
    for (size_t i = 0; i < std::size(draws); ++i)
        if (table[i * 2] != static_cast<uint32_t>(image_base + draws[i] - PreferredBase)) return false;
    return true;
}
template<uint32_t... Index> void FillTreeDraws(std::integer_sequence<uint32_t, Index...>) {
    ((tree_draws[Index] = {reinterpret_cast<TreeBatch>(&TreeBatchHook<Index>), tree_draws_original[Index].name}), ...);
}

// S7_LOD_DISSOLVE=1 selects the sites. The Steam image is not mapped: there the game stays original.
bool Append(std::vector<const Patch*>& selected) {
    bool wanted = false;
    if (!VisualFlag(L"S7_LOD_DISSOLVE", wanted)) { SetError(InvalidConfiguration); return false; }
    if (!wanted) return true;
    if (steam_history) { ReportLocalStatus("local-lod-dissolve-unavailable"); return true; }
    if (!SitesMatch()) { SetError(ChangedCallsite); return false; }
    wchar_t text[6]{};
    const DWORD length = GetEnvironmentVariableW(L"S7_LOD_DISSOLVE_MS", text, 6);   // laboratory only
    if (length > 0 && length < 6) { const int value = _wtoi(text); if (value >= 50 && value <= 60000) duration = value; }
    if (!models) models = new Models;
    if (!trees) trees = new Trees;
    models->clock.period = trees->clock.period = Period;
    memcpy(tree_draws_original, Native<const void*>(0x1120690), sizeof(tree_draws_original));
    FillTreeDraws(std::make_integer_sequence<uint32_t, 8>{});
    for (const auto& patch : Patches_) selected.push_back(&patch);
    return true;
}
}

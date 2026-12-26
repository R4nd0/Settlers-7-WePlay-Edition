// Sites of the LOD dissolve (docs/REMASTER-LOD.md) in the two History images (addresses of the Ubisoft one, Steam: steam_lod.h). Render lists only: no
// simulation, picking, save or transport state is read for a decision or written.
// The engine collects models in a job of its own thread pool and trees on the render thread; the two halves
// below share nothing that is written. The draw state is written on the render thread, after both.

#pragma comment(lib, "user32.lib")
namespace lod_sites {
using namespace ::lod_dissolve;
constexpr uint32_t ModelTag = 0xD1000000u;        // top byte of a tagged model item's sort key, with bit 7 behind it
constexpr uint32_t Period = 100;                   // ms between the frames in which changes begin: few ranges, large batches
constexpr float TreeEnd = .2f;                     // share of the range in which trees leave
// Beyond 25000 the engine draws ready-made groups of cards per map cell, without the trees that end before
// 27262.5. Those have to be gone when their cell changes over; a cell measures its own distance.
constexpr float GroupEnd = 27262.5f, BeforeGroups = 23500.f;
uint32_t duration = 400;
// Where the two engine builds keep the same thing at another place: the level node of a model (list of its levels,
// size and end squared), the versions of the map's cells, the camera in the frame of the collection of the trees.
#ifndef S7_GOLD_STARTUP
constexpr size_t NodeLevels = 0x9c, NodeSize = 0xa0, NodeEnd = 0xa8, CellVersions = 0x2c, TreeCamera = 0x1c, TreeBand = 0x57010, NearSize = 0xf98;
#else
constexpr size_t NodeLevels = 0xa4, NodeSize = 0xa8, NodeEnd = 0xb0, CellVersions = 0x34, TreeCamera = 0x58, TreeBand = 0x57058, NearSize = 0xfe0;
#endif
// Squared size over distance of an object about 3 pixels high. The game's camera shows 1.155 of the distance over the
// height of the picture. The screen can only be higher than the window, which makes the limit smaller.
constexpr float TinyPixels = 3.f, PictureHeight = 1.155f;
float tiny = 0;
float TinySquare(int height) { const float part = TinyPixels * PictureHeight / static_cast<float>((std::max)(height, 1080)); return part * part; }
// Laboratory: what the render thread is about to draw, frame by frame, for a reader outside.
struct Count4 { uint32_t frame, models, seen, trees; };
struct Record { uint32_t size, frames; Count4 ring[4096]; volatile uint32_t rocks_off, rocks;               // rare rocks of far cells
    volatile uint32_t collect, draw, thread_collect, thread_draw, few, few_rocks, many, many_rocks, shadow, items, left_out, all, no_far_shadows, far_shadows; };   // time of all rocks in units of 1024 cycles, batches
Record* record = nullptr;
// Counted in the job that has filled the list: the trees are sorted at the same time, on another thread.
volatile uint32_t models_listed = 0, models_seen = 0, models_collected = 0;
bool engine_cells = false;                                                      // laboratory: limits of the cells as they were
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
// One list of objects that choose their level with the engine's function at 0x8C95F0.
struct Chooser {
    Table<ModelEntry> table;
    Clock clock;
    Budget budget;
    bool active = false;
    // The object in work. phase 1: the engine's own pass, 2: the extra pass for the old version.
    const unsigned char* combo = nullptr;
    int phase = 0, forced = -1;
    bool chosen = false;
    ModelDraw draw{};
    explicit Chooser(uint32_t size) : table(size) {}
    void Next() { active = HostReady(); clock.Next(Now()); budget.Reset(); }
};
struct Models : Chooser { Keys keys; float cells[4]{}; Models() : Chooser(1u << 14) {} };
Models* models = nullptr;

// Every kind of thing ends at a ring of map cells (Display.ini, Culling): the engine leaves out a cell as a whole
// when its nearest point lies beyond the ring before. Things have to be gone a little earlier, each at its own distance.
constexpr float BeforeCells = .92f;
enum CellKind : size_t { Buildings, Doodads, Characters, TreeCells };
float CellEnd(CellKind kind) {
    const auto* view = *Engine<const unsigned char* const*, 0x13799c0>();
    const uint32_t limit = view ? *reinterpret_cast<const uint32_t*>(view + 0x228 + kind * 4) : 0;
    if (!limit || limit > 32) return (std::numeric_limits<float>::max)();
    return Engine<const float*, 0x1120a70>()[limit - 1] * BeforeCells;
}
float Square(float value) { return value < 1e18f ? value * value : (std::numeric_limits<float>::max)(); }

// Ready-made groups of trees and rocks and the pictures on the ground have no end of their own that could be moved to
// their cells' end. Their cells last longer instead: trees and rocks as long as buildings (1,784 m, about the length of
// the largest map), streets one ring more, behind the end of the fade in their pixel programs (250 m).
// Small things and people get one ring more as well (1,272 to 1,528 m, 216 to 248 m), so that their dissolve does not
// take away what the original shows: at 92 % of the old ring trees of the map had gone 100 m too early.
using ReadLimit = uint32_t(__thiscall*)(void*, const char*, const char*, uint32_t);
template<uint32_t Original, uint32_t Wanted>
uint32_t __fastcall ReadLimitHook(void* file, void*, const char* section, const char* name, uint32_t otherwise) {
    const uint32_t limit = Engine<ReadLimit, 0x4ebf20>()(file, section, name, otherwise);
    return limit == Original && !engine_cells ? Wanted : limit;                                  // another value was chosen by somebody
}

// Level for the object in work. ECX is the engine's level node and stays the same.
int ChooseLevel(Chooser& m, const unsigned char* node, float square, float scale, float cells = (std::numeric_limits<float>::max)()) {
    if (record && record->all) return Engine<SelectLod, 0x8c95f0>()(node, 1.f, scale);           // laboratory: everything, as if it were near
    int wanted = Engine<SelectLod, 0x8c95f0>()(node, square, scale);
    if (!m.phase) return wanted;
    if (m.phase == 2) return m.forced;
    // Beyond the end of its range an object is "gone". That is a version like the others, so it leaves and comes back
    // in time, not over a distance: nothing stays half dissolved under a resting camera. Far beyond nobody has to know.
    if (square > cells) wanted = -1;
    if (wanted < 0 && square > (std::min)(*reinterpret_cast<const float*>(node + NodeEnd) * scale * scale, cells) * 2.25f) return wanted;
    bool fresh = false;
    auto* entry = m.table.Get(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(m.combo)), m.clock.frame, fresh);
    if (!entry) return wanted;
    const float size = *reinterpret_cast<const float*>(node + NodeSize) * scale * scale;             // squared
    m.draw = Draw(Choose(*entry, fresh, node, wanted < 0 ? Gone : wanted, m.clock, duration, m.budget, size > 0 && size < square * tiny));
    m.chosen = true;
    return m.draw.first;
}
int __fastcall ChooseModelLevel(const unsigned char* node, void*, float square, float scale) { 
    // Behind the object in the record: its group of cells (0 buildings, 1 characters, 2 and 3 other things).
    return ChooseLevel(*models, node, square, scale, models->cells[models->combo ? models->combo[0x18] & 3 : 0]);
}
#ifndef S7_GOLD_STARTUP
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
#endif

// The engine's list of models has 0x2000 places for the picture and all shadows. What comes last in a full list is not
// drawn at all: bridges and huts far away vanished. One place more than the limit, for the engine's end mark.
constexpr uint32_t ModelItems = 0x8000;
alignas(16) Item model_items[ModelItems + 1];                                  // Gold sorts with aligned moves of 16 bytes
uint32_t& Count(unsigned char* renderer, size_t offset) { return *reinterpret_cast<uint32_t*>(renderer + offset); }
void TagModels(unsigned char* renderer, uint32_t from, uint32_t to, uint32_t lo, uint32_t hi) {
    auto* items = *reinterpret_cast<Item**>(renderer + 0x400);
    for (uint32_t i = from; i < to; ++i) {
        items[i].key = ModelTag | models->keys.Get(items[i].mesh, lo | hi << 8, models->clock.frame, ~0u);
        items[i].bits = (items[i].bits & 0xff00007fu) | 0x80u | lo << 8 | hi << 16;
    }
}
void __fastcall AddComboHook(unsigned char* renderer, void*, unsigned char* combo, const float* camera, uint32_t passes) {
    const auto add = Engine<AddCombo, 0x8d52a0>();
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
void CountModels(unsigned char* renderer) {
    const uint32_t count = Count(renderer, 0x3fc);
    const auto* items = *reinterpret_cast<Item* const*>(renderer + 0x400);
    uint32_t seen = 0;
    for (uint32_t i = 0; i < count; ++i) seen += items[i].bits >> 24 & 1;       // in the picture itself, not only in a shadow
    models_listed = count; models_seen = seen; ++models_collected;
}
// The engine sorts each object once into one of four lists that end at different rings: the first ring where the object
// is gone. The cells of a list are drawn up to the ring before, so objects between the two ended early, a cell at once.
#ifndef S7_GOLD_STARTUP
__declspec(naked) void ListRingHook() {                                          // ring in ECX, distance on the FPU stack
    __asm {
        test ecx, ecx
        jz first
        dec ecx
    first:
        mov eax, image_base
        cmp steam_history, 0
        jne steam
        add eax, 4c97d0h
        jmp eax
    steam:
        add eax, 4c95a0h
        jmp eax
    }
}
#endif
void __fastcall CollectModelsHook(void* renderer) {
    auto& m = *models;
    m.Next(); m.keys.Reset();
    m.cells[0] = Square(CellEnd(Buildings)); m.cells[1] = Square(CellEnd(Characters));
    m.cells[2] = m.cells[3] = Square(CellEnd(Doodads));
    *reinterpret_cast<Item**>(static_cast<unsigned char*>(renderer) + 0x400) = model_items;   // from the engine's pool, which nobody gives back
    Engine<Collect, 0x8d5990>()(renderer);
    if (record) CountModels(static_cast<unsigned char*>(renderer));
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

#ifndef S7_GOLD_STARTUP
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
// The passes at 0x8D73B0, 0x8F39A0 and 0x8F3780 have the same call with other loads behind it: MOV EAX,[EBP-5030],
// MOV EDX,[EBP-0C] and MOV EAX,[EBP-1C]. The last two are three bytes long and replaced as a whole.
__declspec(naked) void InstancedPassHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawModelBatch
        add esp, 0ch
        add dword ptr [esp], 3
        mov eax, dword ptr [ebp-5030h]
        ret
    }
}
__declspec(naked) void InstancedNearHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawModelBatch
        add esp, 0ch
        mov edx, dword ptr [ebp-0ch]
        ret
    }
}
__declspec(naked) void InstancedMovingHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawModelBatch
        add esp, 0ch
        mov eax, dword ptr [ebp-1ch]
        ret
    }
}
#endif

// ---- Single rocks and cliffs ----
// Their items carry a matrix number or nothing at all, so the ranges stand in a list of their own.
struct Statics : Chooser { Marks marks; Statics() : Chooser(1u << 12) { budget.limit = 256; } };
Statics* rocks = nullptr;
Statics* cliffs = nullptr;
// The engine takes a rock out of all shadow maps, hard, beyond 28.57 times its size: 33 pixels high at 1080 lines.
constexpr float RockShadow = 28.5714f, WideRockShadow = RockShadow * 8.25f;       // 4 pixels, or the end of the shadows before
float rock_shadow = RockShadow;
// The engine's list of rocks has 0x2000 places for all passes. With +400 % detail a map full of rocks fills it, and what
// comes last in the collection is not drawn. The list and the matrices of its rocks get four times the room.
constexpr uint32_t RockItems = 0x8000, RockMatrixBytes = RockItems * 64;
alignas(16) Item rock_items[RockItems + 1];
void ForgetFarCells();
uint32_t far_rocks = 0, far_left_out = 0;                                                          // single rocks added in far cells
void Mark(Marks& marks, Item* from, Item* to, uint32_t lo, uint32_t hi) { for (; from < to; ++from) marks.Set(*from, lo, hi); }

using AddRock = void(__thiscall*)(unsigned char*, const void*, const float*, const float*, float, float, int, uint32_t);
// Beyond 35000, measured to the middle of its cell, a rock comes from a ready-made group, with the mesh its group was
// made with. The engine changed over hard. From 31000 on (a rock is up to 2263 nearer than the middle of its cell) the
// single rock already takes that mesh, or leaves if its group has none for it, and dissolves into it as into any other.
// With the engine's own choice for the group's distance this follows every step of the detail setting.
constexpr float GroupRockSquare = 1.38849e9f;                                   // distance for which the groups are made
constexpr float GroupShapeFrom = 31000.f * 31000.f;
int __fastcall ChooseRockLevel(const unsigned char* node, void*, float square, float scale) {
    if (rocks->phase && square > GroupShapeFrom) square = (std::max)(square, GroupRockSquare);
    return ChooseLevel(*rocks, node, square, scale);
}
#ifndef S7_GOLD_STARTUP
__declspec(naked) void SelectRockHook() {
    __asm {
        push ecx
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call ChooseRockLevel
        pop ecx
        ret 8
    }
}
#endif
// Where the shadow of a rock ends it gets thinner over the last fifth of the way, in four steps. By distance, not in time:
// it is 4 to 5 pixels high there, and so no rock needs a memory of its shadow. The shadow becomes an item of its own.
constexpr uint32_t ShadowPasses = 0x3e000000u;                                 // of an item; the engine clears the same ones
uint32_t ShadowLeft(float square, float size) {
    const float end = size * rock_shadow, begin = end * .8f;
    if (!(square > begin * begin) || square > end * end) return Levels;
    return (4 - (std::min)(static_cast<uint32_t>((std::sqrt(square) - begin) / (end - begin) * 4), 3u)) * (Levels / 5);
}
void ThinShadow(unsigned char* renderer, uint32_t from, const float* place, const float* camera, float size) {
    const float x = place[0] - camera[0], y = place[1] - camera[1], z = place[2] - camera[2];
    const uint32_t left = ShadowLeft(x * x + y * y + z * z, size), to = Count(renderer, 0x3c);
    if (left >= Levels) return;
    auto* items = *reinterpret_cast<Item**>(renderer + 0x38);
    for (uint32_t i = from; i < to && Count(renderer, 0x3c) < RockItems; ++i) {
        if (!(items[i].bits & ShadowPasses)) continue;
        Item shadow = items[i];
        shadow.bits &= 0x00ffffffu | ShadowPasses;
        if (!rocks->marks.Set(shadow, 0, left)) return;
        items[i].bits &= ~ShadowPasses;
        items[Count(renderer, 0x3c)++] = shadow;
    }
}
// `place` is the rock's own position in the map, so it names the rock.
void __fastcall AddRockHook(unsigned char* renderer, void*, const void* node, const float* place, const float* camera,
                            float scale, float size, int flag, uint32_t passes) {
    const auto add = Engine<AddRock, 0x971380>();
    auto& r = *rocks;
    if (!r.active) { add(renderer, node, place, camera, scale, size, flag, passes); return; }
    auto* items = *reinterpret_cast<Item**>(renderer + 0x38);
    const uint32_t before = Count(renderer, 0x3c);
    r.combo = reinterpret_cast<const unsigned char*>(place); r.chosen = false; r.phase = 1;
    add(renderer, node, place, camera, scale, size, flag, passes);
    r.phase = 0;
    const uint32_t middle = Count(renderer, 0x3c);
    if (middle == before) return;
    if (!r.chosen || Range(r.draw.lo, r.draw.hi) == Whole) { ThinShadow(renderer, before, place, camera, size); return; }
    Mark(r.marks, items + before, items + middle, r.draw.lo, r.draw.hi);
    if (r.draw.second < 0) return;
    r.forced = r.draw.second; r.phase = 2;
    add(renderer, node, place, camera, scale, size, flag, passes);
    r.phase = 0;
    Mark(r.marks, items + middle, items + Count(renderer, 0x3c), r.draw.hi, Levels);
}
void __fastcall CollectRocksHook(void* renderer) {
    auto* bytes = static_cast<unsigned char*>(renderer);
    *reinterpret_cast<Item**>(bytes + 0x38) = rock_items;                         // from the engine's pool, which nobody gives back
    if (bytes[0x5e2a4] || bytes[0x5e2a5]) ForgetFarCells();                       // all groups are made anew: another map or device
    rocks->Next(); rocks->marks.Reset(); far_rocks = far_left_out = 0;
    rock_shadow = rocks->active ? WideRockShadow : RockShadow;
    if (record && record->shadow) rock_shadow = RockShadow * record->shadow;
    const uint64_t begin = record ? __rdtsc() : 0;
    Engine<Collect, 0x971670>()(renderer);
    if (!record) return;
    record->rocks = far_rocks; record->items = Count(static_cast<unsigned char*>(renderer), 0x3c); record->left_out = far_left_out;
    record->thread_collect = GetCurrentThreadId();
    record->collect += static_cast<uint32_t>((__rdtsc() - begin) >> 10);
}
// Beyond 35000 the rocks of a map cell come from a ready-made group for 4 x 4 cells. A group has room for 18 kinds of
// mesh; the engine keeps the most frequent ones and leaves the rest out, and large rocks are the rare kinds: they
// vanished with their whole cell. What the group leaves out is drawn as a single rock here, as it is nearer by.
// A rock: +0 place, +1c scale, +20 size, +2c number of its model, +30 flag, +34 the next one of its cell.
constexpr uint32_t GroupBytes = 0x520, GroupKinds = 18, FarRockLimit = RockItems - 0x1000;
using AddFarRocks = void(__thiscall*)(unsigned char*, const unsigned char*, uint32_t);
struct FarRock { const unsigned char* rock, * node; int level; };
struct FarCell { uint32_t version, built; const void* first; std::vector<FarRock> rocks, shadows, changing; };
// Rocks of far cells near the border whose single form may have another mesh are followed on, see FarChanges.
constexpr float ChangeNear = 20000.f, ChangeFar = 45000.f;
float far_cell_near = 32000.f;                                                   // no rock of a far cell is nearer
FarCell far_cells[4096];
void ForgetFarCells() { for (auto& cell : far_cells) { cell.first = nullptr; cell.rocks.clear(); cell.shadows.clear(); cell.changing.clear(); } }
bool GroupHas(const unsigned char* group, const void* mesh) {
    const uint32_t kinds = (std::min)(*reinterpret_cast<const uint32_t*>(group + 0x5c), GroupKinds);
    const auto* kind = reinterpret_cast<const void* const*>(group + 0x14);
    return std::find(kind, kind + kinds, mesh) != kind + kinds;
}
// The engine gives a far cell to its group for the colour pass only: beyond 350 m no rock had a shadow, and the shaded
// sides of cliffs turned sunlit with their whole cell. The shadow maps reach further, so the rocks go into them one by one,
// with the mesh of their group. `passes` is the engine's mask of the cell.
FarCell* Known(unsigned char* groups, const unsigned char* cell) {
    const auto* place = *reinterpret_cast<const uint32_t* const*>(cell + 0x10);   // number, +14 and +18 the cell's column and row
    const uint32_t number = place[0], block = (place[6] >> 2) * 16 + (place[5] >> 2);
    if (number >= std::size(far_cells) || block >= 256) return nullptr;
    const auto* group = groups + block * GroupBytes;
    const auto* const* cells = *Engine<const unsigned char* const* const*, 0x1379ef8>();
    const auto* versions = *reinterpret_cast<const unsigned char* const*>(*Engine<const unsigned char* const*, 0x13799d0>() + CellVersions);
    const auto* rock = *reinterpret_cast<const unsigned char* const*>(*cells + number * 80 + 8);
    auto& known = far_cells[number];
    const auto version = *reinterpret_cast<const uint32_t*>(versions + number * 24 + 0x14);
    const uint32_t built = *reinterpret_cast<const uint16_t*>(group + 0xa);
    if (known.version == version && known.built == built && known.first == rock) return &known;
    known.version = version; known.built = built; known.first = rock; known.rocks.clear(); known.shadows.clear(); known.changing.clear();
    const auto* const* models_of = *reinterpret_cast<const unsigned char* const* const*>(*Engine<const unsigned char* const*, 0x13799d8>() + 0x28);
    for (; rock; rock = *reinterpret_cast<const unsigned char* const*>(rock + 0x34)) {
        const auto* node = models_of[*reinterpret_cast<const uint32_t*>(rock + 0x2c)];
        // The level its group would have, whatever the distance: by its true distance it would end long before the group.
        const int level = Engine<SelectLod, 0x8c95f0>()(node, GroupRockSquare, *reinterpret_cast<const float*>(rock + 0x1c));
        if (level != Engine<SelectLod, 0x8c95f0>()(node, ChangeNear * ChangeNear, *reinterpret_cast<const float*>(rock + 0x1c)))
            known.changing.push_back({rock, node, level});
        if (level < 0) continue;                                                // ends by itself about here
        if (*reinterpret_cast<const float*>(rock + 0x20) * WideRockShadow > far_cell_near) known.shadows.push_back({rock, node, level});
        const auto* const* levels = *reinterpret_cast<const uint32_t* const* const*>(node + NodeLevels);
        const uint32_t* meshes = levels ? levels[2 + level] : nullptr;            // count, then the meshes
        if (meshes && meshes[0] && !GroupHas(group, reinterpret_cast<const void*>(meshes[1]))) known.rocks.push_back({rock, node, level});
    }
    return &known;
}
void FarShadows(unsigned char* renderer, const FarCell& known, uint32_t passes, const float* camera) {
    for (const auto& far_rock : known.shadows) {
        const auto* at = reinterpret_cast<const float*>(far_rock.rock);
        const float x = at[0] - camera[0], y = at[1] - camera[1], z = at[2] - camera[2], end = at[8] * rock_shadow;
        if (x * x + y * y + z * z > end * end) continue;
        const uint32_t before = Count(renderer, 0x3c);
        if (before >= FarRockLimit) { ++far_left_out; continue; }
        rocks->phase = 2; rocks->forced = far_rock.level;
        Engine<AddRock, 0x971380>()(renderer, far_rock.node, at, camera, at[7], at[8], far_rock.rock[0x30], passes);
        rocks->phase = 0;
        auto* items = *reinterpret_cast<Item**>(renderer + 0x38);
        if (Count(renderer, 0x3c) > before && !(items[before].bits & ShadowPasses)) { Count(renderer, 0x3c) = before; continue; }   // in no map
        ThinShadow(renderer, before, at, camera, at[8]);
        if (record) ++record->far_shadows;
    }
}
// The camera may be faster than a change. What a single rock still showed of another mesh when its cell became a group
// dissolves here above the group. And the other way round: the rock is known with the mesh of its group, so when its cell
// is taken apart it begins with that mesh, however near the camera is by then.
void FarChanges(unsigned char* renderer, const FarCell& known, uint32_t passes, const float* camera) {
    auto& r = *rocks;
    for (const auto& far_rock : known.changing) {
        const auto* at = reinterpret_cast<const float*>(far_rock.rock);
        const float x = at[0] - camera[0], y = at[1] - camera[1], z = at[2] - camera[2], square = x * x + y * y + z * z;
        if (square > ChangeFar * ChangeFar) continue;
        bool fresh = false;
        auto* entry = r.table.Get(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(far_rock.rock)), r.clock.frame, fresh);
        if (!entry) return;
        const int own = far_rock.level < 0 ? Gone : far_rock.level;
        const auto choice = Choose(*entry, fresh, far_rock.node, own, r.clock, duration, r.budget);
        const struct { int level; uint32_t lo, hi; } versions[] = {{choice.shown, 0, choice.part}, {choice.old, choice.part, Levels}};
        for (const auto& version : versions) {
            if (version.level < 0 || version.level == Gone || version.level == own || version.lo >= version.hi) continue;
            const uint32_t before = Count(renderer, 0x3c);
            if (before >= FarRockLimit) { ++far_left_out; continue; }
            r.phase = 2; r.forced = version.level;
            Engine<AddRock, 0x971380>()(renderer, far_rock.node, at, camera, at[7], at[8], far_rock.rock[0x30], passes & ~(ShadowPasses >> 24));
            r.phase = 0;
            Mark(r.marks, *reinterpret_cast<Item**>(renderer + 0x38) + before, *reinterpret_cast<Item**>(renderer + 0x38) + Count(renderer, 0x3c), version.lo, version.hi);
        }
    }
}
void __fastcall FarRocks(unsigned char* groups, const unsigned char* cell, uint32_t passes, const float* camera, uint32_t all) {
    Engine<AddFarRocks, 0x984610>()(groups, cell, passes);
    const uint32_t shadows = rocks->active && !(record && record->no_far_shadows) ? all & ShadowPasses >> 24 : 0;
    const bool colour = passes & 1 && !(record && record->rocks_off);
    if (!shadows && !colour) return;
    const auto* found = Known(groups, cell);
    if (!found) return;
    const auto& known = *found;
    if (shadows) FarShadows(groups - 0x8268, known, shadows, camera);
    if (!colour) return;
    auto* renderer = groups - 0x8268;
    if (rocks->active) FarChanges(renderer, known, passes, camera);
    for (const auto& far_rock : known.rocks) {
        const auto* at = reinterpret_cast<const float*>(far_rock.rock);
        const float x = at[0] - camera[0], y = at[1] - camera[1], z = at[2] - camera[2], scale = at[7];
        if (*reinterpret_cast<const float*>(far_rock.node + NodeSize) * scale * scale < (x * x + y * y + z * z) * tiny) continue;    // a few pixels: not worth a draw
        if (Count(renderer, 0x3c) >= FarRockLimit) { ++far_left_out; continue; }
        rocks->phase = 2; rocks->forced = far_rock.level;
        const uint32_t before = Count(renderer, 0x3c);
        Engine<AddRock, 0x971380>()(renderer, far_rock.node, at, camera, scale, at[8], far_rock.rock[0x30], passes);
        rocks->phase = 0; ++far_rocks;
        ThinShadow(renderer, before, at, camera, at[8]);
    }
}
#ifndef S7_GOLD_STARTUP
// The engine's stack before the two arguments: +0c the mask of the cell, +34 the camera's place.
__declspec(naked) void FarRocksHook() {
    __asm {
        mov eax, [esp+40h]
        mov edx, [esp+4]
        push dword ptr [esp+18h]
        push eax
        push dword ptr [esp+10h]
        call FarRocks
        ret 8
    }
}
#endif
using RockBatch = void(__cdecl*)(Item**, int);
void __cdecl DrawRockBatch(Item** items, int count, RockBatch draw) {
    const uint32_t range = rocks->marks.Get(*items[0]);
    HostBlock* block = host;
    const uint64_t begin = record ? __rdtsc() : 0;
    if (range) block->draw = range;
    draw(items, count);
    if (range) block->draw = Whole;
    if (!record) return;
    auto& r = *record;
    r.draw += static_cast<uint32_t>((__rdtsc() - begin) >> 10); r.thread_draw = GetCurrentThreadId();
    if (count < 8) { ++r.few; r.few_rocks += count; } else { ++r.many; r.many_rocks += count; }
}
#ifndef S7_GOLD_STARTUP
// Replaces CALL EAX / ADD ESP,8.
__declspec(naked) void RockBatchHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawRockBatch
        add esp, 0ch
        ret 8
    }
}
// Replaces CALL EAX / MOV EAX,[ESI+4]. The arguments stay for the engine's own ADD ESP,8.
__declspec(naked) void LargeRockBatchHook() {
    __asm {
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call DrawRockBatch
        add esp, 0ch
        mov eax, [esi+4]
        ret
    }
}
#endif

// The engine writes a cliff's items in the middle of its loop, so what changes is noted there and done before the sort.
struct CliffChange { const void* owner; const uint32_t* const* levels; Item* from; ModelDraw draw; uint32_t passes; };
CliffChange cliff_changes[256];
uint32_t cliff_change_count = 0;
unsigned char* cliff_renderer = nullptr;
// `frame` is the engine's stack: +10 renderer, +14 passes, +1c the cliff, +24 its levels (count, then lists of meshes).
int __fastcall ChooseCliffLevel(const unsigned char* node, const unsigned char* frame, float square, float scale) {
    auto& c = *cliffs;
    auto at = [frame](size_t offset) { return *reinterpret_cast<unsigned char* const*>(frame + offset); };
    c.combo = at(0x1c); c.chosen = false; c.phase = c.active ? 1 : 0;
    const int level = ChooseLevel(c, node, square, scale);              // all cliffs of the map are looked at: no cells
    c.phase = 0;
    if (c.chosen && level >= 0 && Range(c.draw.lo, c.draw.hi) != Whole && cliff_change_count < std::size(cliff_changes))
        cliff_changes[cliff_change_count++] = {c.combo, reinterpret_cast<const uint32_t* const*>(at(0x24) + 8),
            *reinterpret_cast<Item**>(at(0x10) + 0x1a0), c.draw, *(frame + 0x14)};
    return level;
}
#ifndef S7_GOLD_STARTUP
__declspec(naked) void SelectCliffHook() {
    __asm {
        push ecx
        lea edx, [esp+10h]
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        call ChooseCliffLevel
        pop ecx
        ret 8
    }
}
#endif
void __fastcall CollectCliffsHook(unsigned char* renderer) {
    cliffs->Next(); cliffs->marks.Reset(); cliff_change_count = 0; cliff_renderer = renderer;
    Engine<Collect, 0x96e540>()(renderer);
}
using SortItems = void(__thiscall*)(void*, Item*, Item*);
void __fastcall SortCliffsHook(void* self, void*, Item* begin, Item* end) {
    auto& marks = cliffs->marks;
    auto& last = *reinterpret_cast<Item**>(cliff_renderer + 0x1a0);
    const Item* room = *reinterpret_cast<Item**>(cliff_renderer + 0x1a4);
    const Item* own = end;
    for (uint32_t i = 0; i < cliff_change_count && end == last; ++i) {
        const auto& change = cliff_changes[i];
        for (Item* item = change.from; item < own && item->owner == change.owner; ++item) marks.Set(*item, change.draw.lo, change.draw.hi);
        if (change.draw.second < 0) continue;
        const uint32_t* list = change.levels[change.draw.second];
        for (uint32_t n = 0; n < list[0] && end < room; ++n) {
            const auto* mesh = reinterpret_cast<const uint32_t*>(list[1 + n]);
            Item item{mesh[0], (mesh[1] & 0xffu) | change.passes << 24, mesh, change.owner};
            if (!marks.Set(item, change.draw.hi, Levels)) break;
            *end++ = item; last = end;
        }
    }
    cliff_change_count = 0;
    Engine<SortItems, 0x8bda20>()(self, begin, end);
}
void __cdecl SetCliffRange(const Item* item) { host->draw = cliffs->marks.Get(*item); }
#ifndef S7_GOLD_STARTUP
// Replaces MOV EAX,[ESI+ECX*4] / MOV ESI,[EAX+8] at the start of a batch: six bytes, so one is stepped over.
__declspec(naked) void CliffBatchHook() {
    __asm {
        inc dword ptr [esp]
        mov eax, [esi+ecx*4]
        push eax
        push ecx
        push edx
        push eax
        call SetCliffRange
        add esp, 4
        pop edx
        pop ecx
        pop eax
        mov esi, [eax+8]
        ret
    }
}
// Replaces the end of the function: POP EDI / POP ESI / POP EBX / MOV ESP,EBP, then its POP EBP / RET 8.
__declspec(naked) void CliffsDoneHook() {
    __asm {
        mov ecx, host
        mov dword ptr [ecx+0ch], 0
        add esp, 4
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret 8
    }
}
#endif
static_assert(offsetof(HostBlock, draw) == 12);

// ---- Room for the groups of far cells ----
// Beyond 25000 trees are drawn from one buffer per map, which the engine divides evenly among the 4 x 4 cell blocks:
// 1 MiB / 24 bytes / 196 blocks = 222 trees. What a block has beyond that it leaves out, by a random number made of the
// position, so a wood lost up to a quarter of its trees when its cell changed over. Rocks have a buffer of their own.
// The sizes are read later, when the device makes the buffers; the engine's own limit is 2048 objects a block.
constexpr uint32_t MoreTreeBytes = 4u << 20, MoreRockBytes = 8u << 20;
#ifndef S7_GOLD_STARTUP
constexpr uint32_t TreeBytes = 0x100000, RockBytes = 0x200000;
using Create = unsigned char*(__thiscall*)(void*);
constexpr size_t TreeRoom = 0x52ffc, RockRoom = 0x5a278;
unsigned char* MoreRoom(unsigned char* renderer, size_t offset, uint32_t from, uint32_t to) {
    if (renderer) { auto& bytes = *reinterpret_cast<uint32_t*>(renderer + offset); if (bytes == from) bytes = to; }
    return renderer;
}
unsigned char* __fastcall CreateTreesHook(void* memory) { return MoreRoom(Engine<Create, 0x941fd0>()(memory), TreeRoom, TreeBytes, MoreTreeBytes); }
unsigned char* __fastcall CreateRocksHook(void* memory) { return MoreRoom(Engine<Create, 0x96f170>()(memory), RockRoom, RockBytes, MoreRockBytes); }
#endif

// ---- Trees ----
using TreeBatch = void(__thiscall*)(void*, const Item*, uint32_t, uint32_t, uint32_t);
struct TreeDraw { TreeBatch draw; uint32_t name; };
TreeDraw tree_draws[8]{}, tree_draws_original[8]{};
Trees* trees = nullptr;

void RecordFrame(uint32_t trees_listed) {
    record->ring[record->frames % std::size(record->ring)] = {record->frames, models_listed, models_seen, trees_listed};
    MemoryBarrier();
    ++record->frames;
}
// The engine ends a tree's shadow with the change from tree to card, at 180 m at most: every wood lost its shadows in a
// ring. The shadow maps reach 512 m. Its band (share gone over the squared distance along the ground, TreeBand and
// the next number of the renderer) thins only the leaves out, by their threshold; trunk and branches, so all of a dead tree, stay whole
// to its end and went at once. So the whole shadow dissolves here, in eight steps (each step is a batch of its own).
struct ShadowBand { float slope, start; };
ShadowBand shadow_band{1 / (18000.f * 18000.f - 9000.f * 9000.f), -1.f / 3};      // as the engine at high quality, until the first frame
const float* const shadow_slope = &shadow_band.slope;
const float* const shadow_start = &shadow_band.start;
// Beyond 25000, measured in space to its middle, a map cell of 3200 becomes part of a ready-made group without shadows.
constexpr float ShadowFrom = 17000, ShadowTo = 22700;
uint32_t ShadowSteps(float left) { return left <= 0 ? 0 : (std::min)(static_cast<uint32_t>(left * 8), 7u) * (Levels / 8) + Levels / 16; }
// Only where the engine's band is its longest one (high quality) the shadows last longer: lower settings keep theirs.
bool LongShadows(const ShadowBand& card) { return card.slope > 0 && (1 - card.start) / card.slope > 17000.f * 17000.f; }
uint32_t LongShadowLeft(float square) {
    return square <= ShadowFrom * ShadowFrom ? Levels : ShadowSteps((ShadowTo - std::sqrt(square)) / (ShadowTo - ShadowFrom));
}
// The engine's own band: the last quarter of it.
uint32_t ShortShadowLeft(const ShadowBand& band, float square) {
    const float gone = square * band.slope + band.start;
    return gone < .75f ? Levels : ShadowSteps((1 - gone) * 4);
}
// `frame` is the stack frame of the engine's collection; TreeCamera below it is the camera position it used.
void __fastcall SortTrees(void* self, const unsigned char* frame, Item* begin, Item* end) {
    auto* renderer = *Engine<unsigned char**, 0x137a254>();
    if (record) RecordFrame(static_cast<uint32_t>(end - begin));
    const ShadowBand band = shadow_band;                                        // of this frame's collection
    const bool plain = record && record->shadow, wide = !band.slope;
    if (renderer) {                                                             // for the next frame
        shadow_band = *reinterpret_cast<const ShadowBand*>(renderer + TreeBand);
        if (HostReady() && !plain && LongShadows(shadow_band)) shadow_band = {0, 0};       // no end of its own
    }
    auto& t = *trees;
    if (HostReady() && renderer && *reinterpret_cast<Item**>(renderer + 8) == begin && *reinterpret_cast<Item**>(renderer + 0x10) == end) {
        t.clock.Next(Now());
        const auto* const* models_of = *reinterpret_cast<const unsigned char* const* const**>(renderer + 0x804);
        const auto* camera = *reinterpret_cast<const float* const*>(frame - TreeCamera);
        const auto room = static_cast<uint32_t>(*reinterpret_cast<Item**>(renderer + 0xc) - begin);
        const float cells = CellEnd(TreeCells), near_size = *reinterpret_cast<const float*>(renderer + NearSize);
        const uint32_t count = t.Frame(begin, static_cast<uint32_t>(end - begin), room, duration, [&](const void* owner) {
            const auto* tree = static_cast<const float*>(owner);
            const auto* const* model = models_of[reinterpret_cast<const uint32_t*>(tree)[8]];
            // size squared, smallest size squared with an end, end squared
            const unsigned char* range = model[0] ? model[0] + 0x398
                : *reinterpret_cast<const unsigned char* const*>(model[1] + 0x28) + NodeSize;
            const auto* limits = reinterpret_cast<const float*>(range);
            const float scale = tree[10], x = tree[0] - camera[0], y = tree[1] - camera[1], square = x * x + y * y;
            TreeFacts facts{model, Levels};
            const bool ends = limits[0] * scale * scale < limits[1];
            if (ends || square > cells * cells * (1 - TreeEnd) * (1 - TreeEnd)) {
                float last = ends ? (std::min)(std::sqrt(limits[2]) * scale, cells) : cells;
                if (last > BeforeGroups && last < GroupEnd) last = BeforeGroups;
                const float full = last * (1 - TreeEnd);
                if (square > full * full) facts.end = EndCoverage(std::sqrt(square), last, TreeEnd);
            }
            // The band used in this frame; for a tree above a size the engine counts the distance shorter.
            const float size = model[0] ? *reinterpret_cast<const float*>(model[0] + 0x248) * scale : 0;
            const float nearer = size > near_size ? near_size / size : 1;
            const float z = tree[2] - camera[2];
            if (!plain) facts.shadow = wide ? LongShadowLeft(square + z * z) : ShortShadowLeft(band, square * nearer * nearer);
            return facts;
        });
        end = begin + count;
        *reinterpret_cast<Item**>(renderer + 0x10) = end;
        host->fading = t.budget.used + models->budget.used + rocks->budget.used + cliffs->budget.used;
        host->dropped = t.budget.waiting + models->budget.waiting + rocks->budget.waiting + cliffs->budget.waiting;
    }
    Engine<SortItems, 0x8bda20>()(self, begin, end);
}
#ifndef S7_GOLD_STARTUP
__declspec(naked) void SortTreesHook() { __asm { mov edx, ebp } __asm { jmp SortTrees } }
#endif
template<uint32_t KindIndex> void __fastcall TreeBatchHook(void* self, void*, const Item* item, uint32_t first, uint32_t count, uint32_t pass) {
    const uint32_t range = TreeRange(item->bits & 0xff);
    HostBlock* block = host;
    if (range) block->draw = range;
    tree_draws_original[KindIndex].draw(self, item, first, count, pass);
    if (range) block->draw = Whole;
}

// ---- Sites ----
#ifndef S7_GOLD_STARTUP
const unsigned char AbsoluteOperand[] = {0x05}, PlainDistance[] = {0xe0};
#define S7_TREE_SHADOW(load, sum) \
    {load + 3, {0x83}, AbsoluteOperand, false, 1}, {load + 4, {0x10,0x70,0x05,0x00}, &shadow_slope, false, 4}, \
    {sum + 3, {0x83}, AbsoluteOperand, false, 1}, {sum + 4, {0x14,0x70,0x05,0x00}, &shadow_start, false, 4}
const Patch Patches_[] = {
    {0x8bdb88, {0xe8,0x03,0x7e,0x01,0x00}, &CollectModelsHook},
    {0x8d5894, {0xe8,0x07,0xfa,0xff,0xff}, &AddComboHook},
    {0x8d4ee6, {0xe8,0xe5,0x48,0xff,0xff}, &ListRingHook},
    {0x8b48fc, {0xe8,0x1f,0x76,0xc3,0xff}, &ReadLimitHook<29, 30>},             // small things
    {0x8b492e, {0xe8,0xed,0x75,0xc3,0xff}, &ReadLimitHook<19, 20>},             // people and animals
    {0x8b495f, {0xe8,0xbc,0x75,0xc3,0xff}, &ReadLimitHook<28, 31>},             // trees and rocks
    {0x8b4991, {0xe8,0x8a,0x75,0xc3,0xff}, &ReadLimitHook<20, 21>},             // streets
    {0x8d53e3, {0xe8,0x08,0x42,0xff,0xff}, &SelectLodHook},
    {0x8d5456, {0x00,0x20,0x00,0x00}, reinterpret_cast<const void*>(static_cast<uintptr_t>(ModelItems)), true},   // room of the list
    {0x94c20e, {0xe8,0x0d,0x18,0xf7,0xff}, &SortTreesHook},
    {0x941f65, {0xe8,0x66,0x00,0x00,0x00}, &CreateTreesHook},
    // The band of the shadow, two kinds of trees in near and far cells: [EBX+57010] and [EBX+57014] become addresses.
    S7_TREE_SHADOW(0x94b1c9, 0x94b1d5), S7_TREE_SHADOW(0x94b5c4, 0x94b5d4), S7_TREE_SHADOW(0x94bc3e, 0x94bc4a), S7_TREE_SHADOW(0x94c08d, 0x94c09d),
    // The engine tests the end of a small plant with 60 m added (squares) for its shadow, which chooses coarser meshes and
    // took the shadow away at once while the plant stood on. The end is tested without them (COMISS XMM4,XMM0 for
    // XMM3,XMM0), so the shadow dissolves with its plant; the choice of the mesh stays.
    {0x94b103, {0xd8}, PlainDistance, false, 1}, {0x94bb77, {0xd8}, PlainDistance, false, 1},
    {0x96f0cf, {0xe8,0x9c,0x00,0x00,0x00}, &CreateRocksHook},
    {0x94f0cf, {0x90,0x06,0x12,0x01}, tree_draws, true},
    // Single rocks: collection, the two kinds of rocks, their level, the two batch calls.
    {0x8b87dc, {0xe8,0x8f,0x8e,0x0b,0x00}, &CollectRocksHook},
    {0x971bf5, {0xe8,0x86,0xf7,0xff,0xff}, &AddRockHook},
    {0x971c5f, {0xe8,0x1c,0xf7,0xff,0xff}, &AddRockHook},
    {0x9713f1, {0xe8,0xfa,0x81,0xf5,0xff}, &SelectRockHook},
    {0x971412, {0xf8,0xe8,0x15,0x01}, &rock_shadow, true},                      // factor of the size at which its shadow ends
    {0x971564, {0x00,0x20,0x00,0x00}, reinterpret_cast<const void*>(static_cast<uintptr_t>(RockItems)), true},   // room of the list, twice
    {0x9715fa, {0x00,0x20,0x00,0x00}, reinterpret_cast<const void*>(static_cast<uintptr_t>(RockItems)), true},
    {0x96f94c, {0x00,0x00,0x08,0x00}, reinterpret_cast<const void*>(static_cast<uintptr_t>(RockMatrixBytes)), true},   // matrices
    {0x971c7c, {0xe8,0x8f,0x29,0x01,0x00}, &FarRocksHook},                     // a far cell: into its group
    {0x97215e, {0xff,0xd0,0x83,0xc4,0x08}, &RockBatchHook},
    {0x9721f3, {0xff,0xd0,0x8b,0x46,0x04}, &LargeRockBatchHook},
    // Cliffs: collection, level, sort, start of a batch, end of the drawing.
    {0x8b880c, {0xe8,0x2f,0x5d,0x0b,0x00}, &CollectCliffsHook},
    {0x96e90d, {0xe8,0xde,0xac,0xf5,0xff}, &SelectCliffHook},
    {0x96e9c7, {0xe8,0x54,0xf0,0xf4,0xff}, &SortCliffsHook},
    {0x96ead7, {0x8b,0x04,0x8e,0x8b,0x70}, &CliffBatchHook},
    {0x96ed4a, {0x5f,0x5e,0x5b,0x8b,0xe5}, &CliffsDoneHook},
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
    {0x8d77e9, {0xff,0xd0,0x8b,0x85,0xd0}, &InstancedPassHook},
    {0x8d7ad9, {0xff,0xd0,0x8b,0x85,0xd0}, &InstancedPassHook},
    {0x8f3baa, {0xff,0xd0,0x8b,0x55,0xf4}, &InstancedNearHook},
    {0x8f3927, {0xff,0xd0,0x8b,0x45,0xe4}, &InstancedMovingHook},
};
struct Guard { uintptr_t va; unsigned char size, bytes[14]; };
const Guard Guards[] = {
    {0x8c95f0, 9, {0x55,0x8b,0xec,0x51,0xf3,0x0f,0x10,0x55,0x0c}},          // level choice: distance squared, scale
    {0x8d52a0, 11, {0x55,0x8b,0xec,0x83,0xec,0x38,0x53,0x56,0x8b,0xf1,0x57}}, // one object into the lists
    {0x8d4ee3, 3, {0x8b,0x0c,0x97}}, {0x8c97d0, 3, {0xd9,0x04,0x8d}}, {0x8d4e1a, 3, {0x88,0x46,0x18}}, // list and group of an object
    {0x8b4901, 8, {0xba,0x04,0x00,0x00,0x00,0xc1,0xe2,0x00}}, {0x8b4933, 7, {0xba,0x04,0x00,0x00,0x00,0xd1,0xe2}},
    {0x8b4964, 8, {0xba,0x04,0x00,0x00,0x00,0x6b,0xca,0x03}}, {0x8b4996, 8, {0xb9,0x04,0x00,0x00,0x00,0xc1,0xe1,0x02}},
    {0x4ebf20, 7, {0x55,0x8b,0xec,0x8b,0x55,0x08,0x85}}, {0x4ebf42, 4, {0x5d,0xc2,0x0c,0x00}},
    {0x8d5450, 6, {0x81,0xbe,0xfc,0x03,0x00,0x00}}, {0x8d545a, 6, {0x0f,0x83,0x32,0x03,0x00,0x00}},   // main list, and full
    {0x8d5990, 11, {0x55,0x8b,0xec,0x83,0xec,0x24,0x53,0x56,0x57,0x8b,0xf9}},
    {0x8bda20, 9, {0x55,0x8b,0xec,0x83,0xec,0x0c,0x89,0x4d,0xf4}},
    {0x94c206, 8, {0xff,0x73,0x10,0x8b,0xce,0xff,0x73,0x08}},                // list of the trees
    {0x94f0cc, 3, {0x8b,0x04,0xc5}}, {0x94f0d3, 1, {0x53}}, {0x94f0dd, 6, {0xff,0xd0,0x8b,0x54,0x24,0x10}},
    {0x94aca0, 5, {0xf3,0x0f,0x5c,0x58,0x04}},                                // distance on the ground, from the camera
    {0x94c1f3, 3, {0x8b,0x75,0xcc}}, {0x94ac8b, 3, {0x8b,0x75,0xe4}},
    {0x94adc8, 8, {0xf3,0x0f,0x59,0x80,0xa0,0x03,0x00,0x00}},                 // end, sizes and kind of a tree's model
    {0x94add5, 8, {0xf3,0x0f,0x10,0x80,0x9c,0x03,0x00,0x00}}, {0x94ac60, 8, {0x8b,0x10,0x8b,0x40,0x04,0x89,0x55,0xf0}},
    {0x8c9617, 8, {0xf3,0x0f,0x10,0x89,0xa0,0x00,0x00,0x00}}, {0x8c961f, 8, {0xf3,0x0f,0x10,0x81,0xa4,0x00,0x00,0x00}},
    {0x971380, 12, {0x55,0x8b,0xec,0x83,0xec,0x50,0x8b,0x45,0x10,0x53,0x8b,0x5d}}, // one rock into the list
    {0x971563, 1, {0x3d}}, {0x971568, 2, {0x73,0x5d}}, {0x9715f9, 1, {0x3d}}, {0x9715fe, 2, {0x73,0x62}},
    {0x96f949, 3, {0x6a,0x40,0x68}}, {0x96f96c, 5, {0x89,0x4b,0x38,0xff,0x15}}, {0x96f978, 3, {0x89,0x43,0x40}}, {0x971a11, 7, {0x80,0xbf,0xa5,0xe2,0x05,0x00,0x00}}, {0x971caf, 7, {0xc1,0xe0,0x04,0x03,0xc2,0x50,0x52}},
    {0x971670, 12, {0x55,0x8b,0xec,0x83,0xe4,0xf8,0x81,0xec,0x88,0x00,0x00,0x00}},
    // Groups of rocks: how the collection reaches a rock, limit and list of the kinds of a group, its number.
    {0x97140e, 4, {0xf3,0x0f,0x59,0x0d}}, {0x971416, 14, {0x8a,0x45,0x20,0xf3,0x0f,0x59,0xc9,0x0f,0x2f,0xc1,0x76,0x02,0x24,0xc1}},
    {0x971ad7, 4, {0x89,0x44,0x24,0x34}}, {0x971c6e, 14, {0x80,0xe2,0x01,0x8d,0x8f,0x68,0x82,0x00,0x00,0x0f,0xb6,0xc2,0x50,0x56}},
    {0x971c21, 4, {0x8b,0x74,0xce,0x08}}, {0x971c5a, 3, {0xff,0x34,0x88}}, {0x971b1d, 4, {0x8b,0x44,0xc2,0x14}},
    {0x984610, 7, {0x55,0x8b,0xec,0x53,0x8a,0x5d,0x0c}}, {0x984640, 6, {0x69,0xd6,0x20,0x05,0x00,0x00}},
    {0x984a91, 3, {0x83,0xfa,0x12}}, {0x984b2a, 7, {0x8b,0x4a,0x5c,0x89,0x44,0x8a,0x14}}, {0x984e96, 4, {0x66,0x89,0x41,0x0a}},
    {0x972157, 1, {0xb8}}, {0x97215c, 2, {0x51,0x52}}, {0x972163, 5, {0x83,0xc6,0x08,0x3b,0xf7}},
    {0x9721ec, 1, {0xb8}}, {0x9721f1, 2, {0x51,0x52}}, {0x9721f8, 5, {0x83,0xc4,0x08,0x2b,0x06}},
    {0x96e540, 12, {0x55,0x8b,0xec,0x83,0xe4,0xf8,0x83,0xec,0x7c,0x53,0x56,0x57}}, // cliffs: stack, levels, one item
    {0x96e8f0, 10, {0x8b,0x44,0x24,0x1c,0x83,0xec,0x08,0x8b,0x4c,0x24}}, {0x96e912, 4, {0x8b,0x7c,0x24,0x10}},
    {0x96e91e, 8, {0x8b,0x54,0x24,0x24,0x8b,0x54,0x82,0x08}}, {0x96e92d, 6, {0x03,0x87,0xa0,0x01,0x00,0x00}},
    {0x96e937, 6, {0x3b,0x87,0xa4,0x01,0x00,0x00}}, {0x96e97b, 9, {0x8b,0x44,0x24,0x14,0x31,0x0f,0x88,0x47,0x07}},
    {0x96e984, 10, {0x8b,0x44,0x24,0x1c,0x89,0x57,0x08,0x89,0x47,0x0c}},
    {0x96eadc, 7, {0x08,0x8b,0x40,0x04,0x83,0xe0,0x3f}}, {0x96ed4f, 4, {0x5d,0xc2,0x08,0x00}},
    {0x942956, 10, {0xc7,0x83,0xf8,0x2f,0x05,0x00,0x18,0x00,0x00,0x00}}, {0x942960, 10, {0xc7,0x83,0xfc,0x2f,0x05,0x00,0x00,0x00,0x10,0x00}},
    {0x96f4a2, 10, {0xc7,0x86,0x74,0xa2,0x05,0x00,0x1c,0x00,0x00,0x00}}, {0x96f4ac, 10, {0xc7,0x86,0x78,0xa2,0x05,0x00,0x00,0x00,0x20,0x00}},
    {0x94b6b1, 2, {0xd9,0x05}}, {0x94c26e, 4, {0xf3,0x0f,0x10,0x1d}},          // the two distances of the card groups
    {0x94b1c9, 3, {0xf3,0x0f,0x10}}, {0x94b1d5, 3, {0xf3,0x0f,0x58}}, {0x94b5c4, 3, {0xf3,0x0f,0x10}}, {0x94b5d4, 3, {0xf3,0x0f,0x58}},
    {0x94b0ee, 9, {0xf3,0x0f,0x59,0xe3,0xf3,0x0f,0x59,0xc2,0x0f}}, {0x94b101, 2, {0x0f,0x2f}}, {0x94b104, 1, {0x72}},
    {0x94bb62, 9, {0xf3,0x0f,0x59,0xe3,0xf3,0x0f,0x59,0xc2,0x0f}}, {0x94bb75, 2, {0x0f,0x2f}}, {0x94bb78, 1, {0x72}},
    {0x94bc3e, 3, {0xf3,0x0f,0x10}}, {0x94bc4a, 3, {0xf3,0x0f,0x58}}, {0x94c08d, 3, {0xf3,0x0f,0x10}}, {0x94c09d, 3, {0xf3,0x0f,0x58}},
    // The other calls for 8 and more: function from the mesh, two arguments, both removed after it.
    {0x8d77de, 11, {0x57,0x51,0x8b,0x40,0x08,0x8b,0x80,0xb0,0x00,0x00,0x00}}, {0x8d77ee, 9, {0xaf,0xff,0xff,0x83,0xc6,0x08,0x83,0xc4,0x08}},
    {0x8d7ace, 11, {0x57,0x51,0x8b,0x40,0x08,0x8b,0x80,0xb0,0x00,0x00,0x00}}, {0x8d7ade, 9, {0xaf,0xff,0xff,0x83,0xc6,0x08,0x83,0xc4,0x08}},
    {0x8f3b9f, 11, {0x53,0x51,0x8b,0x40,0x08,0x8b,0x80,0xbc,0x00,0x00,0x00}}, {0x8f3baf, 6, {0x83,0xc6,0x08,0x83,0xc4,0x08}},
    {0x8f391c, 11, {0x53,0x51,0x8b,0x40,0x08,0x8b,0x80,0x98,0x00,0x00,0x00}}, {0x8f392c, 6, {0x83,0xc6,0x08,0x83,0xc4,0x08}},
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
    if (std::fabs(*Engine<const float*, 0x115e8f8>() - RockShadow) > .001f) return false;
    if (std::fabs(*Engine<const float*, 0x115eafc>() - GroupRockSquare) > 1e4f) return false;
    if (*Engine<const float*, 0x115eaf0>() != 6.25e8f || *Engine<const float*, 0x115eaf4>() != GroupEnd * GroupEnd) return false;
    const auto profile = static_cast<uint32_t>(NativeVA(0x4c0e10));                  // what the engine calls before a batch of rocks
    if (memcmp(Engine<const unsigned char*, 0x972157>() + 1, &profile, 4) || memcmp(Engine<const unsigned char*, 0x9721ec>() + 1, &profile, 4)) return false;
    const uintptr_t draws[] = {0x4fd100,0x94def0,0x94e1e0,0x94e4a0,0x94e0a0,0x94e360,0x94e710,0x94e640};
    const auto* table = Engine<const uint32_t*, 0x1120690>();
    for (size_t i = 0; i < std::size(draws); ++i)
        if (table[i * 2] != static_cast<uint32_t>(NativeVA(draws[i]))) return false;
    return true;
}
#else
#include "gold_lod_sites.inc"
#endif
template<uint32_t... Index> void FillTreeDraws(std::integer_sequence<uint32_t, Index...>) {
    ((tree_draws[Index] = {reinterpret_cast<TreeBatch>(&TreeBatchHook<Index>), tree_draws_original[Index].name}), ...);
}

// S7_LOD_DISSOLVE=1 selects the sites.
bool Append(std::vector<const Patch*>& selected) {
    bool wanted = false;
    if (!VisualFlag(L"S7_LOD_DISSOLVE", wanted)) { SetError(InvalidConfiguration); return false; }
    if (!wanted) return true;
    if (!SitesMatch()) { SetError(ChangedCallsite); return false; }
    wchar_t text[6]{};
    const DWORD length = GetEnvironmentVariableW(L"S7_LOD_DISSOLVE_MS", text, 6);   // laboratory only
    if (length > 0 && length < 6) { const int value = _wtoi(text); if (value >= 50 && value <= 60000) duration = value; }
    bool laboratory = false;
    if (!VisualFlag(L"S7_LOD_LAB", laboratory) || !VisualFlag(L"S7_LOD_LAB_CELLS", engine_cells)) { SetError(InvalidConfiguration); return false; }
    if (laboratory && !record)
        if (const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Record), L"WePlayLodRecord"))
            if (void* view = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Record))) {
                record = static_cast<Record*>(view); record->frames = 0; record->size = sizeof(Record);
            }
    tiny = TinySquare(GetSystemMetrics(SM_CYSCREEN));
    if (!models) models = new Models;
    if (!trees) trees = new Trees;
    if (!rocks) rocks = new Statics;
    if (!cliffs) cliffs = new Statics;
    for (Clock* clock : {&models->clock, &trees->clock, &rocks->clock, &cliffs->clock}) clock->period = Period;
    memcpy(tree_draws_original, Engine<const void*, 0x1120690>(), sizeof(tree_draws_original));
    FillTreeDraws(std::make_integer_sequence<uint32_t, 8>{});
    for (const auto& patch : Patches_) selected.push_back(&patch);
    return true;
}
}

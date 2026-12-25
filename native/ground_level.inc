// Ground mesh without level changes (docs/REMASTER-GROUND.md) in the Ubisoft History image. Render only: heights
// for picking, building and the simulation come from the map, never from the drawn grid.
//
// The engine draws the ground in blocks of 32 m with a grid of 1, 2, 4, 8, 16 or 32 m. The grid follows from 32
// distance classes by a fixed table, plus a fixed bonus of a block for its height range; the shape error does not
// count. Hills and sandbanks therefore jump at about 60, 110, 220, 440 and 890 m. With the finest entry in the
// whole table every block keeps its own heights: nothing to change, no edges to close between levels, and the
// ground, its material layers and the depth picture go on using the same vertices.

namespace ground_level {
constexpr size_t Table = 0x10b44, Classes = 32;
constexpr uint32_t Original[Classes] = {5,5,5,5,5,5,5,5,5,5,5,4,4,4,4,3,3,3,3,2,2,2,2,1,1,1,1,0,0,0,0,0};
constexpr uint32_t Finest[Classes] = {5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5};
struct Control { uint32_t size, version, fine, active, peak_index_bytes, frames, needed, steps; };
static_assert(sizeof(Control) == 32);
Control own{sizeof(Control), 1, 1, 0, 0, 0, 0, 0};
Control* control = &own;

// Only a table that is exactly the engine's or ours is touched; anything else stays as it is.
bool ours = false;
bool Take(uint32_t* table, const uint32_t* last) {
    return !memcmp(table, Original, sizeof(Original)) || (ours && !memcmp(table, last, sizeof(Original)));
}

// ---- The index buffer of the material layers ----
// The engine leaves out a layer when the buffer is full. The indices of every layer of every block are known before
// the first draw, so the need of this very frame is counted here. When it does not fit, the farthest classes go back
// one level each, never below the engine's own: first the ones at the end of the layers, the rest one by one.
constexpr uint32_t IndexBytes = 0x400000, Reserve = 0x20000, Slack = 0x60000;
constexpr size_t Bonuses = 4, Details = 4, Materials = 36, FarMaterials = 32;
struct Need { uint32_t bytes[Classes][Bonuses][Details]; };
uint32_t Level(uint32_t entry, uint32_t bonus) { return (std::min)(entry + bonus, 5u); }
uint32_t Detail(uint32_t level) { return (std::min)(5u - level, 3u); }                 // the engine's own cap
uint32_t Sum(const Need& need, const uint32_t* table) {
    uint32_t sum = 0;
    for (size_t c = 0; c < Classes; ++c) for (uint32_t b = 0; b < Bonuses; ++b) sum += need.bytes[c][b][Detail(Level(table[c], b))];
    return sum;
}
// Table with the first `steps` classes given back, counted from the far end of the layers.
bool Reduced(uint32_t steps, uint32_t end, uint32_t* table) {
    memcpy(table, Finest, sizeof(Finest));
    for (uint32_t level = 4; level != UINT32_MAX && steps; --level)
        for (uint32_t c = end; c-- && steps;) if (Original[c] <= level) { table[c] = level; --steps; }
    return !steps;
}
// Smallest number of steps that fits. Steps are taken back only with room to spare, so that nothing toggles.
uint32_t Fit(const Need& need, uint32_t end, uint32_t last, uint32_t* table) {
    for (uint32_t steps = 0;; ++steps) {
        const bool more = Reduced(steps, end, table);
        if (Sum(need, table) <= IndexBytes - Reserve - (steps < last ? Slack : 0) || !more) return steps;
    }
}

template<class T> T& At(unsigned char* object, size_t offset) { return *reinterpret_cast<T*>(object + offset); }
// Drawn are the materials 0..35 up to the class `near_end`, and only 32..35 from there to `end`.
void Count(unsigned char* block, uint32_t near_end, uint32_t end, Need& need) {
    const uint32_t cls = At<uint32_t>(block, 0), bonus = At<uint32_t>(block, 0x54);
    if (cls >= end || bonus >= Bonuses) return;
    const uint64_t layers = At<uint64_t>(block, 0x78);
    for (uint32_t m = cls < near_end ? 0 : FarMaterials; m < Materials; ++m) if (layers >> m & 1)
        for (size_t d = 0; d < Details; ++d) need.bytes[cls][bonus][d] += At<uint32_t>(block, 0x88 + m * 36 + d * 8) * 2 + 2;
}

using Choose = void(__thiscall*)(void*);
uint32_t table_now[Classes], steps_now = 0;
void __fastcall ChooseHook(unsigned char* renderer) {
    auto* table = &At<uint32_t>(renderer, Table);
    const auto choose = Native<Choose>(0x938c70);
    const bool known = Take(table, table_now), fine = known && control->fine;
    if (known) memcpy(table, fine ? Finest : Original, sizeof(Original));
    memcpy(table_now, table, sizeof(table_now));
    ours = known;
    choose(renderer);
    if (fine) {
        auto* scene = Native<unsigned char*(__cdecl*)()>(0x8a5620)();
        const uint32_t count = At<uint32_t>(scene, 0x344), near_end = At<uint32_t>(renderer, 0x1c57ac),
                       end = (std::min)(At<uint32_t>(renderer, 0x1c57b4), uint32_t{Classes});
        auto** blocks = &At<unsigned char*>(scene, 0x234c);
        static Need need; memset(&need, 0, sizeof(need));
        // The scene's list holds every block of the map; only those in the renderer's list are in view and drawn.
        const uint32_t seen = At<uint32_t>(renderer, 0x1c17a0);
        for (uint32_t i = 0; i < seen; ++i) Count(At<unsigned char*>(renderer, 0x1c17a4 + i * 4), near_end, end, need);
        steps_now = Fit(need, end, steps_now, table_now);
        if (steps_now) {
            // Same rule as the engine's loop, for the blocks that it gave the finest table's level.
            for (uint32_t i = 0; i < count; ++i) {
                auto* block = blocks[i];
                const uint32_t cls = At<uint32_t>(block, 0), bonus = At<uint32_t>(block, 0x54);
                if (cls >= Classes || bonus > 5 || At<uint32_t>(block, 4) != 5) continue;
                const uint32_t level = Level(table_now[cls], bonus);
                At<uint32_t>(block, 4) = level; At<uint32_t>(block, 0x58) = Detail(level); At<unsigned char>(block, 0x27) = !level;
            }
            memcpy(table, table_now, sizeof(table_now));                         // the edges to neighbours read it
        }
        control->needed = (std::max)(control->needed, Sum(need, Finest));
    } else steps_now = 0;
    control->active = fine; control->steps = steps_now;
    // Bytes in use of the engine's index buffer, for measurements.
    if (auto* indices = *Native<unsigned char**>(0x137a028))
        control->peak_index_bytes = (std::max)(control->peak_index_bytes, At<uint32_t>(indices, 0x24));
    ++control->frames;
}

const Patch Site = {0x8b734f, {0xe8,0x1c,0x19,0x08,0x00}, &ChooseHook};
struct Guard { uintptr_t va; unsigned char size, bytes[12]; };
const Guard Guards[] = {
    {0x8b7349, 6, {0x8b,0x8d,0xc0,0xfe,0xff,0xff}},                             // renderer in ECX
    {0x938c70, 12, {0x55,0x8b,0xec,0x83,0xe4,0xf8,0x83,0xec,0x6c,0x53,0x56,0x57}},
    {0x938dc9, 7, {0x8b,0x8c,0x83,0x44,0x0b,0x01,0x00}},                        // class to level
    {0x938dd5, 3, {0x03,0x4e,0x54}},                                            // the bonus of the block
    {0x938dc7, 2, {0x89,0x06}},                                                 // the class goes into the block
    {0x938de8, 3, {0x83,0xf9,0x05}},                                            // finest level
    {0x938e2c, 6, {0x83,0x7e,0x58,0x03,0x76,0x07}},                             // cap of the detail of the layers
    {0x938d36, 6, {0x8b,0x8e,0x44,0x03,0x00,0x00}}, {0x938d5e, 6, {0x8d,0x86,0x4c,0x23,0x00,0x00}}, // all blocks
    {0x939092, 7, {0x89,0x8c,0x83,0xa4,0x17,0x1c,0x00}}, {0x93c8ff, 6, {0x39,0x8e,0xa0,0x17,0x1c,0x00}}, // blocks in view: filled, drawn
    {0x8a5620, 4, {0x55,0x8b,0xec,0xa1}},
    {0x93c26b, 7, {0x8b,0x8c,0x8b,0x44,0x0b,0x01,0x00}},                        // the second reader, one level coarser
    {0x92821b, 12, {0xc7,0x87,0x44,0x0b,0x01,0x00,0x05,0x00,0x00,0x00,0xc7,0x87}},
    {0x92356f, 5, {0x8b,0x41,0x58,0x8d,0x14}},                                  // indices by layer and detail
    {0x923578, 7, {0x03,0xb4,0x0a,0x88,0x00,0x00,0x00}},
    {0x93c94b, 6, {0x3b,0x86,0xac,0x57,0x1c,0x00}},                             // end of the classes with all layers
    {0x93cd9c, 6, {0x3b,0x86,0xb4,0x57,0x1c,0x00}},                             // end of the classes with the last four
    {0x923337, 3, {0x6a,0x1f,0x51}}, {0x923375, 3, {0x6a,0x20,0x51}}, {0x9233ea, 3, {0x6a,0x23,0x51}},  // materials 31, 32, 35
    {0x8fc603, 7, {0x68,0x00,0x00,0x40,0x00,0x6a,0x01}},                        // size of the index buffer
    {0x9235ca, 5, {0x3d,0x00,0x00,0x40,0x00}},                                  // the engine's own limit of the index buffer
};
bool SitesMatch() {
    for (const auto& guard : Guards) if (memcmp(Native<const void*>(guard.va), guard.bytes, guard.size)) return false;
    // The 32 constants of the table, in order: MOV DWORD PTR [EDI+disp32],imm32.
    const auto* at = Native<const unsigned char*>(0x92821b);
    for (uint32_t i = 0; i < Classes; ++i, at += 10) {
        const uint32_t to = static_cast<uint32_t>(Table) + i * 4;
        if (at[0] != 0xc7 || at[1] != 0x87 || memcmp(at + 2, &to, 4) || memcmp(at + 6, &Original[i], 4)) return false;
    }
    return true;
}

// S7_FINE_GROUND=1 selects it. The Steam image is not mapped: there the ground stays original.
bool Append(std::vector<const Patch*>& selected) {
    bool wanted = false, laboratory = false;
    if (!VisualFlag(L"S7_FINE_GROUND", wanted) || !VisualFlag(L"S7_FINE_GROUND_LAB", laboratory)) {
        SetError(InvalidConfiguration); return false;
    }
    if (!wanted) return true;
    if (steam_history) { ReportLocalStatus("local-fine-ground-unavailable"); return true; }
    if (!SitesMatch()) { SetError(ChangedCallsite); return false; }
    if (laboratory) {                                                           // switch and counters for measurements
        if (const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Control), L"WePlayGroundLevel"))
            if (void* view = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Control))) {
                control = static_cast<Control*>(view); *control = own;
            }
    }
    selected.push_back(&Site);
    return true;
}
}

// Small things of the map while the game turn stands still (docs/REMASTER-LOD.md), both History images. Display
// objects only: nothing here is read by the simulation, saved, sent or drawn from a random number.
//
// The engine keeps display objects (props, piles, fences, people) per map cell and frees those that have not been
// marked as used for some seconds. It marks the objects of the cells in view when the game turn moves on, but its
// clock also runs while the game is paused. There the things in view grow old, and the next new cell in view lets the
// engine free them; they stay away until the next turn. This marks the objects of the cells in view, with the
// engine's own function, when their turn has not moved for a while. A running game never gets that far.

namespace keep_props {
constexpr double Interval = 500;                                                // ms; the engine frees after several s
constexpr uint32_t Kinds = 0x2c, MaxCells = 1u << 14;
constexpr size_t MapKinds = 0x80, CellTurn = 0x3c, CellIndex = 0x40, KindMark = 0x20;
double* marked = nullptr;                                                       // clock of the last mark per cell

using Update = void(__thiscall*)(unsigned char*, unsigned char*, uint32_t);
using Mark = void(__thiscall*)(void*, unsigned char*);
void __fastcall UpdateHook(unsigned char* map, void*, unsigned char* cell, uint32_t changed) {
    const uint32_t before = *reinterpret_cast<uint32_t*>(cell + CellTurn);
    Engine<Update, 0x7fa3a0>()(map, cell, changed);
    const uint32_t index = *reinterpret_cast<uint32_t*>(cell + CellIndex);
    if (index >= MaxCells) return;
    const double now = *Engine<const double*, 0x1379e90>();
    double& last = marked[index];
    if (*reinterpret_cast<uint32_t*>(cell + CellTurn) != before) { last = now; return; }    // the engine has marked it
    if (now >= last && now - last < Interval) return;
    // Cells that came due together (a pause, a jump of the camera) spread over the interval from the second time on.
    last = now - Interval * (index % 8) / 16;
    for (uint32_t i = 0; i < Kinds; ++i)
        if (void* kind = reinterpret_cast<void**>(map + MapKinds)[i])
            reinterpret_cast<Mark>((*reinterpret_cast<uintptr_t**>(kind))[KindMark / 4])(kind, cell);
}

#ifndef S7_GOLD_STARTUP
const Patch Site = {0x81c881, {0xe8,0x1a,0xdb,0xfd,0xff}, &UpdateHook};
struct Guard { uintptr_t va; unsigned char size, bytes[20]; };
const Guard Guards[] = {
    {0x81c86d, 20, {0xc6,0x44,0x24,0x14,0x00,0x80,0x7b,0x34,0x00,0xff,0x74,0x24,0x14,0x8b,0x4c,0x24,0x10,0x53,0x74,0x55}},
    {0x7fa3a0, 8, {0x55,0x8b,0xec,0x51,0x8b,0xc1,0x8b,0x0d}},
    {0x7fa3c9, 3, {0x3b,0x4b,0x3c}},                                            // turn of the cell
    {0x7fa2a1, 6, {0x8d,0xb8,0x80,0x00,0x00,0x00}},                             // kinds of things
    {0x7fa256, 14, {0x75,0x0e,0x80,0x78,0x18,0x00,0x75,0x08,0x8b,0x01,0x56,0xff,0x50,0x20}},   // the engine's own mark
    {0x7f9fa9, 3, {0x8b,0x46,0x40}},                                            // index of the cell
};
#else
// Gold: map, cell and flag on the stack, removed by the function.
void __stdcall GoldUpdate(unsigned char* map, unsigned char* cell, uint32_t changed) { UpdateHook(map, nullptr, cell, changed); }
const Patch Site = {0x77df60, {0xe8,0xcb,0x90,0xfd,0xff}, &GoldUpdate};
struct Guard { uintptr_t va; unsigned char size, bytes[20]; };
const Guard Guards[] = {
    {0x77df4f, 17, {0x80,0x7e,0x34,0x00,0x74,0x58,0x8b,0x44,0x24,0x0c,0x8b,0x4c,0x24,0x08,0x50,0x56,0x51}},
    {0x757030, 3, {0x55,0x8b,0xec}}, {0x757038, 11, {0x8a,0x48,0x18,0x53,0x8b,0x5d,0x08,0x57,0x84,0xc9,0x74}},
    {0x757050, 6, {0x8b,0x7d,0x0c,0x3b,0x47,0x3c}}, {0x7570b6, 3, {0xc2,0x0c,0x00}},   // three arguments, turn of the cell
    {0x756f1b, 3, {0x83,0xeb,0x80}}, {0x756f43, 9, {0x46,0x83,0xc3,0x04,0x83,0xfe,0x2c,0x7c,0xd4}}, {0x756ec5, 7, {0x8b,0x8c,0xb7,0x80,0x00,0x00,0x00}},   // kinds of things
    {0x756ecc, 8, {0x8b,0x11,0x8b,0x42,0x20,0x53,0xff,0xd0}},   // the engine's own mark
    {0x756e23, 3, {0x8b,0x46,0x40}},   // index of the cell
};
#endif
bool SitesMatch() {
    for (const auto& guard : Guards) if (memcmp(Native<const void*>(guard.va), guard.bytes, guard.size)) return false;
    // The mark reads the clock and stores it in the object.
#ifndef S7_GOLD_STARTUP
    const auto* at = Engine<const unsigned char*, 0x8012b3>();                       // MOVSD
    const unsigned char load[] = {0xf2,0x0f,0x10,0x05}, store[] = {0xf2,0x0f,0x11,0x46,0x28};
    constexpr size_t stored = 13;
#else
    const auto* at = Native<const unsigned char*>(0x75bc90);                         // FLD, FSTP
    const unsigned char load[] = {0xdd,0x05}, store[] = {0xdd,0x5e,0x28};
    constexpr size_t stored = 8;
#endif
    const auto clock = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(Engine<const void*, 0x1379e90>()));
    return !memcmp(at, load, sizeof(load)) && !memcmp(at + sizeof(load), &clock, 4) && !memcmp(at + stored, store, sizeof(store));
}

// S7_KEEP_PROPS=1 selects it.
bool Append(std::vector<const Patch*>& selected) {
    bool wanted = false;
    if (!VisualFlag(L"S7_KEEP_PROPS", wanted)) { SetError(InvalidConfiguration); return false; }
    if (!wanted) return true;
    if (!SitesMatch()) { SetError(ChangedCallsite); return false; }
    static double table[MaxCells];
    marked = table;
    selected.push_back(&Site);
    return true;
}
}

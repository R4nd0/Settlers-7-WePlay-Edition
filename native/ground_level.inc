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
struct Control { uint32_t size, version, fine, active, peak_index_bytes, frames, reserved[2]; };
static_assert(sizeof(Control) == 32);
Control own{sizeof(Control), 1, 1, 0, 0, 0, {}};
Control* control = &own;

// Only a table that is exactly the engine's or ours is touched; anything else stays as it is.
bool Apply(uint32_t* table, bool fine) {
    const auto* wanted = fine ? Finest : Original;
    if (!memcmp(table, wanted, sizeof(Original))) return fine;
    if (memcmp(table, fine ? Original : Finest, sizeof(Original))) return false;
    memcpy(table, wanted, sizeof(Original));
    return fine;
}

using Choose = void(__thiscall*)(void*);
void __fastcall ChooseHook(unsigned char* renderer) {
    control->active = Apply(reinterpret_cast<uint32_t*>(renderer + Table), control->fine != 0);
    // Bytes in use of the engine's 4 MiB index buffer of the material layers; it leaves a layer out when full.
    if (const auto* indices = *Native<const unsigned char* const*>(0x137a028))
        control->peak_index_bytes = (std::max)(control->peak_index_bytes, *reinterpret_cast<const uint32_t*>(indices + 0x24));
    ++control->frames;
    Native<Choose>(0x938c70)(renderer);
}

const Patch Site = {0x8b734f, {0xe8,0x1c,0x19,0x08,0x00}, &ChooseHook};
struct Guard { uintptr_t va; unsigned char size, bytes[12]; };
const Guard Guards[] = {
    {0x8b7349, 6, {0x8b,0x8d,0xc0,0xfe,0xff,0xff}},                             // renderer in ECX
    {0x938c70, 12, {0x55,0x8b,0xec,0x83,0xe4,0xf8,0x83,0xec,0x6c,0x53,0x56,0x57}},
    {0x938dc9, 7, {0x8b,0x8c,0x83,0x44,0x0b,0x01,0x00}},                        // class to level
    {0x938dd5, 3, {0x03,0x4e,0x54}},                                            // the bonus of the block
    {0x938de8, 3, {0x83,0xf9,0x05}},                                            // finest level
    {0x93c26b, 7, {0x8b,0x8c,0x8b,0x44,0x0b,0x01,0x00}},                        // the second reader, one level coarser
    {0x92821b, 12, {0xc7,0x87,0x44,0x0b,0x01,0x00,0x05,0x00,0x00,0x00,0xc7,0x87}},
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

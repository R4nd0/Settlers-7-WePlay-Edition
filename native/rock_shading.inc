// One look of rocks and cliffs at every distance (docs/REMASTER-MATERIALS.md), Ubisoft History image. Drawing only.
//
// The engine gives each mesh of a rock a program by its level of detail. From level 1 on the detail picture is missing,
// from level 2 on the cover, the shine and the view as well: a rock gets lighter and softer the moment its mesh changes.
// The levels carry the same four pictures and parameters, so here each level is set up as the nearest one: the engine's
// own branch for level 0 copies and binds everything. A mesh without all of it keeps the program of its level.
// The number of the level stays in the sorting key and goes to the host in the unused fourth part of c33.

namespace rock_shading {
bool Complete(const unsigned char* material) {
    auto at = [](const unsigned char* from, size_t offset) { return *reinterpret_cast<const unsigned char* const*>(from + offset); };
    const auto* effect = at(material, 0x28);
    const auto* textures = at(material, 0x2c);
    const auto* description = effect ? at(effect, 0x60) : nullptr;
    const auto* parameters = description ? at(description, 0x28) : nullptr;
    return parameters && at(parameters, 0x40) && at(parameters, 0x34)
        && textures && at(textures, 0x18) && at(textures, 0x1c) && at(textures, 0x20) && at(textures, 0x24);
}
// The level whose branch the engine takes.
uint32_t __fastcall Branch(const unsigned char* material, uint32_t level) { return !level || Complete(material) ? 0 : level; }
// Replaces MOV ECX,EDX / SUB ECX,0; the engine's JE follows. EDI the material, EDX the level, EAX in use.
__declspec(naked) void BranchHook() {
    __asm {
        push eax
        push edx
        mov ecx, edi
        call Branch
        mov ecx, eax
        pop edx
        pop eax
        sub ecx, 0
        ret
    }
}
// Replaces AND EAX,FFFFFF00h in the branch for level 0: ECX the number times 4, the engine's stack +14 the level.
__declspec(naked) void LevelHook() {
    __asm {
        push edx
        fild dword ptr [esp+1ch]
        fstp dword ptr [edi+5ch]
        mov edx, [esp+1ch]
        cmp edx, 2
        jbe known
        mov edx, 2
    known:
        or ecx, edx
        pop edx
        and eax, 0ffffff00h
        ret
    }
}

const Patch Sites[] = {
    {0x9709a3, {0x8b,0xca,0x83,0xe9,0x00}, &BranchHook}, {0x970be3, {0x25,0x00,0xff,0xff,0xff}, &LevelHook},   // rock
    {0x970c12, {0x8b,0xca,0x83,0xe9,0x00}, &BranchHook}, {0x970e52, {0x25,0x00,0xff,0xff,0xff}, &LevelHook},   // sediment
};
struct Guard { uintptr_t va; unsigned char size, bytes[20]; };
const Guard Guards[] = {
    {0x970960, 4, {0x8b,0x38,0x8b,0xcf}},
    {0x970969, 6, {0x8b,0x47,0x28,0x8b,0x48,0x28}},  // effect of the material
    {0x9709a8, 9, {0x0f,0x84,0x4f,0x01,0x00,0x00,0x83,0xe9,0x01}},  // level 0, then level 1
    {0x970afd, 6, {0x8b,0x40,0x60,0x8b,0x58,0x28}},  // its parameters
    {0x970b36, 3, {0x8b,0x43,0x40}},
    {0x970b85, 3, {0x8b,0x43,0x34}},
    {0x970bac, 20, {0x8b,0x4f,0x2c,0x85,0xc9,0x74,0x24,0x8b,0x41,0x18,0x89,0x87,0x80,0x00,0x00,0x00,0x8b,0x41,0x1c,0x89}},  // four pictures
    {0x970bc0, 20, {0x87,0x84,0x00,0x00,0x00,0x8b,0x41,0x20,0x89,0x87,0x88,0x00,0x00,0x00,0x8b,0x41,0x24,0x89,0x87,0x8c}},
    {0x970bd4, 3, {0x00,0x00,0x00}},
    {0x970bd7, 12, {0x8b,0x4f,0x04,0x8b,0x47,0x04,0x83,0xe1,0x0f,0xc1,0xe1,0x02}},  // number and level
    {0x970be8, 11, {0x0b,0xc8,0x89,0x4f,0x04,0xc7,0x87,0xb4,0x00,0x00,0x00}},
    {0x970c17, 9, {0x0f,0x84,0x4f,0x01,0x00,0x00,0x83,0xe9,0x01}},  // the same for sediment
    {0x970d6c, 6, {0x8b,0x40,0x60,0x8b,0x58,0x28}},
    {0x970da5, 3, {0x8b,0x43,0x40}},
    {0x970df4, 3, {0x8b,0x43,0x34}},
    {0x970e1b, 20, {0x8b,0x4f,0x2c,0x85,0xc9,0x74,0x24,0x8b,0x41,0x18,0x89,0x87,0x80,0x00,0x00,0x00,0x8b,0x41,0x1c,0x89}},
    {0x970e2f, 20, {0x87,0x84,0x00,0x00,0x00,0x8b,0x41,0x20,0x89,0x87,0x88,0x00,0x00,0x00,0x8b,0x41,0x24,0x89,0x87,0x8c}},
    {0x970e43, 3, {0x00,0x00,0x00}},
    {0x970e46, 12, {0x8b,0x4f,0x04,0x8b,0x47,0x04,0x83,0xe1,0x0f,0xc1,0xe1,0x02}},
    {0x970e57, 11, {0x0b,0xc8,0x89,0x4f,0x04,0xc7,0x87,0xb4,0x00,0x00,0x00}},
    {0x970e70, 4, {0x8b,0x54,0x24,0x14}},  // level
};
bool SitesMatch() {
    for (const auto& guard : Guards) if (memcmp(Native<const void*>(guard.va), guard.bytes, guard.size)) return false;
    return true;
}

// S7_ROCK_SHADING=1 selects it. The Steam image is not mapped: there the game stays original.
bool Append(std::vector<const Patch*>& selected) {
    bool wanted = false;
    if (!VisualFlag(L"S7_ROCK_SHADING", wanted)) { SetError(InvalidConfiguration); return false; }
    if (!wanted) return true;
    if (steam_history) { ReportLocalStatus("local-rock-shading-unavailable"); return true; }
    if (!SitesMatch()) { SetError(ChangedCallsite); return false; }
    for (const auto& site : Sites) selected.push_back(&site);
    return true;
}
}

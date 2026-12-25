// Shadow casters of all cascades (docs/REMASTER-LOD.md). The engine collects the map cells for the cascades from the
// nearest on and leaves a cell that lies wholly inside one cascade out of all later ones. Its shadow can still
// fall into the next cascade: there it ended at a straight line that moved ahead of the camera. The five places
// that set the mark write 0 instead of 1; the mark is cleared every frame and has no other reader.
const unsigned char NoCellMark[] = {0x4c,0x13,0x00,0x00,0x00};
#define S7_CELL_MARK(va) {va, {0x4c,0x13,0x00,0x00,0x01}, NoCellMark, false, 5}
#ifndef S7_GOLD_STARTUP
const Patch ShadowCasterPatches[] = {
    S7_CELL_MARK(0x8b6c11), S7_CELL_MARK(0x8b6d4f), S7_CELL_MARK(0x8b6e8d), S7_CELL_MARK(0x8b6fcb), S7_CELL_MARK(0x8b729e)
};
#undef S7_CELL_MARK

// Each place is MOV BYTE [register + 134C], 1 behind "wholly inside" (compare with 1, jump over ten bytes and the two
// instructions that make the address).
bool ShadowCasterSites() {
    const unsigned char registers[] = {0x80, 0x82, 0x81, 0x80, 0x80};
    for (size_t i = 0; i < std::size(ShadowCasterPatches); ++i) {
        const auto* at = PatchAddress(ShadowCasterPatches[i]);
        if (at[-2] != 0xc6 || at[-1] != registers[i] || at[-10] != 0x75 || at[-9] != 0x0d || at[-11] != 0x01) return false;
    }
    return true;
}
#else
const Patch ShadowCasterPatches[] = {
    S7_CELL_MARK(0x7b12f3), S7_CELL_MARK(0x7b1343), S7_CELL_MARK(0x7b1393), S7_CELL_MARK(0x7b13e3), S7_CELL_MARK(0x7b14b2)
};
#undef S7_CELL_MARK

// Gold: MOV BYTE [renderer + cell + 134C], 1 behind the same comparison; the jump leaves out these eight bytes.
bool ShadowCasterSites() {
    const unsigned char registers[] = {0x0e, 0x0e, 0x0e, 0x06, 0x06};
    for (size_t i = 0; i < std::size(ShadowCasterPatches); ++i) {
        const auto* at = PatchAddress(ShadowCasterPatches[i]);
        if (at[-3] != 0xc6 || at[-2] != 0x84 || at[-1] != registers[i] || at[-5] != 0x75 || at[-4] != 0x08 || at[-6] != 0x01) return false;
    }
    return true;
}
#endif
// S7_SHADOW_CASTERS=1 selects them.
bool AppendShadowCasters(std::vector<const Patch*>& selected) {
    bool wanted = false;
    if (!VisualFlag(L"S7_SHADOW_CASTERS", wanted)) { SetError(InvalidConfiguration); return false; }
    if (!wanted) return true;
    if (!ShadowCasterSites()) { SetError(ChangedCallsite); return false; }
    for (const auto& patch : ShadowCasterPatches) selected.push_back(&patch);
    return true;
}

namespace {
// Synthetic Gold layout around 5A6967..5A69A6 (bytes from the 1.12.1396 image).
const unsigned char GoldInactiveConsumer[] = {
    0x80,0xbe,0x96,0x00,0x00,0x00,0x00,0x74,0x36,0x80,0x7b,0x34,0x00,0x75,0x1d,0x83,
    0x7e,0x04,0x01,0x75,0x17,0x8b,0x4f,0x2c,0x49,0xf6,0xc1,0x01,0x75,0x0e,0xc6,0x44,
    0x24,0x11,0x01,0xeb,0x1a,0xc6,0x44,0x24,0x13,0x00,0xeb,0xb3,0x83,0x7e,0x04,0x00,
    0xc6,0x44,0x24,0x11,0x00,0x75,0x08,0x6a,0x32,0xff,0x15};
bool GoldBackgroundPacingCases() {
    auto* at = reinterpret_cast<unsigned char*>(image + 0x1a6967);
    memcpy(at, GoldInactiveConsumer, sizeof(GoldInactiveConsumer));
    std::vector<Patch> patches;
    if (!GoldBackgroundPacingPatches(patches) || patches.size() != 1 || patches[0].at != at + 7) return false;
    if (!Write(patches[0], true) || at[7] != 0xeb || at[8] != 0x36) return false;
    if (memcmp(at, GoldInactiveConsumer, 7) || memcmp(at + 9, GoldInactiveConsumer + 9, sizeof(GoldInactiveConsumer) - 9))
        return false;
    if (!Write(patches[0], false) || memcmp(at, GoldInactiveConsumer, sizeof(GoldInactiveConsumer))) return false;
    // Any changed guard byte (flag test, branch, Sleep push/call) is refused.
    for (size_t offset : {size_t{0}, size_t{2}, size_t{6}, size_t{7}, size_t{0x37}, size_t{0x3a}}) {
        at[offset] ^= 1;
        std::vector<Patch> rejected;
        const bool refused = !GoldBackgroundPacingPatches(rejected) && rejected.empty();
        at[offset] ^= 1;
        if (!refused) return false;
    }
    return true;
}
}  // namespace

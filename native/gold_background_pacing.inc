// Full frame rate without focus, Gold 1.12.1396 (same mechanism as the
// Ubisoft History BackgroundPacingPatch, see docs/BACKGROUND-FRAME-PACING.md).
// 5A6967 tests the application's inactive flag (+96), set by WM_ACTIVATE,
// WM_KILLFOCUS and WM_MOUSELEAVE. In single-player mode its consumer then
// calls Sleep(50) every frame at 5A699E. Only the JE at 5A696E becomes JMP to
// the continuation the focused path already takes; the flag and every other
// reader stay original.
bool GoldBackgroundPacingPatches(std::vector<Patch>& patches) {
    const unsigned char flag_test[] = {0x80,0xbe,0x96,0x00,0x00,0x00,0x00};
    const unsigned char sleep_call[] = {0x6a,0x32,0xff,0x15};
    if (memcmp(reinterpret_cast<void*>(image + 0x1a6967), flag_test, sizeof(flag_test))
        || memcmp(reinterpret_cast<void*>(image + 0x1a699e), sleep_call, sizeof(sleep_call))) return false;
    const unsigned char before[] = {0x74,0x36};
    const unsigned char after[] = {0xeb,0x36};
    return AddBytes(patches, 0x1a696e, before, after, sizeof(before));
}

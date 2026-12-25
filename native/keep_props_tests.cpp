// Guards, selection and hook of the marks for display objects on synthetic memory. No engine code, no game data.
#include "offline_bootstrap.cpp"
#include <cstdio>
void ReportLocalStatus(const char*) {}

namespace {
int checks = 0, failures = 0, updates = 0, marks = 0;
uint32_t turn = 1, seen_changed = 0; void* seen_kind = nullptr; unsigned char* seen_cell = nullptr;
void check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; printf("failed: %s\n", what); } }
void __fastcall EngineUpdate(unsigned char*, void*, unsigned char* cell, uint32_t changed) {
    ++updates; seen_changed = changed; *reinterpret_cast<uint32_t*>(cell + 0x3c) = turn;
}
void __fastcall EngineMark(void* kind, void*, unsigned char* cell) { ++marks; seen_kind = kind; seen_cell = cell; }
unsigned char* At(uintptr_t va) { return PatchAddress(Patch{va, {}, nullptr}); }
void Fill() {
    using namespace keep_props;
    for (const auto& guard : Guards) memcpy(At(guard.va), guard.bytes, guard.size);
    const unsigned char load[] = {0xf2,0x0f,0x10,0x05}, store[] = {0xf2,0x0f,0x11,0x46,0x28};
    const auto clock = static_cast<uint32_t>(NativeVA(0x1379e90));
    memcpy(At(0x8012b3), load, 4); memcpy(At(0x8012b7), &clock, 4); memcpy(At(0x8012c0), store, 5);
    memcpy(PatchAddress(Site), Site.original, 5);
}
}

int main() {
    using namespace keep_props;
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x1106000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!memory) return 2;
    image_base = reinterpret_cast<uintptr_t>(memory);
    std::vector<const Patch*> selected;
    SetEnvironmentVariableW(L"S7_KEEP_PROPS", nullptr);
    check(Append(selected) && selected.empty(), "off without the variable, on foreign bytes");
    SetEnvironmentVariableW(L"S7_KEEP_PROPS", L"0"); check(Append(selected) && selected.empty(), "off");
    for (const wchar_t* bad : {L"", L"2", L"01", L"on"}) {
        SetEnvironmentVariableW(L"S7_KEEP_PROPS", bad); check(!Append(selected) && selected.empty(), "bad value");
    }
    SetEnvironmentVariableW(L"S7_KEEP_PROPS", L"1");
    check(!Append(selected) && selected.empty(), "changed sites are refused");
    Fill();
    check(Append(selected) && selected.size() == 1 && selected[0] == &Site && marked, "selected");
    for (const auto& guard : Guards) {
        At(guard.va)[1] ^= 1; selected.clear();
        check(!Append(selected) && selected.empty(), "each guard counts"); At(guard.va)[1] ^= 1;
    }
    for (const uintptr_t va : {0x8012b3u, 0x8012b7u, 0x8012c4u}) {
        At(va)[0] ^= 1; selected.clear(); check(!Append(selected) && selected.empty(), "the mark counts"); At(va)[0] ^= 1;
    }
    steam_history = true; selected.clear(); check(Append(selected) && selected.empty(), "Steam stays original"); steam_history = false;

    auto* site = PatchAddress(Site); int32_t to = 0;
    check(WritePatch(Site, false), "patch"); memcpy(&to, site + 1, 4);
    check(site[0] == 0xe8 && site + 5 + to == reinterpret_cast<unsigned char*>(&UpdateHook), "call target");
    check(WritePatch(Site, true) && !memcmp(site, Site.original, 5), "restored");

    auto* entry = At(0x7fa3a0); entry[0] = 0xe9;
    to = static_cast<int32_t>(reinterpret_cast<unsigned char*>(&EngineUpdate) - (entry + 5)); memcpy(entry + 1, &to, 4);
    uintptr_t table[16]{}; table[8] = reinterpret_cast<uintptr_t>(&EngineMark);
    uintptr_t* kinds[2] = {table, table};
    alignas(4) unsigned char map[MapKinds + Kinds * 4 + 4]{}, cell[0x2a8]{}, other[0x2a8]{};
    memset(map + sizeof(map) - 4, 0xcd, 4);                                     // behind the last kind
    reinterpret_cast<void**>(map + MapKinds)[3] = &kinds[0]; reinterpret_cast<void**>(map + MapKinds)[Kinds - 1] = &kinds[1];
    *reinterpret_cast<uint32_t*>(cell + CellIndex) = 8; *reinterpret_cast<uint32_t*>(other + CellIndex) = 15;
    double& clock = *reinterpret_cast<double*>(At(0x1379e90));
    const auto frame = [&](unsigned char* c, double at) { clock = at * 1000; marks = 0; UpdateHook(map, nullptr, c, 0xabcd01); return marks; };
    check(frame(cell, 10) == 0 && updates == 1 && seen_changed == 0xabcd01, "a new turn: the engine marks");
    for (double at = 10.05; at < 10.45; at += .05) check(!frame(cell, at), "not yet due");
    check(frame(cell, 10.51) == 2 && seen_kind == &kinds[1] && seen_cell == cell, "each kind once");
    check(!frame(cell, 10.6) && !frame(cell, 10.95) && frame(cell, 11.02) == 2, "again after the interval");
    for (int i = 0; i < 100; ++i) { ++turn; check(!frame(cell, 20 + i * .2), "running game: never"); }
    check(!frame(cell, 39.9 + .3) && frame(cell, 40.4) == 2, "pause after a running game");
    frame(other, 40);
    check(frame(other, 50) == 2 && !frame(other, 50.05) && frame(other, 50.3) == 2 && !frame(other, 50.5), "spread");
    check(frame(cell, 1) == 2 && !frame(cell, 1.2), "clock of another world starts lower");
    *reinterpret_cast<uint32_t*>(cell + CellIndex) = MaxCells;
    const int before = updates; check(!frame(cell, 99) && updates == before + 1, "foreign index: only the engine");
    printf("keep props: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

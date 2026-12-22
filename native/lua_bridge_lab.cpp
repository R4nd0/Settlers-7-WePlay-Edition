// WePlayLuaBridgeLab.dll: laboratory-only Lua bridge for an owned, isolated
// S7 client: Ubisoft History 1.12.1395, Steam History (decoded image) or
// Gold 1.12.1396. The profile is chosen from the loaded image's PE time stamp
// and size, and every address it uses is guarded by original bytes.
//
// It replaces only the game's PeekMessageW import slot (atomic pointer write).
// Gold reads that slot once, on entering its frame loop: a bridge that arrives
// in the menu was never called. There it replaces the pointer of the frame
// clock instead, which the loop reads and calls once per frame.
// A worker thread polls <case>/lua-bridge.private.request. When the original
// main loop finds an empty message queue -- the point between two frames,
// outside any Lua execution -- the main thread runs one pending chunk in the
// UI "LocalState" under lua_pcall. The answer is written atomically to
// <case>/lua-bridge-<sequence>.private.response.
// Nothing runs while the original script-reload flag is pending.
#include <windows.h>
#include <intrin.h>
#include <cstdio>
#include <string>
#include "lua_bridge_core.h"

namespace {

constexpr uintptr_t Preferred = 0x400000;

struct Guard { uintptr_t va; unsigned char bytes[12]; size_t length; };
struct Profile {
    const char* edition; DWORD stamp, size;
    uintptr_t peek_slot, peek_returns[2], application_global, local_state, reload_flag;
    uintptr_t load, reader, pcall, settop;
    Guard guards[10]; size_t guard_count;
    uintptr_t clock_slot, clock_return;  // Gold: called instead of peek_slot
};
#define API_GUARDS(load, reader, pcall, settop) \
    {load,   {0x53,0x8b,0xdc,0x83,0xec,0x08,0x83,0xe4,0xf8,0x83,0xc4,0x04}, 12}, \
    {reader, {0x55,0x8b,0xec,0x8b,0x45,0x0c,0x8b,0x48,0x04,0x85,0xc9,0x75}, 12}, \
    {pcall,  {0x55,0x8b,0xec,0x8b,0x45,0x08,0x8b,0x4d,0x14,0x53,0x56,0x8b}, 12}, \
    {settop, {0x55,0x8b,0xec,0x8b,0x55,0x0c,0x85,0xd2,0x7c,0x58,0x53,0x56}, 12}
const Profile Profiles[] = {
    {"history-ubisoft", 0x5d1b15c1, 0x10e7000, 0x105156C, {0xEC7577, 0}, 0x13789A4, 0x1B8, 0x1C0,
     0x4714D0, 0x44B3C0, 0x446500, 0x44C570,
     {API_GUARDS(0x4714D0, 0x44B3C0, 0x446500, 0x44C570),
      {0x4C74E3, {0xa1,0xa4,0x89,0x37,0x01,0x5d,0xc3}, 7},              // application getter
      {0xEC7571, {0xff,0x15,0x6c,0x15,0x05,0x01,0x85,0xc0}, 8},         // main-loop PeekMessageW
      {0x52CB0D, {0x8b,0xb7,0xb8,0x01,0x00,0x00}, 6},                    // LocalState read
      {0x52CAF3, {0x80,0xbf,0xc0,0x01,0x00,0x00,0x00}, 7}}, 8, 0, 0},          // reload flag test
    // Steam: sites located in the decoded image of an owned lab client (2026-12-01).
    {"history-steam", 0x5d305b24, 0x1106000, 0x104F5A4, {0xEC6C67, 0}, 0x1375A94, 0x1B8, 0x1C0,
     0x4714E0, 0x44B3D0, 0x446510, 0x44C580,
     {API_GUARDS(0x4714E0, 0x44B3D0, 0x446510, 0x44C580),
      {0x4C7613, {0xa1,0x94,0x5a,0x37,0x01,0x5d,0xc3}, 7},
      {0xEC6C61, {0xff,0x15,0xa4,0xf5,0x04,0x01,0x85,0xc0}, 8},
      {0x52C06D, {0x8b,0xb7,0xb8,0x01,0x00,0x00}, 6},
      {0x52C053, {0x80,0xbf,0xc0,0x01,0x00,0x00,0x00}, 7}}, 8, 0, 0},
    // Gold loads PeekMessageW into EBX once (the loop jumps back to 0x40D403); 0x40D463 reads the clock each frame.
    {"gold", 0x4d8744d4, 0xdc4000, 0xEBF940, {0x40D412, 0x40D442}, 0x10F8310, 0x1BC, 0x1C4,
     0xBFB350, 0xBD3A50, 0xBCE030, 0xBD4F00,
     {API_GUARDS(0xBFB350, 0xBD3A50, 0xBCE030, 0xBD4F00),
      {0x40D3DC, {0x8b,0x3d,0x10,0x83,0x0f,0x01}, 6},                    // mov edi,[application]
      {0x40D3FD, {0x8b,0x1d,0x40,0xf9,0xeb,0x00}, 6},                    // mov ebx,[PeekMessageW]
      {0x40D463, {0xff,0x15,0x54,0xbc,0x09,0x01,0x2b,0x44,0x24,0x20}, 10},  // call [clock]; sub eax,[esp+20]
      {0x40D4D9, {0x0f,0x85,0x24,0xff,0xff,0xff}, 6},                    // jne 0x40D403
      {0x59704B, {0x8b,0xb7,0xbc,0x01,0x00,0x00}, 6},
      {0x597031, {0x80,0xbf,0xc4,0x01,0x00,0x00,0x00}, 7}}, 10, 0x109BC54, 0x40D469},
};
#undef API_GUARDS
const Profile* profile = nullptr;

#pragma pack(push, 1)
struct Config { uint32_t size, version, flags; wchar_t directory[260]; };
#pragma pack(pop)
static_assert(sizeof(Config) == 532, "Fixed initializer ABI");

using PeekMessageFn = BOOL (WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);
volatile LONG initialized = 0, stopping = 0;
PeekMessageFn original_peek = nullptr;
using ClockFn = unsigned __int64 (*)();  // no arguments, result in edx:eax
ClockFn original_clock = nullptr;
LuaBridge::Api api{};
std::wstring directory;
// All file I/O runs on the bridge's own worker thread. The main thread only
// checks `stage` once per frame. Hand-over: worker writes the request, then
// stage=Pending; main writes the result, then stage=Answered; worker writes
// the response file, then stage=Idle. Interlocked operations order the data.
enum Stage : LONG { Idle = 0, Pending = 1, Answered = 2 };
volatile LONG stage = Idle;
uint32_t request_sequence = 0, last_sequence = 0;
std::string request_code;
LuaBridge::Result request_result;
volatile LONG main_thread = 0, state_present = 0;
volatile LONG64 ticks = 0, executed = 0;

template<class T> T At(uintptr_t va) { return reinterpret_cast<T>(va); }  // image is verified at Preferred

bool ReadAll(const std::wstring& path, std::string& bytes, size_t limit) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 && static_cast<uint64_t>(size.QuadPart) <= limit;
    if (ok) {
        bytes.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) && read == bytes.size();
    }
    CloseHandle(file);
    return ok;
}

bool WriteAtomic(const std::wstring& path, const std::string& bytes) {
    const std::wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
        && written == bytes.size();
    CloseHandle(file);
    return ok && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

void WriteLive() {
    char text[320];
    snprintf(text, sizeof(text), "{\"format\":\"s7-lua-bridge-live-v1\",\"edition\":\"%s\",\"installed\":%s,\"main_thread\":%ld,"
        "\"ticks\":%lld,\"executed\":%lld,\"last_sequence\":%u,\"state_present\":%s}",
        profile ? profile->edition : "", stopping ? "false" : "true", main_thread, static_cast<long long>(ticks), static_cast<long long>(executed),
        last_sequence, state_present ? "true" : "false");
    WriteAtomic(directory + L"\\lua-bridge-live.private.json", text);
}

// Main thread, once per frame between frames. No file I/O, no allocation
// unless a request is pending.
void Tick() {
    InterlockedIncrement64(&ticks);
    const LONG thread = static_cast<LONG>(GetCurrentThreadId());
    InterlockedCompareExchange(&main_thread, thread, 0);
    if (main_thread != thread || stopping) return;
    const uintptr_t application = *At<const uintptr_t*>(profile->application_global);
    void* L = application ? *reinterpret_cast<void* const*>(application + profile->local_state) : nullptr;
    const bool reload = application && *reinterpret_cast<const uint8_t*>(application + profile->reload_flag) != 0;
    InterlockedExchange(&state_present, L != nullptr && !reload);
    if (InterlockedCompareExchange(&stage, Pending, Pending) != Pending) return;
    if (reload) return;  // keep the request pending until the original reload finishes
    LuaBridge::Result result;
    if (!L) result.status = LuaBridge::NoState;
    else { result = LuaBridge::Execute(api, L, request_code); InterlockedIncrement64(&executed); }
    request_result = std::move(result);
    InterlockedExchange(&stage, Answered);
}

DWORD WINAPI Worker(void*) {
    DWORD last_live = 0;
    const std::wstring request_path = directory + L"\\lua-bridge.private.request";
    while (!stopping) {
        const LONG current = InterlockedCompareExchange(&stage, Idle, Idle);
        if (current == Answered) {
            last_sequence = request_sequence;
            WriteAtomic(directory + L"\\lua-bridge-" + std::to_wstring(request_sequence) + L".private.response",
                LuaBridge::EncodeResponse(request_sequence, request_result));
            InterlockedExchange(&stage, Idle);
            WriteLive();
        } else if (current == Idle && GetFileAttributesW(request_path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::string raw, code;
            uint32_t sequence = 0;
            if (ReadAll(request_path, raw, sizeof(LuaBridge::RequestHeader) + LuaBridge::MaxCode)) {
                if (LuaBridge::ParseRequest(raw.data(), raw.size(), sequence, code)) {
                    if (sequence > last_sequence) {
                        request_sequence = sequence; request_code = std::move(code);
                        InterlockedExchange(&stage, Pending);
                    }
                } else if (raw.size() >= sizeof(LuaBridge::RequestHeader)) {
                    // Answer a malformed request only when it carries a fresh sequence.
                    LuaBridge::RequestHeader header{};
                    memcpy(&header, raw.data(), sizeof(header));
                    if (header.magic == LuaBridge::RequestMagic && header.sequence > last_sequence) {
                        LuaBridge::Result bad; bad.status = LuaBridge::BadRequest;
                        last_sequence = header.sequence;
                        WriteAtomic(directory + L"\\lua-bridge-" + std::to_wstring(header.sequence) + L".private.response",
                            LuaBridge::EncodeResponse(header.sequence, bad));
                    }
                }
            }
        }
        const DWORD now = GetTickCount();
        if (now - last_live >= 1000) { last_live = now; WriteLive(); }
        Sleep(current == Pending ? 5 : 25);
    }
    WriteLive();
    return 0;
}

BOOL WINAPI HookPeekMessageW(LPMSG message, HWND window, UINT first, UINT last, UINT remove) {
    const BOOL got = original_peek(message, window, first, last, remove);
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    if (!got && (caller == profile->peek_returns[0] || (profile->peek_returns[1] && caller == profile->peek_returns[1]))) Tick();
    return got;
}

unsigned __int64 HookClock() {
    const auto now = original_clock();
    if (reinterpret_cast<uintptr_t>(_ReturnAddress()) == profile->clock_return) Tick();
    return now;
}

// The slot this edition's bridge takes, and its hook.
uintptr_t Slot() { return profile->clock_slot ? profile->clock_slot : profile->peek_slot; }
void* Hook() { return profile->clock_slot ? reinterpret_cast<void*>(&HookClock) : reinterpret_cast<void*>(&HookPeekMessageW); }
bool Code(const void* address) {
    MEMORY_BASIC_INFORMATION info{};
    return address && VirtualQuery(address, &info, sizeof(info)) == sizeof(info) && info.State == MEM_COMMIT
        && (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

}  // namespace

// Result codes: 1 installed; 2 repeated; 3 bad config; 4 image/guards differ;
// 5 slot already changed (PeekMessageW) or no function (clock); 6 protection failure.
extern "C" __declspec(dllexport) DWORD __stdcall WePlayLuaBridgeInitialize(const Config* config) {
    if (InterlockedCompareExchange(&initialized, 1, 0) != 0) return 2;
    if (!config || config->size != sizeof(Config) || config->version != 1 || config->flags != 0
        || wcsnlen(config->directory, 260) == 260) return 3;
    directory = config->directory;
    const DWORD attributes = GetFileAttributesW(directory.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) return 3;
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (image != Preferred) return 4;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    for (const auto& candidate : Profiles)
        if (nt->FileHeader.TimeDateStamp == candidate.stamp && nt->OptionalHeader.SizeOfImage == candidate.size) profile = &candidate;
    if (!profile) return 4;
    for (size_t n = 0; n < profile->guard_count; ++n)
        if (memcmp(At<const void*>(profile->guards[n].va), profile->guards[n].bytes, profile->guards[n].length) != 0) return 4;
    auto* slot = At<void**>(Slot());
    auto* real = profile->clock_slot ? *slot : reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "PeekMessageW"));
    if (!real || *slot != real || !Code(real)) return 5;
    api = {At<LuaBridge::Load>(profile->load), At<LuaBridge::PCall>(profile->pcall), At<LuaBridge::SetTop>(profile->settop),
           At<void*>(profile->reader)};
    if (profile->clock_slot) original_clock = reinterpret_cast<ClockFn>(real);
    else original_peek = reinterpret_cast<PeekMessageFn>(real);
    HANDLE worker = CreateThread(nullptr, 0, &Worker, nullptr, 0, nullptr);
    if (!worker) return 6;
    CloseHandle(worker);
    DWORD previous = 0, ignored = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &previous)) return 6;
    InterlockedCompareExchangePointer(slot, Hook(), real);
    VirtualProtect(slot, sizeof(void*), previous, &ignored);
    return *slot == Hook() ? 1 : 6;
}

// Restores the original pointer. The DLL stays loaded: a main-loop
// call may still be returning through the hook.
extern "C" __declspec(dllexport) DWORD __stdcall WePlayLuaBridgeShutdown(void*) {
    InterlockedExchange(&stopping, 1);
    if (!profile) return 6;
    auto* slot = At<void**>(Slot());
    void* original = profile->clock_slot ? reinterpret_cast<void*>(original_clock) : reinterpret_cast<void*>(original_peek);
    DWORD previous = 0, ignored = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &previous)) return 6;
    InterlockedCompareExchangePointer(slot, original, Hook());
    VirtualProtect(slot, sizeof(void*), previous, &ignored);
    return *slot == original ? 1 : 6;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }

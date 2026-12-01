// WePlayLuaBridgeLab.dll: laboratory-only Lua bridge for an owned, isolated
// Ubisoft History 1.12.1395 client (SHA-256 4ef51632...df64f).
//
// It replaces only the game's PeekMessageW import slot (atomic pointer write).
// A worker thread polls <case>/lua-bridge.private.request. When the original
// main loop at EC7571 finds an empty message queue -- the point between two
// frames, outside any Lua execution -- the main thread runs one pending chunk
// in the UI "LocalState"
// (application [13789A4] + 1B8) under lua_pcall. The answer is written
// atomically to <case>/lua-bridge-<sequence>.private.response.
// Nothing runs while the original script-reload flag (+1C0) is pending.
#include <windows.h>
#include <intrin.h>
#include <cstdio>
#include <string>
#include "lua_bridge_core.h"

namespace {

constexpr uintptr_t Preferred = 0x400000;
constexpr uintptr_t PeekSlot = 0x105156C, PeekReturn = 0xEC7577;
constexpr uintptr_t ApplicationGlobal = 0x13789A4, LocalStateOffset = 0x1B8, ReloadOffset = 0x1C0;

struct Guard { uintptr_t va; unsigned char bytes[12]; size_t length; };
const Guard Guards[] = {
    {0x4714D0, {0x53,0x8b,0xdc,0x83,0xec,0x08,0x83,0xe4,0xf8,0x83,0xc4,0x04}, 12},  // lua_load
    {0x44B3C0, {0x55,0x8b,0xec,0x8b,0x45,0x0c,0x8b,0x48,0x04,0x85,0xc9,0x75}, 12},  // string reader
    {0x446500, {0x55,0x8b,0xec,0x8b,0x45,0x08,0x8b,0x4d,0x14,0x53,0x56,0x8b}, 12},  // lua_pcall
    {0x44C570, {0x55,0x8b,0xec,0x8b,0x55,0x0c,0x85,0xd2,0x7c,0x58,0x53,0x56}, 12},  // lua_settop
    {0x4C74E3, {0xa1,0xa4,0x89,0x37,0x01,0x5d,0xc3}, 7},                             // application getter
    {0xEC7571, {0xff,0x15,0x6c,0x15,0x05,0x01,0x85,0xc0}, 8},                        // main-loop PeekMessageW
    {0x52CB0D, {0x8b,0xb7,0xb8,0x01,0x00,0x00}, 6},                                  // LocalState read
    {0x52CAF3, {0x80,0xbf,0xc0,0x01,0x00,0x00,0x00}, 7},                             // reload flag test
};

#pragma pack(push, 1)
struct Config { uint32_t size, version, flags; wchar_t directory[260]; };
#pragma pack(pop)
static_assert(sizeof(Config) == 532, "Fixed initializer ABI");

using PeekMessageFn = BOOL (WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);
volatile LONG initialized = 0, stopping = 0;
PeekMessageFn original_peek = nullptr;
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
    snprintf(text, sizeof(text), "{\"format\":\"s7-lua-bridge-live-v1\",\"installed\":%s,\"main_thread\":%ld,"
        "\"ticks\":%lld,\"executed\":%lld,\"last_sequence\":%u,\"state_present\":%s}",
        stopping ? "false" : "true", main_thread, static_cast<long long>(ticks), static_cast<long long>(executed),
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
    const uintptr_t application = *At<const uintptr_t*>(ApplicationGlobal);
    void* L = application ? *reinterpret_cast<void* const*>(application + LocalStateOffset) : nullptr;
    const bool reload = application && *reinterpret_cast<const uint8_t*>(application + ReloadOffset) != 0;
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
    if (!got && reinterpret_cast<uintptr_t>(_ReturnAddress()) == PeekReturn) Tick();
    return got;
}

}  // namespace

// Result codes: 1 installed; 2 repeated; 3 bad config; 4 image/guards differ;
// 5 PeekMessageW slot already changed; 6 protection failure.
extern "C" __declspec(dllexport) DWORD __stdcall WePlayLuaBridgeInitialize(const Config* config) {
    if (InterlockedCompareExchange(&initialized, 1, 0) != 0) return 2;
    if (!config || config->size != sizeof(Config) || config->version != 1 || config->flags != 0
        || wcsnlen(config->directory, 260) == 260) return 3;
    directory = config->directory;
    const DWORD attributes = GetFileAttributesW(directory.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) return 3;
    if (reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) != Preferred) return 4;
    for (const auto& guard : Guards)
        if (memcmp(At<const void*>(guard.va), guard.bytes, guard.length) != 0) return 4;
    auto* slot = At<void**>(PeekSlot);
    auto* real = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "PeekMessageW"));
    if (!real || *slot != real) return 5;
    api = {At<LuaBridge::Load>(0x4714D0), At<LuaBridge::PCall>(0x446500), At<LuaBridge::SetTop>(0x44C570),
           At<void*>(0x44B3C0)};
    original_peek = reinterpret_cast<PeekMessageFn>(real);
    HANDLE worker = CreateThread(nullptr, 0, &Worker, nullptr, 0, nullptr);
    if (!worker) return 6;
    CloseHandle(worker);
    DWORD previous = 0, ignored = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &previous)) return 6;
    InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(&HookPeekMessageW), real);
    VirtualProtect(slot, sizeof(void*), previous, &ignored);
    return *slot == reinterpret_cast<void*>(&HookPeekMessageW) ? 1 : 6;
}

// Restores the original import pointer. The DLL stays loaded: a main-loop
// call may still be returning through the hook.
extern "C" __declspec(dllexport) DWORD __stdcall WePlayLuaBridgeShutdown(void*) {
    InterlockedExchange(&stopping, 1);
    auto* slot = At<void**>(PeekSlot);
    DWORD previous = 0, ignored = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &previous)) return 6;
    InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(original_peek), reinterpret_cast<void*>(&HookPeekMessageW));
    VirtualProtect(slot, sizeof(void*), previous, &ignored);
    return *slot == reinterpret_cast<void*>(original_peek) ? 1 : 6;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }

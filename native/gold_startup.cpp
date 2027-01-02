#define WIN32_LEAN_AND_MEAN
#include "network_guard.h"
#include <windows.h>
#include <bcrypt.h>
#include <intrin.h>
#include <cstring>
#include <vector>
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include "visual_distance.h"
#include "lod_dissolve.h"
#include <atomic>
#include "gold_startup.h"
#include "gold_profile.h"
#include "gold_graphics.h"
#include "request_task_guard.h"
#include "ai_catalog_unlock.h"
#include "player_colour_names.h"
#include "street_search_cull.h"
#include "turn_cost.h"
#include "crossplay_diag.h"
#ifdef S7_PLATFORM_INDEPENDENT
#include "ui_rotation_engine.h"
#endif
#include "crossplay_guarded_read.h"
#include "neo_scarce_goods.h"
#ifdef S7_GOLD_BOT_LAB
#include "gold_ai_extensions.h"
#endif
#include <shlobj.h>
#include <string>
#ifdef S7_PLATFORM_INDEPENDENT
#include "crossplay_production_context.h"
#include "crossplay_production_runtime.h"
#include "crossplay_directory_commands.h"
#endif
#if defined(S7_GOLD_ACCOUNT_LOGIN) || defined(S7_PLATFORM_INDEPENDENT)
#define S7_GOLD_NATIVE_SESSION_PROVIDER
#endif

#if !defined(_M_IX86)
#error Gold startup requires the independently mapped x86 ABI.
#endif

namespace {
constexpr char ExpectedHash[] = "76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab";
constexpr UINT Failure = 0xe05370a1;
uintptr_t image = 0, ascii_append = 0, wide_assign = 0;
GoldStartup::OrbitRecord* orbit = nullptr;
std::atomic<DWORD> owner_thread{0};
std::atomic<LONG> initialized{0};
std::atomic<LONG> identity_active{0};
GoldProfile::Names profile_names{};
HANDLE renderer_file = INVALID_HANDLE_VALUE;
char local_identity_name[65] = "WePlayGoldLocal";
wchar_t local_identity_display[65] = L"WePlay Gold Local";
unsigned int local_identity_name_length = 15, local_identity_display_length = 17;

#ifdef S7_GOLD_NATIVE_SESSION_PROVIDER
bool ConfigureLocalIdentity(const char (&launch_name)[65]) {
    const size_t length = strnlen_s(launch_name, sizeof(launch_name));
    if (!length || length >= sizeof(launch_name)) return false;
    for (size_t i = 0; i < length; ++i)
        if (launch_name[i] < 32 || launch_name[i] > 126) return false;
    strcpy_s(local_identity_name, launch_name);
    local_identity_name_length = static_cast<unsigned int>(length);
    if (!strcmp(launch_name, "WePlayGoldLocal")) {
        wcscpy_s(local_identity_display, L"WePlay Gold Local");
        local_identity_display_length = 17;
    } else {
        for (size_t i = 0; i <= length; ++i)
            local_identity_display[i] = static_cast<wchar_t>(launch_name[i]);
        local_identity_display_length = static_cast<unsigned int>(length);
    }
    return true;
}
#endif

__declspec(noreturn) void Stop() {
    TerminateProcess(GetCurrentProcess(), Failure);
    __fastfail(7);
}
bool ValidRange(const void* pointer, size_t size, bool writable = false) {
    if (!pointer || !size) return false;
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(pointer, &info, sizeof(info)) || info.State != MEM_COMMIT
        || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const uintptr_t begin = reinterpret_cast<uintptr_t>(pointer);
    if (begin + size < begin || begin + size > reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize) return false;
    const DWORD protection = info.Protect & 0xff;
    return writable ? protection == PAGE_READWRITE || protection == PAGE_WRITECOPY
        || protection == PAGE_EXECUTE_READWRITE || protection == PAGE_EXECUTE_WRITECOPY
        : protection != 0 && protection != PAGE_EXECUTE;
}
// For the checks that run again and again during a match. VirtualQuery is a system call, 1 us and more in a large
// heap block; one choice of a transport source asked ten times (docs/CORE-PERFORMANCE.md). Here the read or write
// itself is tried. Installing patches keeps ValidRange, which also looks at the kind of memory.
bool LiveRange(const void* pointer, size_t size, bool writable = false) {
    return writable ? CrossplayGuardedRead::TouchWrite(pointer, size) : CrossplayGuardedRead::Touch(pointer, size);
}
void CheckOrbit() {
    if (owner_thread.load(std::memory_order_acquire) != GetCurrentThreadId()
        || !LiveRange(orbit, sizeof(*orbit)) || !GoldStartup::Empty(orbit, 1)
        || *reinterpret_cast<GoldStartup::OrbitRecord**>(image + 0xd0b58c) != orbit) Stop();
}
void __cdecl InitOrbit(GoldStartup::OrbitRecord* record) {
    if (owner_thread.load() || !ValidRange(record, sizeof(*record), true) || !GoldStartup::Empty(record, 0)) Stop();
    orbit = record;
    record->unavailable = 1;
    owner_thread.store(GetCurrentThreadId(), std::memory_order_release);
}
__declspec(naked) void InitOrbitBridge() {
    __asm {
        push edi
        call InitOrbit
        add esp, 4
        ret
    }
}
void* __cdecl OrbitGetter() {
    const auto getter = reinterpret_cast<void* (__cdecl*)()>(image + 0x10440);
    void* value = getter();
    CheckOrbit();
    if (value != orbit) Stop();
    return value;
}
void CheckFacade(void* facade) {
    CheckOrbit();
    if (!LiveRange(facade, 0x11c) || *static_cast<uintptr_t*>(facade) != image + 0xb25ec0
        || *reinterpret_cast<void**>(static_cast<unsigned char*>(facade) + 0x1c)) Stop();
}
void __stdcall UnavailableCloud(void* facade) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress()) - image;
    if (caller != 0x1824 && caller != 0x40f46) Stop();
    CheckFacade(facade);
    // There is no legacy session, cloud result or cloud callback to wait for.
}
void __fastcall UnavailableCloudSave(void* facade, void*, const void*, const void*) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(_ReturnAddress()) - image;
    if (caller != 0x1860 && caller != 0x40f5d) Stop();
    CheckFacade(facade);
    // OrbitClient's void, RET 8 cloud-upload method has no request to pump:
    // the unavailable SDK has no context or callbacks. Native local saving
    // stays with its original writer; never manufacture a cloud completion.
}
void __cdecl LocalIdentity(void* outer, GoldStartup::AsciiString* ticket,
    GoldStartup::AsciiString* name, GoldStartup::WideString* display, uintptr_t caller) {
    CheckOrbit();
    if (caller != image + 0xe57c || identity_active.exchange(1) || !ValidRange(outer, 16)
        || *static_cast<uintptr_t*>(outer) != image + 0xb247dc) Stop();
    CheckFacade(*reinterpret_cast<void**>(static_cast<unsigned char*>(outer) + 12));
    if (!ValidRange(name, sizeof(*name), true) || !ValidRange(display, sizeof(*display), true)
        || !ValidRange(ticket, sizeof(*ticket), true) || name == ticket
        || !GoldStartup::EmptyOutputs(name, display, ticket)) Stop();
    // These are local labels. The legacy ticket stays empty and no Ubisoft
    // account, session, ownership result or credential is manufactured.
    const char* local_name = local_identity_name;
    const wchar_t* local_display = local_identity_display;
    __asm {
        mov eax, name
        push local_name
        call dword ptr [ascii_append]
        mov ecx, local_identity_display_length
        push local_display
        push display
        call dword ptr [wide_assign]
    }
    if (ticket->length || name->length != local_identity_name_length
        || display->length != local_identity_display_length) Stop();
    identity_active.store(0);
}
__declspec(naked) void LocalIdentityBridge() {
    __asm {
        push ebp
        mov ebp, esp
        push dword ptr [ebp + 4]
        push dword ptr [ebp + 12]
        push dword ptr [ebp + 8]
        push ecx
        push edx
        call LocalIdentity
        add esp, 20
        pop ebp
        ret 8
    }
}

bool FileDigest(const wchar_t* path, char (&actual)[65], DWORD expected_size = 0, HANDLE* retained = nullptr) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    bool valid = GetFileInformationByHandle(file, &info) && !info.nFileSizeHigh
        && (!expected_size || info.nFileSizeLow == expected_size)
        && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
    valid = valid && BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0
        && BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    unsigned char buffer[65536]{}, digest[32]{}; DWORD read = 0;
    while (valid) {
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr)) { valid = false; break; }
        if (!read) break;
        valid = BCryptHashData(hash, buffer, read, 0) >= 0;
    }
    valid = valid && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (valid && retained) *retained = file;
    else CloseHandle(file);
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; ++i) { actual[i * 2] = hex[digest[i] >> 4]; actual[i * 2 + 1] = hex[digest[i] & 15]; }
    actual[64] = 0;
    return valid;
}
bool DiskIdentity() {
    wchar_t path[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, 32768);
    char actual[65]{};
    if (!length || length >= 32768 || !FileDigest(path, actual, 14141768)) return false;
    if (!strcmp(actual, ExpectedHash)) return true;
#ifdef S7_GOLD_LAB_SHA256
    return !strcmp(actual, S7_GOLD_LAB_SHA256);
#else
    return false;
#endif
}
bool ModernRenderer() {
    wchar_t executable[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
    if (!length || length >= 32768) return false;
    const auto* slash = wcsrchr(executable, L'\\');
    if (!slash) return false;
    std::wstring path = std::wstring(executable, static_cast<size_t>(slash - executable)) + L"\\d3d9.dll";
    const char* expected = GoldGraphics::RendererHash;
    bool native = false;
#ifdef S7_PLATFORM_INDEPENDENT
    wchar_t mode[24]{};
    const DWORD count_mode = GetEnvironmentVariableW(L"WEPLAY_D3D9_RENDERER", mode, 24);
    if (count_mode >= 24) return false;
    if (count_mode) {
        if (!wcscmp(mode,L"async")) expected = "6998849aaec530c2e4fdae4a7ae6416e5c1157ccb45f92a143f33443989850b8";
        else if (!wcscmp(mode,L"gplasync")) expected = "69f9138500b6d2ecaa6fa8a00fcb6fed12a84cdaf0dd4135c6e17461223db289";
        // On12 (experimental): the pinned dxwrapper 1.9.8700.25 stub; it loads the WePlay D3D9On12 runtime.
        else if (!wcscmp(mode,L"on12")) expected = "b8b878e29c2931d6a8d064665c4c93edb28a0105152e7247f8f543c1603985c3";
        else if (!wcscmp(mode,L"native")) {
            if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND)
                return false;
            wchar_t system[MAX_PATH]{};
            // Win32's loader reports the System32 path for the redirected
            // 32-bit module, even on a 64-bit Windows installation.
            const UINT size = GetSystemDirectoryW(system, MAX_PATH);
            if (!size || size >= MAX_PATH) return false;
            path = std::wstring(system,size) + L"\\d3d9.dll";
            native = true;
        } else return false;
    }
#endif
    char actual[65]{};
    HANDLE pinned = INVALID_HANDLE_VALUE;
    if (!native && !FileDigest(path.c_str(), actual, 0, &pinned)) return false;
    if (!native && strcmp(actual, expected)) { CloseHandle(pinned); return false; }
    // Resolve the pinned payload before the engine can select system D3D9.
    // A conflicting preloaded D3D9 module is rejected, never used as fallback.
    HMODULE module = GetModuleHandleW(L"d3d9.dll");
    if (!module) module = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    wchar_t loaded[32768]{};
    const DWORD count = module ? GetModuleFileNameW(module, loaded, 32768) : 0;
    bool valid = count && count < 32768 && !_wcsicmp(path.c_str(), loaded)
        && (native || (FileDigest(loaded, actual) && !strcmp(actual, expected)));
    HMODULE permanent = nullptr;
    valid = valid && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN, loaded, &permanent) && permanent == module;
    if (valid) renderer_file = pinned; // Deny file replacement for this process lifetime.
    else if (pinned != INVALID_HANDLE_VALUE) CloseHandle(pinned);
    return valid;
}
struct Patch { unsigned char* at; std::vector<unsigned char> before, after; };
bool AddBytes(std::vector<Patch>& patches, uintptr_t rva, const void* before, const void* after, size_t size) {
    auto* at = reinterpret_cast<unsigned char*>(image + rva);
    if (!size || !ValidRange(at, size) || memcmp(at, before, size)) return false;
    const auto* original = static_cast<const unsigned char*>(before);
    const auto* replacement = static_cast<const unsigned char*>(after);
    patches.push_back({at, {original, original + size}, {replacement, replacement + size}});
    return true;
}
#include "gold_visual.inc"
#include "gold_lod.inc"
#include "gold_background_pacing.inc"
#ifdef S7_GOLD_LOCAL_SIMULATION
#ifdef S7_GOLD_NATIVE_SESSION_PROVIDER
bool AccountLocalSceneAllowed();
bool AccountIsService(uintptr_t account);
#endif
#include "gold_network_session.inc"
// Experimental ownership of the local message handler.
// No legacy session, cloud callback, packet acknowledgement or clock is created.
std::atomic<LONG> local_step_active{0};
uintptr_t local_core = 0;
using NativeReady = bool (__thiscall*)(void*, unsigned int, unsigned char*, unsigned int, bool);
using NativeAdvance = bool (__stdcall*)(void*);
NativeReady local_ready = nullptr;
NativeAdvance local_advance = nullptr;
using NativeTaskChoice = void* (__stdcall*)(void*, unsigned int, void*);
NativeTaskChoice local_choice_transport = nullptr, local_choice_alternative = nullptr, local_choice_fallback = nullptr;
using ExistingTaskChoice = void (__stdcall*)(void*, void*);
void __stdcall ExistingGoldTaskChoice(void* task, void* output) {
    const uintptr_t target = image + 0x548940;
    __asm {
        push esi
        mov esi, output
        push task
        call target
        pop esi
    }
}
ExistingTaskChoice local_choice_existing = ExistingGoldTaskChoice;
uintptr_t LocalCore(void* outer) {
    CheckOrbit();
    const uintptr_t owner = reinterpret_cast<uintptr_t>(outer);
    if (!LiveRange(outer, 0x1c) || *reinterpret_cast<uintptr_t*>(owner) != image + 0xb247dc
        || *reinterpret_cast<uintptr_t*>(owner + 0x10)) Stop();
    CheckFacade(*reinterpret_cast<void**>(owner + 0xc));
    const uintptr_t game = *reinterpret_cast<uintptr_t*>(image + 0xcf8310);
    if (!LiveRange(reinterpret_cast<void*>(game), 0x190)
        || *reinterpret_cast<uintptr_t*>(game) != image + 0xb32870
        || *reinterpret_cast<uintptr_t*>(game + 0xcc) != owner
        || *reinterpret_cast<unsigned int*>(game + 0x184) != 2) Stop();
    const auto network_mode = reinterpret_cast<bool (__cdecl*)()>(image + 0x58c910);
    if (network_mode()) {
#ifdef S7_GOLD_NATIVE_SESSION_PROVIDER
        // Opening the original multiplayer UI sets this global predicate even
        // while the menu still owns its local OSF message handler. Permit only
        // that authenticated account mode; all local owner/core/type guards
        // below and the Ready call's independent session checks still apply.
        if (!AccountLocalSceneAllowed()) Stop();
#else
        Stop();
#endif
    }
    const uintptr_t backend = *reinterpret_cast<uintptr_t*>(owner + 8);
    if (!LiveRange(reinterpret_cast<void*>(backend), 12)
        || *reinterpret_cast<uintptr_t*>(backend) != image + 0xb28b74) Stop();
    const uintptr_t core = *reinterpret_cast<uintptr_t*>(backend + 8);
    if (!LiveRange(reinterpret_cast<void*>(core), 0x200, true)
        || *reinterpret_cast<uintptr_t*>(core) != image + 0xb29058
        || *reinterpret_cast<uintptr_t*>(core + 4) != image + 0xb29064) Stop();
    return core;
}
__declspec(noinline) bool __fastcall LocalReady(void* outer, void*, unsigned int turn,
    unsigned char* ready, unsigned int delay, bool network) {
    const DWORD error = GetLastError();
    if (reinterpret_cast<uintptr_t>(_ReturnAddress()) != image + 0x1a6a98
        || delay != 18 || !LiveRange(ready, 1, true)) Stop();
    if (network && !NetworkLocalReadyAllowed()) {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        // A previously admitted room can end between two original frame
        // calls. Leave the ready byte and native simulation untouched while
        // the original window and game teardown proceed.
        if (!local_step_active.load() && NetworkLocalRoomEnded()) {
            SetLastError(error);
            return false;
        }
        CrossplayProduction::ReportGoldTurnRefused();
#endif
        Stop();
    }
    if (local_step_active.exchange(1)) Stop();
    const uintptr_t core = LocalCore(outer);
    // The same local preparation performed by History's message-handler entry.
    // Native Gold still computes the result, processes its queues and reports
    // readiness; the wrapper never writes the output or increments a turn.
    *reinterpret_cast<unsigned char*>(core + 0x16) = 0;
    *reinterpret_cast<unsigned char*>(core + 0x3a) = 0;
    *reinterpret_cast<unsigned char*>(core + 0x58) = 1;
    local_core = core;
    const uintptr_t backend = *reinterpret_cast<uintptr_t*>(static_cast<unsigned char*>(outer) + 8);
    SetLastError(error);
    const bool result = local_ready(reinterpret_cast<void*>(backend), turn, ready, delay, network);
    local_step_active.store(0);
    return result;
}
__declspec(noinline) bool __stdcall LocalAdvance(void* core_pointer) {
    const DWORD error = GetLastError();
    if (reinterpret_cast<uintptr_t>(_ReturnAddress()) != image + 0x40ed9 || local_step_active.exchange(1)) Stop();
    const uintptr_t game = *reinterpret_cast<uintptr_t*>(image + 0xcf8310);
    if (!LiveRange(reinterpret_cast<void*>(game), 0xd0)) Stop();
    const uintptr_t core = LocalCore(*reinterpret_cast<void**>(game + 0xcc));
    if (core != reinterpret_cast<uintptr_t>(core_pointer) || core != local_core) Stop();
    *reinterpret_cast<unsigned char*>(core + 0x16) = 0;
    *reinterpret_cast<unsigned char*>(core + 0x58) = 1;
    *reinterpret_cast<unsigned char*>(core + 0x1f0) = 1;
    SetLastError(error);
    const bool result = local_advance(core_pointer);
    local_step_active.store(0);
    return result;
}
#ifdef S7_GOLD_LAB_SOURCES
void LabWeighWorkyard(void* task, unsigned int owner, unsigned int* result) {
    static unsigned int asked = 0, stock = 0, nearer = 0;
    std::array<unsigned int, 11> made{};
    made[3] = made[4] = 0x7f7fffff;
    local_choice_fallback(task, owner, made.data());
    float stock_cost = 0, made_cost = 0;
    memcpy(&stock_cost, result + 3, sizeof(float));
    memcpy(&made_cost, made.data() + 3, sizeof(float));
    ++asked;
    if (result[2]) ++stock;
    if (made[2] && (!result[2] || made_cost < stock_cost)) {
        if (result[2]) ++nearer;
        memcpy(result, made.data(), 44);
    }
    if (asked % 5000 == 0) {
        char text[128];
        snprintf(text, sizeof(text), "sources asked %u stock %u workyard nearer %u\n", asked, stock, nearer);
        GoldAiExtensions::Report(text);
    }
}
#endif
#ifdef S7_GOLD_LAB_COMPLETE
// Who gets a scarce good? The game gives it to the request that happens to ask
// next. Lab rule: a request whose job lacks other goods as well steps back
// while a request of the same player for the same good would make its job more
// complete. After 3000 turns it no longer steps back. Reads only.
unsigned int LabMissing(uintptr_t task) {  // other goods its job still lacks
    const uintptr_t job = *reinterpret_cast<uintptr_t*>(task + 0x38);
    if (!job) return 0;
    const uintptr_t first = *reinterpret_cast<uintptr_t*>(job + 0x40), last = *reinterpret_cast<uintptr_t*>(job + 0x44);
    if (last < first || last - first > 256) return 0;
    unsigned int missing = 0;
    for (uintptr_t at = first; at < last; at += 4) {
        const uintptr_t other = *reinterpret_cast<uintptr_t*>(at);
        if (!other || other == task || *reinterpret_cast<uintptr_t*>(other) != image + 0xb4c684) continue;
        const unsigned int state = *reinterpret_cast<unsigned int*>(other + 4);
        if (state == 0 || state == 4) ++missing;
    }
    return missing;
}
int LabIntent(uintptr_t task) {
#ifdef S7_GOLD_LAB_NEO
    return GoldLabNeo::TaskIntent(task);
#else
    (void)task;
    return 0;
#endif
}
bool LabStepsBack(uintptr_t task) {
    static unsigned int asked = 0, stepped = 0, urgent = 0;
    __try {
        const unsigned int state = *reinterpret_cast<unsigned int*>(task + 4);
        if (state != 0 && state != 4) return false;
        const uintptr_t logic = *reinterpret_cast<uintptr_t*>(image + 0xcf8354);
        const uintptr_t replay = *reinterpret_cast<uintptr_t*>(image + 0xcf83f0);
        const unsigned int turn = *reinterpret_cast<unsigned int*>(replay + 0x2c);
        ++asked;
#ifdef S7_GOLD_LAB_SHARE
        // Goods the job lacks besides this one, plus the jobs its yard still has before it: the
        // smaller sum gets the good. A strict order, so two requests never wait for each other.
        GoldLabUrgent::Refresh(*reinterpret_cast<uintptr_t*>(*reinterpret_cast<uintptr_t*>(logic + 0x14c) + 4) + 0x164c, turn);
        const auto LabMissing = [](uintptr_t request) { return ::LabMissing(request) + GoldLabUrgent::Place(request); };
#endif
        const unsigned int missing = LabMissing(task);
        const int intent = LabIntent(task);
        bool back = false;
        if ((missing || intent < 1) && turn - *reinterpret_cast<unsigned int*>(task + 0x2c) < 3000) {
            const uintptr_t tasks = *reinterpret_cast<uintptr_t*>(*reinterpret_cast<uintptr_t*>(logic + 0x14c) + 4);
            const uintptr_t last = *reinterpret_cast<uintptr_t*>(tasks + 0x1650);
            for (uintptr_t at = *reinterpret_cast<uintptr_t*>(tasks + 0x164c); at < last && !back; at += 8) {
                const uintptr_t other = *reinterpret_cast<uintptr_t*>(at + 4);
                if (!*reinterpret_cast<uintptr_t*>(at) || !other || other == task
                    || *reinterpret_cast<uintptr_t*>(other) != image + 0xb4c684
                    || *reinterpret_cast<unsigned int*>(other + 0x4c) != *reinterpret_cast<unsigned int*>(task + 0x4c)
                    || *reinterpret_cast<unsigned char*>(other + 0x34) != *reinterpret_cast<unsigned char*>(task + 0x34)) continue;
                const unsigned int waiting = *reinterpret_cast<unsigned int*>(other + 4);
                if (waiting != 0 && waiting != 4) continue;
                const int others = LabIntent(other);  // a priority set by hand decides first
                if (others != intent) {
                    if (others > intent) { back = true; ++urgent; }
                } else if (missing && *reinterpret_cast<uintptr_t*>(other + 0x38) && LabMissing(other) < missing) back = true;
            }
        }
        if (back) ++stepped;
        if (asked % 5000 == 0) {
            char text[128];
            snprintf(text, sizeof(text), "complete first turn %u found goods %u stepped back %u urgent %u\n", turn, asked, stepped, urgent);
            GoldAiExtensions::Report(text);
        }
        return back;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        GoldAiExtensions::Report("complete first: read fault\n");
        return false;
    }
}
void LabNoSource(unsigned int* result) {
    memset(result, 0, 44);
    result[3] = result[4] = 0x7f7fffff;
}
void __stdcall LabOwnStock(uintptr_t task, unsigned int* result) {
    if (result[2] && LabStepsBack(task)) LabNoSource(result);
}
uintptr_t lab_own_stock = 0;
__declspec(naked) void LabOwnStockBridge() {  // esi: result, stack: task
    __asm {
        push dword ptr [esp + 4]
        call dword ptr [lab_own_stock]
        mov eax, [esp + 4]
        push esi
        push eax
        call LabOwnStock
        ret 4
    }
}
#endif
// Gold already contains the actual transport searches. History calls these
// locally instead of suspending CRequestTask until an old controller answers.
// Enter only after Gold's owner lookup and preferred-parent-result checks.
__declspec(noinline) void __stdcall LocalTaskChoice(void* task, void* output, unsigned int owner, uintptr_t caller) {
    if (caller != image + 0x549444 || local_step_active.exchange(1)) Stop();
    const uintptr_t game = *reinterpret_cast<uintptr_t*>(image + 0xcf8310);
    if (!LiveRange(reinterpret_cast<void*>(game), 0xd0)) Stop();
    LocalCore(*reinterpret_cast<void**>(game + 0xcc));
    const auto address = reinterpret_cast<uintptr_t>(task);
    if (!LiveRange(task, 0xe8, true) || !LiveRange(output, 44, true)
        || *reinterpret_cast<uintptr_t*>(address) != image + 0xb4c684
        || *reinterpret_cast<unsigned int*>(address + 0xb4) != 0) Stop();
    // Native Gold has already searched the parent case. History also searches
    // existing standalone transport before allocating a new transport.
    auto* result = static_cast<unsigned int*>(output);
    if (!*reinterpret_cast<uintptr_t*>(address + 0x38)) {
        local_choice_existing(task, output);
        if (result[2] && neo_scarce_goods::chooser && neo_scarce_goods::chooser(address)) neo_scarce_goods::NoSource(result);
    }
    if (!result[2]) {
        local_choice_transport(task, owner, output);
        std::array<unsigned int, 11> candidate{};
        candidate[3] = candidate[4] = 0x7f7fffff;
#ifdef S7_GOLD_LAB_TAKE
        GoldLabTake::freeGood = result[2] != 0;
#endif
        local_choice_alternative(task, owner, candidate.data());
#ifdef S7_GOLD_LAB_TAKE
        GoldLabTake::freeGood = false;
#endif
        float current_cost = 0, candidate_cost = 0;
        memcpy(&current_cost, result + 3, sizeof(float));
        memcpy(&candidate_cost, candidate.data() + 3, sizeof(float));
        if (candidate_cost < current_cost) memcpy(output, candidate.data(), 44);
#ifdef S7_GOLD_LAB_COMPLETE
        if (result[2] && LabStepsBack(address)) LabNoSource(result);
#endif
        if (result[2] && neo_scarce_goods::chooser && neo_scarce_goods::chooser(address)) neo_scarce_goods::NoSource(result);
#ifdef S7_GOLD_LAB_SOURCES
        // The online original also weighed a workyard against finished goods
        // that lie far away. The local choice asks it only without any goods.
        LabWeighWorkyard(task, owner, result);
#else
        if (!result[2]) local_choice_fallback(task, owner, output);
#endif
    }
    local_step_active.store(0);
}
__declspec(naked) void LocalTaskBridge() {
    __asm {
        mov eax, [esp + 0x20]
        push dword ptr [esp]
        push eax
        push ebx
        push esi
        call LocalTaskChoice
        ret
    }
}
// A storehouse order also asks for one delivery at once. History's message
// handler creates that CRequestTask itself, right after the logic turn. Gold
// only wrote message 0x35 for its old controller, so the task never existed
// here and the turn checksums of a mixed match differed. Replace that write by
// the same native creation, with the arguments Gold's own storage step uses.
// The handler still walks and empties its list as before.
using NativeRequestCreate = void* (__thiscall*)(void*, unsigned int, unsigned int, unsigned int,
    const unsigned int*, unsigned int);
NativeRequestCreate local_request_create = nullptr;
__declspec(noinline) void __stdcall LocalStorehouseRequest(void* node, uintptr_t caller) {
    if (caller != image + 0x438b0 || local_step_active.load() != 1) Stop();
    const auto entry = reinterpret_cast<uintptr_t>(node);
    if (!LiveRange(node, 0x18) || *reinterpret_cast<unsigned char*>(entry + 0x15)) Stop();
    const unsigned int storehouse = *reinterpret_cast<unsigned int*>(entry + 0xc);
    const unsigned int good = *reinterpret_cast<unsigned char*>(entry + 0x10);
    const uintptr_t logic = *reinterpret_cast<uintptr_t*>(image + 0xcf8354);
    if (!LiveRange(reinterpret_cast<void*>(logic), 0x1c4)) Stop();
    const uintptr_t logistics = *reinterpret_cast<uintptr_t*>(logic + 0x14c);
    const uintptr_t entities = *reinterpret_cast<uintptr_t*>(logic + 0x3c);
    if (!LiveRange(reinterpret_cast<void*>(logistics), 8)
        || !LiveRange(reinterpret_cast<void*>(entities), 0x2c)) Stop();
    // The storehouse can be gone by the end of the turn that ordered it.
    const uintptr_t first = *reinterpret_cast<uintptr_t*>(entities + 0x24);
    const uintptr_t last = *reinterpret_cast<uintptr_t*>(entities + 0x28);
    const uintptr_t slot = first + (storehouse & 0xffff) * 8;
    if (last < first || slot >= last) return;
    if (!LiveRange(reinterpret_cast<void*>(slot), 8)) Stop();
    if (*reinterpret_cast<unsigned int*>(slot) != storehouse || !*reinterpret_cast<uintptr_t*>(slot + 4)) return;
    void* const tasks = *reinterpret_cast<void**>(logistics + 4);
    if (!LiveRange(tasks, 0x1658, true)) Stop();
    const unsigned int target[] = {14, storehouse};
    local_request_create(tasks, 0, storehouse, good, target, 5);
}
__declspec(naked) void LocalStorehouseBridge() {
    __asm {
        push dword ptr [esp]
        push edi
        call LocalStorehouseRequest
        mov al, 1
        ret
    }
}
bool Add(std::vector<Patch>& patches, uintptr_t rva, std::initializer_list<unsigned char> before,
    const void* replacement);
bool LocalSimulationPatches(std::vector<Patch>& patches) {
    // Guard each independently mapped native search entry as well as the
    // caller. A correct disk hash alone cannot detect another in-memory hook.
    const unsigned char existing_entry[] = {0x55,0x8b,0xec,0x83,0xec,0x0c};
    const unsigned char transport_entry[] = {0x55,0x8b,0xec,0x83,0xe4,0xf8,0x6a,0xff};
    const unsigned char fallback_entry[] = {0x55,0x8b,0xec,0x81,0xec,0xd0,0x00,0x00,0x00};
    if (!ValidRange(reinterpret_cast<void*>(image + 0x54969a), 12)
        || memcmp(reinterpret_cast<void*>(image + 0x548940), existing_entry, sizeof(existing_entry))
        || memcmp(reinterpret_cast<void*>(image + 0x548a50), transport_entry, sizeof(transport_entry))
        || memcmp(reinterpret_cast<void*>(image + 0x548d60), transport_entry, sizeof(transport_entry))
        || memcmp(reinterpret_cast<void*>(image + 0x548250), fallback_entry, sizeof(fallback_entry))) return false;
    const uintptr_t original = image + 0x1470;
    const uintptr_t replacement = reinterpret_cast<uintptr_t>(LocalReady);
    if (*reinterpret_cast<uintptr_t*>(image + 0xb28b78) != image + 0x40ec0
        || *reinterpret_cast<uintptr_t*>(image + 0xb28b7c) != image + 0x40ed0
        || !AddBytes(patches, 0xb247dc, &original, &replacement, 4)) return false;
    local_ready = reinterpret_cast<NativeReady>(image + 0x40ec0);
    local_advance = reinterpret_cast<NativeAdvance>(image + 0x42b30);
    const unsigned char task_before[] = {0xb8,0x01,0x00,0x00,0x00,0x39,0x45,0x10,0x0f,0x84,0x4d,0x02,0x00,0x00};
    unsigned char task_after[sizeof(task_before)]{};
    memset(task_after, 0x90, sizeof(task_after));
    task_after[0] = 0xe8;
    const uint32_t bridge_offset = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(LocalTaskBridge) - (image + 0x549444));
    memcpy(task_after + 1, &bridge_offset, 4);
    task_after[5] = 0xe9;
    const uint32_t return_offset = 0x54969a - 0x549449;
    memcpy(task_after + 6, &return_offset, 4);
    if (!AddBytes(patches, 0x54943f, task_before, task_after, sizeof(task_before))) return false;
    // lea esi,[edi+10h] ... push esi / push eax, then the cdecl message write.
    const unsigned char request_site[] = {0x8d,0x77,0x10,0x8b,0x4b,0x10,0x8d,0x44,0x24,0x18,0x56,0x50};
    const unsigned char request_check[] = {0x83,0xc4,0x08,0x84,0xc0};
    const unsigned char create_entry[] = {0x55,0x8b,0xec,0x6a,0xff,0x68};
    const unsigned char create_frame[] = {0x50,0x83,0xec,0x20,0x53,0x56,0x57};
    const unsigned char create_return[] = {0xc2,0x14,0x00};
    if (memcmp(reinterpret_cast<void*>(image + 0x4389f), request_site, sizeof(request_site))
        || memcmp(reinterpret_cast<void*>(image + 0x438b0), request_check, sizeof(request_check))
        || memcmp(reinterpret_cast<void*>(image + 0x508490), create_entry, sizeof(create_entry))
        || memcmp(reinterpret_cast<void*>(image + 0x5084a0), create_frame, sizeof(create_frame))
        || memcmp(reinterpret_cast<void*>(image + 0x508770), create_return, sizeof(create_return))) return false;
    if (!Add(patches, 0x438ab, {0xe8,0x00,0xf2,0x14,0x00}, LocalStorehouseBridge)) return false;
    local_request_create = reinterpret_cast<NativeRequestCreate>(image + 0x508490);
#ifdef S7_GOLD_LAB_COMPLETE
    const unsigned char own_before[] = {0xe8, 0x0d, 0xf5, 0xff, 0xff};
    unsigned char own_after[] = {0xe8, 0, 0, 0, 0};
    const uint32_t own_offset = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(LabOwnStockBridge) - (image + 0x549433));
    memcpy(own_after + 1, &own_offset, 4);
    if (!AddBytes(patches, 0x54942e, own_before, own_after, sizeof(own_before))) return false;
    lab_own_stock = image + 0x548940;
#endif
    local_choice_transport = reinterpret_cast<NativeTaskChoice>(image + 0x548a50);
    local_choice_alternative = reinterpret_cast<NativeTaskChoice>(image + 0x548d60);
    local_choice_fallback = reinterpret_cast<NativeTaskChoice>(image + 0x548250);
    return true;
}
#endif
bool ProfilePatches(std::vector<Patch>& patches) {
    // Three independently mapped Gold path constructors append this suffix to
    // Documents. Keep their original constructors and all save semantics.
    const uintptr_t original = image + 0xb2ecf0;
    const uintptr_t replacement = reinterpret_cast<uintptr_t>(profile_names.suffix.data());
    for (uintptr_t rva : {0x133fdeu, 0x1352fbu, 0x135600u}) {
        const auto* instruction = reinterpret_cast<const unsigned char*>(image + rva);
        if (*instruction != 0x68 || !AddBytes(patches, rva + 1, &original, &replacement, 4)) return false;
    }
    return AddBytes(patches, 0xb24fc4, GoldProfile::OriginalMutex, profile_names.mutex.data(), profile_names.mutex.size());
}
bool ProfileNames() {
    wchar_t path[32768]{};
    const DWORD module_length = GetModuleFileNameW(nullptr, path, 32768);
    if (!module_length || module_length >= 32768) return false;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    wchar_t final_path[32768]{};
    const DWORD length = GetFinalPathNameByHandleW(file, final_path, 32768, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(file);
    if (!length || length >= 32768) return false;
    wchar_t normalized[32768]{};
    const int count = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, final_path,
        static_cast<int>(length), normalized, 32768, nullptr, nullptr, 0);
    if (count <= 0) return false;
    unsigned char digest[32]{};
    BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
    bool valid = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0
        && BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0
        && BCryptHashData(hash, reinterpret_cast<PUCHAR>(normalized), static_cast<ULONG>(count * sizeof(wchar_t)), 0) >= 0
        && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (valid) {
        profile_names = GoldProfile::FromDigest(digest);
#ifdef S7_PLATFORM_INDEPENDENT
        // Portable saves retain the native constructors and a per-copy mutex.
        profile_names.suffix.fill(0);
        memcpy(profile_names.suffix.data(),"\\Profiles",10);
#endif
    }
    return valid;
}
bool ProfileDirectory() {
    wchar_t documents[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, documents) != S_OK) return false;
    std::wstring path(documents);
    const std::string suffix(profile_names.suffix.data());
    if (path.size() + suffix.size() + wcslen(L"\\Options.ini") >= MAX_PATH) return false;
    for (size_t i = 0; i < suffix.size(); ++i) {
        path += static_cast<wchar_t>(suffix[i]);
        if (i + 1 != suffix.size() && suffix[i + 1] != '\\') continue;
        DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) return false;
            if (!CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
            attributes = GetFileAttributesW(path.c_str());
        }
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)
            || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    path += L"\\Options.ini";
    HANDLE options = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (options == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_EXISTS) return false;
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES
            && !(attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    }
    DWORD written = 0;
    const DWORD size = sizeof(GoldGraphics::Defaults) - 1;
    const bool valid = WriteFile(options, GoldGraphics::Defaults, size, &written, nullptr)
        && written == size && FlushFileBuffers(options);
    CloseHandle(options);
    return valid;
}
bool Add(std::vector<Patch>& patches, uintptr_t rva, std::initializer_list<unsigned char> before,
    const void* replacement) {
    auto* at = reinterpret_cast<unsigned char*>(image + rva);
    std::vector<unsigned char> original(before);
    if (original.size() != 5 || original[0] != 0xe8 || memcmp(at, original.data(), original.size())) return false;
    std::vector<unsigned char> after = original;
    const uint32_t relative = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(replacement) - reinterpret_cast<uintptr_t>(at) - 5);
    memcpy(after.data() + 1, &relative, 4);
    patches.push_back({at, original, after});
    return true;
}
bool CloudSavePatches(std::vector<Patch>& patches) {
    const unsigned char entry[] = {0x55,0x8b,0xec,0x83,0xe4,0xf8,0x6a,0xff};
    const unsigned char wait[] = {0x6a,0x02,0xff,0x15};
    const unsigned char leave[] = {0x8b,0xe5,0x5d,0xc2,0x08,0x00};
    if (memcmp(reinterpret_cast<void*>(image+0x49f30),entry,sizeof(entry))
        || memcmp(reinterpret_cast<void*>(image+0x4a0c8),wait,sizeof(wait))
        || memcmp(reinterpret_cast<void*>(image+0x4a32b),leave,sizeof(leave))) return false;
    return Add(patches,0x185b,{0xe8,0xd0,0x86,0x04,0x00},UnavailableCloudSave)
        && Add(patches,0x40f58,{0xe8,0xd3,0x8f,0x00,0x00},UnavailableCloudSave);
}
// A settler's search for goods (0x920130) looks up the order of every transfer of a building. When the order no
// longer exists the original reads from address 0. Both History adapters go on with the next transfer
// (MissingPriorityBounds, MissingPriorityGeneration); without the same here only the Gold copies of a room crash.
bool MissingOrderPatches(std::vector<Patch>& patches) {
#ifdef S7_GOLD_BOT_LAB
    (void)patches; return true;  // the lab installs it in GoldAiExtensions, with a report
#else
    static constexpr unsigned char next[] = {0x8b,0x3f,0x3b,0x7d,0xf8};              // 0x920441, the loop's next entry
    static constexpr unsigned char before[] = {0x33,0xc9,0x8b,0x01};                 // xor ecx,ecx; mov eax,[ecx]
    static constexpr unsigned char after[] = {0xeb,0x20,0x8b,0x01};                  // jmp 0x920441
    if (!ValidRange(reinterpret_cast<const void*>(image + 0x520441), sizeof(next))
        || memcmp(reinterpret_cast<const void*>(image + 0x520441), next, sizeof(next))) return false;
    return AddBytes(patches, 0x52041f, before, after, sizeof(before));
#endif
}
bool StartupOptionsPatches(std::vector<Patch>& patches) {
    // Gold's own reset question at 40DEF8 -> 41C400 returns a bool in AL and
    // cleans one stack argument (RET 4). Follow its original No continuation.
    // Startup.tag can survive a successful menu-only launch. Keep parsed options,
    // marker handling and all other message boxes unchanged.
    const unsigned char consumer[] = {0x84,0xc0,0xc6,0x85,0xa3,0xfa,0xff,0xff,0x01,0x75,0x06};
    const unsigned char epilogue[] = {0xc2,0x04,0x00};
    if (memcmp(reinterpret_cast<void*>(image + 0xdefd), consumer, sizeof(consumer))
        || memcmp(reinterpret_cast<void*>(image + 0x1c4e9), epilogue, sizeof(epilogue))) return false;
    const unsigned char before[] = {0xe8,0x03,0xe5,0x00,0x00};
    const unsigned char after[] = {0x32,0xc0,0x83,0xc4,0x04};
    return AddBytes(patches, 0xdef8, before, after, sizeof(before));
}
bool Write(const Patch& patch, bool install) {
    const auto& before = install ? patch.before : patch.after;
    const auto& after = install ? patch.after : patch.before;
    if (memcmp(patch.at, before.data(), before.size())) return false;
    DWORD old = 0, ignored = 0;
    if (!VirtualProtect(patch.at, after.size(), PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(patch.at, after.data(), after.size());
    if (!FlushInstructionCache(GetCurrentProcess(), patch.at, after.size())
        || !VirtualProtect(patch.at, after.size(), old, &ignored)) Stop();
    if (memcmp(patch.at, after.data(), after.size())) Stop();
    return true;
}
#if defined(S7_GOLD_LOCAL_LOGIN) || defined(S7_PLATFORM_INDEPENDENT)
#include "gold_local_login.inc"
#endif
#ifdef S7_PLATFORM_INDEPENDENT
#include "gold_independent_session.inc"
#endif
#ifdef S7_CROSSPLAY_ROOM_LOBBY
#include "gold_late_bind.inc"
#include "gold_directory_root.inc"
#endif
}

// Called explicitly before the suspended game's entry point, never in DllMain.
extern "C" __declspec(dllexport) DWORD WINAPI GoldInitialize(void* opaque) {
    const auto trace = [opaque](DWORD step) {
#ifdef S7_GOLD_BOT_LAB
        if (opaque) *static_cast<DWORD*>(opaque) = step;
#else
        (void)opaque;
        (void)step;
#endif
    };
    trace(1);
    if (initialized.exchange(1)) return 0;
    image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!image || !DiskIdentity()) return 0;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 64 || dos->e_lfanew > 4096) return 0;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386
        || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC
        || nt->OptionalHeader.SizeOfImage != 0xdc4000 || nt->FileHeader.TimeDateStamp != 0x4d8744d4) return 0;
    trace(2);
#ifndef S7_GOLD_BOT_LAB
    if (image != 0x400000) return 0;
#endif
    trace(13);
    if (!WePlayAICatalog::Methods(1)) return 0;
    std::vector<Patch> patches;
    trace(3);
    const unsigned char append_guard[] = {0x55,0x8b,0xec,0x53,0x8b,0x5d,0x08,0x56,0x57,0x8b,0xf0,0x85,0xdb,0x74,0x42};
    const unsigned char wide_guard[] = {0x55,0x8b,0xec,0x6a,0xff,0x68};
    if (memcmp(reinterpret_cast<void*>(image+0x16200),append_guard,sizeof(append_guard))
        || memcmp(reinterpret_cast<void*>(image+0x17420),wide_guard,sizeof(wide_guard))
        || *reinterpret_cast<uintptr_t*>(image+0x17426) != image+0x9d5e69) return 0;
    if (!Add(patches, 0x1042c, {0xe8,0x6f,0xfd,0xff,0xff}, InitOrbitBridge)
        || !Add(patches, 0x12b9, {0xe8,0x82,0xf1,0x00,0x00}, OrbitGetter)
        || !Add(patches, 0x181f, {0xe8,0x3c,0x81,0x04,0x00}, UnavailableCloud)
        || !Add(patches, 0x40f41, {0xe8,0x1a,0x8a,0x00,0x00}, UnavailableCloud)
        || !Add(patches, 0xe577, {0xe8,0x54,0x35,0xff,0xff}, LocalIdentityBridge)) return 0;
    auto* branch = reinterpret_cast<unsigned char*>(image + 0x12c5);
    if (branch[0] != 0x74 || branch[1] != 0x25) return 0;
    patches.push_back({branch, {0x74,0x25}, {0x75,0x25}});
#ifdef S7_GOLD_LOCAL_LOGIN
    if (!LocalLoginPrepare(patches)) return 0;
#endif
#ifdef S7_PLATFORM_INDEPENDENT
    trace(4);
    const auto* independent_launch=CrossplayProduction::CurrentLaunch();
    if(!independent_launch || (independent_launch->mixed && !IndependentSessionPrepare(patches,*independent_launch)))return 0;
#endif
    trace(5);
    if (!ProfileNames()) return 0;
    trace(6);
    if (!ProfilePatches(patches) || !GoldVisualPatches(patches) || !gold_render::AppendTo(patches)
        || !CloudSavePatches(patches) || !StartupOptionsPatches(patches) || !MissingOrderPatches(patches)
        || !GoldBackgroundPacingPatches(patches)) return 0;
#ifdef S7_GOLD_LOCAL_SIMULATION
    trace(7);
    if (!LocalSimulationPatches(patches)
        || !Add(patches, 0x40ed4, {0xe8,0x57,0x1c,0x00,0x00}, LocalAdvance)) return 0;
#endif
    ascii_append = image + 0x16200; wide_assign = image + 0x17420;
    trace(8);
    if (!ModernRenderer()) return 0;
    trace(9);
    if (!ProfileDirectory()) return 0;
    trace(10);
    if (!InstallOfflineNetworkGuard()) return 0;
    trace(11);
    for (size_t i = 0; i < patches.size(); ++i) if (!Write(patches[i], true)) {
        for (size_t undo = i; undo; --undo) if (!Write(patches[undo - 1], false)) Stop();
        return 0;
    }
#ifdef S7_GOLD_LOCAL_LOGIN
    if (!LocalLoginInstall()) return 0;
#endif
#ifdef S7_PLATFORM_INDEPENDENT
    if(independent_launch->mixed && !LocalLoginInstall())return 0;
#endif
    trace(12);
#if defined(S7_PLATFORM_INDEPENDENT) && defined(S7_CROSSPLAY_ROOM_LOBBY)
    // A plain launch may take a room later (bind-room); a room launch already has everything.
    if(!independent_launch->mixed){GoldLateBindRegister();CrossplayProduction::directory_data_root=&GoldDirectoryRoot;}
#endif
    if (!WePlayAICatalog::Install(1)) return 0;
    if (!PlayerColourNames::Install(1, image)) return 0;
    StreetSearchCull::Install(1, image);
    TurnCost::Install(1, image);
#ifdef S7_PLATFORM_INDEPENDENT
    UiRotationEngine::Install();
#endif
#ifndef S7_GOLD_BOT_LAB  // the lab installs it in GoldAiExtensions, with a report
    // Not fatal: the game runs without the guard as it always did.
    (void)RequestTaskGuard::Install(RequestTaskGuard::Edition::Gold, image);
#endif
#ifdef S7_GOLD_BOT_LAB
    // Lab-only native AI classes; a mismatch leaves the original factory untouched.
    trace(GoldAiExtensions::Install(image) ? 14 : 15);
#endif
    return 1;
}

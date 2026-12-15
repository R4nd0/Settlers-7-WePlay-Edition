// Fixture for windows_system_file.h: a system DLL of this Windows is accepted by
// path plus catalog signature; a copy elsewhere, another name or an unsigned file is not.
#include "windows_system_file.h"
#include <cstdio>

static int failures = 0;
static void Check(bool condition, const char* text) { if (!condition) { std::printf("FAILED: %s\n", text); ++failures; } }

int wmain() {
    using namespace WindowsSystemFile;
    for (const wchar_t* name : {L"apphelp.dll", L"version.dll"}) {
        const HMODULE module = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        Check(module != nullptr, "system DLL loads");
        const ULONGLONG before = GetTickCount64();
        Check(Module(module, name), "system DLL is accepted");
        std::printf("%ls verified in %llu ms\n", name, GetTickCount64() - before);
        Check(!Module(module, L"kernel32.dll"), "another file name is refused");
    }
    Check(!Module(nullptr, L"apphelp.dll"), "no module is refused");
    // The same bytes outside the system directory are not that Windows component.
    wchar_t temporary[MAX_PATH]{}, copy[MAX_PATH]{};
    const auto source = SystemDirectory(false) + L"\\version.dll";
    Check(GetTempPathW(MAX_PATH, temporary) && swprintf_s(copy, L"%sweplay-system-file-%lu", temporary, GetCurrentProcessId()) > 0
          && CreateDirectoryW(copy, nullptr), "temporary directory");
    const auto target = std::wstring(copy) + L"\\version.dll";
    Check(CopyFileW(source.c_str(), target.c_str(), TRUE), "copy");
    const HMODULE moved = LoadLibraryExW(target.c_str(), nullptr, 0);
    Check(moved != nullptr && moved != GetModuleHandleW(L"version.dll"), "the copy loads as its own module");
    Check(!Module(moved, L"version.dll"), "a module outside the system directory is refused");
    if (moved) FreeLibrary(moved);
    // An unsigned file is in no system catalog.
    wchar_t self[MAX_PATH]{};
    Check(GetModuleFileNameW(nullptr, self, MAX_PATH) && !CatalogSigned(self), "an unsigned file is refused");
    // A changed copy of a system file is in no catalog either.
    const HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD written = 0; const char byte = 'X';
    Check(file != INVALID_HANDLE_VALUE && SetFilePointer(file, 0, nullptr, FILE_END) != INVALID_SET_FILE_POINTER
          && WriteFile(file, &byte, 1, &written, nullptr) && written == 1, "append");
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    Check(!CatalogSigned(target), "a changed system file is refused");
    DeleteFileW(target.c_str()); RemoveDirectoryW(copy);
    std::printf(failures ? "windows_system_file: %d failure(s)\n" : "windows_system_file: all checks passed\n", failures);
    return failures ? 1 : 0;
}

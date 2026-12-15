#pragma once
// Identity of a loaded Windows component without a hash per Windows build.
//
// A graphics host that pins the SHA-256 of a system DLL (apphelp.dll) stops
// working whenever Windows servicing replaces that file. A loaded module is
// accepted here when both hold:
//   1. it was loaded from this Windows installation's system directory under
//      the expected file name, with no reparse point on the way, and
//   2. the file on disk is a member of a Windows system catalog whose
//      signature verifies (the check sigcheck/SFC rely on for OS files).
// The catalog API is resolved at run time from the system directory, so this
// header adds no static imports; where it is missing the answer is "no".
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <mscat.h>
#include <cwchar>
#include <string>

namespace WindowsSystemFile {
inline bool NoReparseOnPath(const std::wstring& path) {
    for (size_t i = 3; i <= path.size(); ++i) if (i == path.size() || path[i] == L'\\') {
        const DWORD attributes = GetFileAttributesW(path.substr(0, i).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    return true;
}
inline std::wstring SystemDirectory(bool wow64) {
    wchar_t buffer[MAX_PATH]{};
    const UINT count = wow64 ? GetSystemWow64DirectoryW(buffer, MAX_PATH) : GetSystemDirectoryW(buffer, MAX_PATH);
    return count && count < MAX_PATH ? std::wstring(buffer, count) : std::wstring();
}
// The module's path is <system directory>\<name>. A 32-bit process on 64-bit
// Windows reports either spelling (System32 is redirected to SysWOW64).
inline bool LoadedFromSystem(HMODULE module, const wchar_t* name, std::wstring& path) {
    wchar_t loaded[MAX_PATH]{};
    const DWORD count = module ? GetModuleFileNameW(module, loaded, MAX_PATH) : 0;
    if (!count || count >= MAX_PATH) return false;
    for (const bool wow64 : {true, false}) {
        const auto directory = SystemDirectory(wow64);
        if (directory.empty()) continue;
        const auto expected = directory + L"\\" + name;
        if (!_wcsicmp(loaded, expected.c_str())) { path = loaded; return NoReparseOnPath(path); }
    }
    return false;
}
// True when the file belongs to a Windows system catalog and that catalog's
// signature verifies. No UI, no network retrieval, no revocation download.
inline bool CatalogSigned(const std::wstring& path) {
    const auto system = SystemDirectory(false);
    if (system.empty()) return false;
    const HMODULE trust = LoadLibraryExW((system + L"\\wintrust.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!trust) return false;
    using Acquire2 = BOOL (WINAPI*)(HCATADMIN*, const GUID*, PCWSTR, PCCERT_STRONG_SIGN_PARA, DWORD);
    using CalcHash2 = BOOL (WINAPI*)(HCATADMIN, HANDLE, DWORD*, BYTE*, DWORD);
    using EnumCatalog = HCATINFO (WINAPI*)(HCATADMIN, BYTE*, DWORD, DWORD, HCATINFO*);
    using CatalogInfo = BOOL (WINAPI*)(HCATINFO, CATALOG_INFO*, DWORD);
    using ReleaseCatalog = BOOL (WINAPI*)(HCATADMIN, HCATINFO, DWORD);
    using ReleaseAdmin = BOOL (WINAPI*)(HCATADMIN, DWORD);
    using Verify = LONG (WINAPI*)(HWND, GUID*, LPVOID);
    const auto acquire = reinterpret_cast<Acquire2>(GetProcAddress(trust, "CryptCATAdminAcquireContext2"));
    const auto calculate = reinterpret_cast<CalcHash2>(GetProcAddress(trust, "CryptCATAdminCalcHashFromFileHandle2"));
    const auto enumerate = reinterpret_cast<EnumCatalog>(GetProcAddress(trust, "CryptCATAdminEnumCatalogFromHash"));
    const auto information = reinterpret_cast<CatalogInfo>(GetProcAddress(trust, "CryptCATCatalogInfoFromContext"));
    const auto release_catalog = reinterpret_cast<ReleaseCatalog>(GetProcAddress(trust, "CryptCATAdminReleaseCatalogContext"));
    const auto release_admin = reinterpret_cast<ReleaseAdmin>(GetProcAddress(trust, "CryptCATAdminReleaseContext"));
    const auto verify = reinterpret_cast<Verify>(GetProcAddress(trust, "WinVerifyTrust"));
    bool okay = false;
    if (acquire && calculate && enumerate && information && release_catalog && release_admin && verify) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            GUID subsystem = DRIVER_ACTION_VERIFY;  // the Windows system catalog store
            HCATADMIN admin = nullptr;
            if (acquire(&admin, &subsystem, BCRYPT_SHA256_ALGORITHM, nullptr, 0) && admin) {
                BYTE hash[64]{}; DWORD size = sizeof(hash);
                if (calculate(admin, file, &size, hash, 0) && size && size <= sizeof(hash)) {
                    const HCATINFO member = enumerate(admin, hash, size, 0, nullptr);
                    if (member) {
                        CATALOG_INFO catalog{}; catalog.cbStruct = sizeof(catalog);
                        if (information(member, &catalog, 0)) {
                            wchar_t tag[2 * sizeof(hash) + 1]{};
                            for (DWORD i = 0; i < size; ++i) swprintf_s(tag + 2 * i, 3, L"%02X", hash[i]);
                            WINTRUST_CATALOG_INFO subject{}; subject.cbStruct = sizeof(subject);
                            subject.pcwszCatalogFilePath = catalog.wszCatalogFile;
                            subject.pcwszMemberFilePath = path.c_str();
                            subject.pcwszMemberTag = tag;
                            subject.hMemberFile = file;
                            subject.pbCalculatedFileHash = hash; subject.cbCalculatedFileHash = size;
                            subject.hCatAdmin = admin;
                            WINTRUST_DATA data{}; data.cbStruct = sizeof(data);
                            data.dwUIChoice = WTD_UI_NONE; data.fdwRevocationChecks = WTD_REVOKE_NONE;
                            data.dwUnionChoice = WTD_CHOICE_CATALOG; data.pCatalog = &subject;
                            data.dwStateAction = WTD_STATEACTION_VERIFY;
                            data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE;
                            GUID action = DRIVER_ACTION_VERIFY;
                            okay = verify(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data) == ERROR_SUCCESS;
                            data.dwStateAction = WTD_STATEACTION_CLOSE;
                            verify(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
                        }
                        release_catalog(admin, member, 0);
                    }
                }
                release_admin(admin, 0);
            }
            CloseHandle(file);
        }
    }
    FreeLibrary(trust);
    return okay;
}
// The loaded module is the named Windows component of this installation.
inline bool Module(HMODULE module, const wchar_t* name) {
    std::wstring path;
    return LoadedFromSystem(module, name, path) && CatalogSigned(path);
}
}

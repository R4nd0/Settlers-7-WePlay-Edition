// The plain Gold process may offer the in-game lobby choice: LocalData of its own copy
// (<copy>\Data\Base\_Dbg\Bin\Release\Settlers7R.exe -> <copy>\LocalData).
std::wstring GoldDirectoryRoot() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring suffix = L"\\Data\\Base\\_Dbg\\Bin\\Release\\Settlers7R.exe";
    if (!length || length >= MAX_PATH || length <= suffix.size()
        || _wcsicmp(path + length - suffix.size(), suffix.c_str()) != 0) return {};
    return std::wstring(path, length - suffix.size()) + L"\\LocalData";
}

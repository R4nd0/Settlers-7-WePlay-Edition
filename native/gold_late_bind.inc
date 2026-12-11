// True late room binding for Gold (docs/OPEN-ROOMS-PLAN.md, step B). A plain
// Gold start runs its automatic account login once, before any room is known;
// with the stock configuration URL it fails in the original online-config step
// and the original account object returns to state 0 (offline). A room launch
// differs only by the guarded patches of IndependentSessionPrepare. Binding a
// room later installs exactly those patches on the owner thread while the
// account is idle and then asks the original account to log in again through
// its own public Login method (vtable slot 13, the call the Lua binding makes).
// All results still come from the original state machine against the room's
// local service; nothing is written to account, context or backend fields.
constexpr uintptr_t kAccountVtable = 0xb5705c, kAccountLoginSlot = 0xb57090, kAccountLogin = 0x658520;
std::vector<Patch> late_bind_patches;
bool late_bind_installed = false, late_bind_activated = false;

uintptr_t GoldLateBindAccount() {
    const uintptr_t main = *reinterpret_cast<uintptr_t*>(image + 0xcf83dc);
    if (!main || !ValidRange(reinterpret_cast<void*>(main), 0x48)
        || *reinterpret_cast<uintptr_t*>(main) != image + 0xb55600) return 0;
    const uintptr_t services = *reinterpret_cast<uintptr_t*>(main + 0x10);
    if (!ValidRange(reinterpret_cast<void*>(services), 0x10)) return 0;
    const uintptr_t head = *reinterpret_cast<uintptr_t*>(services + 8);
    if (!ValidRange(reinterpret_cast<void*>(head), 12)) return 0;
    uintptr_t node = *reinterpret_cast<uintptr_t*>(head), account = 0;
    for (unsigned int count = 0; node != head; ++count) {
        if (count == 128 || !ValidRange(reinterpret_cast<void*>(node), 12)) return 0;
        const uintptr_t service = *reinterpret_cast<uintptr_t*>(node + 8);
        if (ValidRange(reinterpret_cast<void*>(service), 0x94)
            && *reinterpret_cast<uintptr_t*>(service) == image + kAccountVtable) {
            if (account) return 0;
            account = service;
        }
        node = *reinterpret_cast<uintptr_t*>(node);
    }
    return account;
}

// The account must be idle (state 0) and its original login must never have been
// redirected: a second bind, or a process that already runs a room login, is refused.
bool GoldLateBindAccountIdle(uintptr_t& account) {
    account = GoldLateBindAccount();
    return account && ValidRange(reinterpret_cast<void*>(account), 0x94, true)
        && *reinterpret_cast<DWORD*>(account + 0x50) == 0
        && *reinterpret_cast<uintptr_t*>(image + kAccountLoginSlot) == image + kAccountLogin
        && !*reinterpret_cast<void**>(account + 0x18);
}

bool GoldLateBindInstall() {
    const auto* launch = CrossplayProduction::CurrentLaunch();
    uintptr_t account = 0;
    if (late_bind_installed || !launch || !launch->mixed || !launch->IsRoom()
        || GetCurrentThreadId() != owner_thread.load() || local_login_hook
        || !GoldLateBindAccountIdle(account) || !LocalLoginRendezVous()) return false;
    std::vector<Patch> patches;
    // The account was created with this process's plain identity and the game profile of
    // that name; the room login keeps it and only the room participant takes launch.name.
    char identity[65]{};
    if (strcpy_s(identity, local_identity_name) || !IndependentSessionPrepare(patches, *launch, identity)) return false;
    for (size_t i = 0; i < patches.size(); ++i) if (!Write(patches[i], true)) {
        for (size_t undo = i; undo; --undo) if (!Write(patches[undo - 1], false)) Stop();
        return false;
    }
    // The access key is normally set while the original RendezVous is constructed,
    // which already happened without it. Set it through the same original setter.
    const GoldQString key{L"WePlayGoldLoopback"};
    reinterpret_cast<void (__cdecl*)(const GoldQString*)>(image + 0x82bb80)(&key);
    local_login_key_set = true;
    // The room's local services answer only the Gold loopback slot (127.0.0.2), as at startup.
    if (!BindLateGoldLoopbackGuard(2) || !LocalLoginInstall()) {
        if (!local_login_hook) ReleaseLateGoldLoopbackGuard();
        for (size_t undo = patches.size(); undo; --undo) if (!Write(patches[undo - 1], false)) Stop();
        local_login_key_set = false;
        return false;
    }
    late_bind_patches = std::move(patches);
    late_bind_installed = true;
    LocalLoginReport("late-bind-installed");
    return true;
}

bool GoldLateBindUninstall() {
    if (!late_bind_installed || late_bind_activated || local_login_dispatched
        || GetCurrentThreadId() != owner_thread.load()) return false;
    if (local_login_hook && !UnhookWindowsHookEx(local_login_hook)) return false;
    local_login_hook = nullptr;
    if (!ReleaseLateGoldLoopbackGuard()) Stop();
    for (size_t undo = late_bind_patches.size(); undo; --undo)
        if (!Write(late_bind_patches[undo - 1], false)) Stop();
    late_bind_patches.clear();
    local_login_key_set = false;
    late_bind_installed = false;
    return true;
}

bool GoldLateBindActivate() {
    uintptr_t account = 0;
    if (!late_bind_installed || late_bind_activated || GetCurrentThreadId() != owner_thread.load()
        || !GoldLateBindAccountIdle(account) || !LocalLoginRendezVous()) return false;
    // The original online-config client resolved its host while it was constructed at
    // startup (the stock service). Replace that one string with the room's loopback
    // origin through the same original string constructor/destructor the patched
    // constructor path uses; the client, its job and results stay untouched.
    const uintptr_t client = *reinterpret_cast<uintptr_t*>(account + 0x24);
    if (!ValidRange(reinterpret_cast<void*>(client), 0x24, true)
        || *reinterpret_cast<uintptr_t*>(client) != image + 0xaec42c
        || client != *reinterpret_cast<uintptr_t*>(image + 0xccf26c) || !account_config_port) return false;
    char host[32]{};
    if (sprintf_s(host, "127.0.0.1:%u", account_config_port) <= 0) return false;
    reinterpret_cast<void (__thiscall*)(void*)>(image + 0x794180)(reinterpret_cast<void*>(client + 0x20));
    reinterpret_cast<void* (__thiscall*)(void*, const char*)>(image + 0x794120)(reinterpret_cast<void*>(client + 0x20), host);
    late_bind_activated = true;
    // Account::Login(false): sets state 1 and returns; the owner-thread updates do the rest.
    reinterpret_cast<int (__thiscall*)(void*, bool)>(image + kAccountLogin)(reinterpret_cast<void*>(account), false);
    LocalLoginReport("late-bind-login-requested");
    return true;
}

void GoldLateBindRegister() {
    CrossplayProduction::late_bind_install = &GoldLateBindInstall;
    CrossplayProduction::late_bind_uninstall = &GoldLateBindUninstall;
    CrossplayProduction::late_bind_activate = &GoldLateBindActivate;
}

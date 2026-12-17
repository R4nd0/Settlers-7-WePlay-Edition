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
// Leaving a late-bound room (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3). The original account cannot be brought
// back to its idle state: no logout is established for this executable, and the guarded SDK login is one per
// process. So the installation and the login are kept ("parked") while the process is a plain game again, and the
// next room reuses them. That only works while the launcher keeps the same local Gold service: a later bind is
// refused unless its login and configuration ports are the ones the account logged in with.
bool late_bind_parked = false, late_bind_rebinding = false;
// What a first bind overwrites for its room (IndependentSessionPrepare): the login and participant names, the two
// local ports and the switch that admits original sessions to the local simulation. A bind that does not happen
// puts the plain values back and forgets the room's login secret.
struct LateBindPlain {
    char login_name[65]{}, participant_name[65]{};
    unsigned int login_port = 0, config_port = 0;
    bool multiplayer = false, held = false;
} late_bind_plain;
void GoldLateBindKeepPlain() {
    memcpy(late_bind_plain.login_name, local_login_name, sizeof(late_bind_plain.login_name));
    memcpy(late_bind_plain.participant_name, local_participant_name, sizeof(late_bind_plain.participant_name));
    late_bind_plain.login_port = local_login_port;
    late_bind_plain.config_port = account_config_port;
    late_bind_plain.multiplayer = local_multiplayer_enabled;
    late_bind_plain.held = true;
}
void GoldLateBindRestorePlain() {
    if (!late_bind_plain.held) return;
    memcpy(local_login_name, late_bind_plain.login_name, sizeof(late_bind_plain.login_name));
    memcpy(local_participant_name, late_bind_plain.participant_name, sizeof(late_bind_plain.participant_name));
    local_login_port = late_bind_plain.login_port;
    account_config_port = late_bind_plain.config_port;
    local_multiplayer_enabled = late_bind_plain.multiplayer;
    SecureZeroMemory(local_login_secret, sizeof(local_login_secret));
    late_bind_plain = {};
}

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

// The room login completed and is still the one this process dispatched: account state 6 with its own backend.
bool GoldLateBindAccountLoggedIn() {
    return AccountLocalSceneAllowed() && GoldLateBindAccount() == account_login_owner;
}

// The login this bind started ended in the original configuration step and never reached the SDK: the account is
// idle again exactly as before the bind, so the whole installation can be removed.
bool GoldLateBindLoginNeverDispatched() {
    uintptr_t account = 0;
    return !local_login_dispatched && !local_login_backend && !local_login_context && GoldLateBindAccountIdle(account);
}

bool GoldLateBindInstall() {
    const auto* launch = CrossplayProduction::CurrentLaunch();
    uintptr_t account = 0;
    if (late_bind_parked) {
        // The next room of this process: nothing is installed or logged in again. Only the name other players see
        // changes; the account keeps the identity and the service it logged in with.
        if (!late_bind_installed || !late_bind_activated || late_bind_rebinding || !launch || !launch->mixed || !launch->IsRoom()
            || GetCurrentThreadId() != owner_thread.load()
            || launch->gold_auth_port != local_login_port || launch->gold_config_port != account_config_port
            || !GoldLateBindAccountLoggedIn() || strcpy_s(local_participant_name, launch->name.c_str())) return false;
        late_bind_rebinding = true;
        local_multiplayer_enabled = true;
        LocalLoginReport("late-bind-reused");
        return true;
    }
    if (late_bind_installed || !launch || !launch->mixed || !launch->IsRoom()
        || GetCurrentThreadId() != owner_thread.load() || local_login_hook
        || !GoldLateBindAccountIdle(account) || !LocalLoginRendezVous()) return false;
    std::vector<Patch> patches;
    // The account was created with this process's plain identity and the game profile of
    // that name; the room login keeps it and only the room participant takes launch.name.
    char identity[65]{};
    if (strcpy_s(identity, local_identity_name)) return false;
    GoldLateBindKeepPlain();
    if (!IndependentSessionPrepare(patches, *launch, identity)) { GoldLateBindRestorePlain(); return false; }
    for (size_t i = 0; i < patches.size(); ++i) if (!Write(patches[i], true)) {
        for (size_t undo = i; undo; --undo) if (!Write(patches[undo - 1], false)) Stop();
        GoldLateBindRestorePlain();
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
        GoldLateBindRestorePlain();
        return false;
    }
    late_bind_patches = std::move(patches);
    late_bind_installed = true;
    LocalLoginReport("late-bind-installed");
    return true;
}

bool GoldLateBindUninstall() {
    if (late_bind_parked) {
        // A reused installation whose room runtime did not start stays parked for the next attempt.
        if (GetCurrentThreadId() != owner_thread.load()) return false;
        late_bind_rebinding = false;
        local_multiplayer_enabled = false;
        return true;
    }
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
    // The process is a plain game again: no room name, port, secret or simulation switch of the bind stays behind.
    GoldLateBindRestorePlain();
    return true;
}

bool GoldLateBindActivate() {
    uintptr_t account = 0;
    if (late_bind_parked) {
        // The room runtime of the next room is up: the kept login serves it. No second Login call.
        if (!late_bind_rebinding || GetCurrentThreadId() != owner_thread.load() || !GoldLateBindAccountLoggedIn()) return false;
        late_bind_parked = late_bind_rebinding = false;
        LocalLoginReport("late-bind-login-reused");
        return true;
    }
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

// unbind-room, edition part. A logged-in account is parked with its installation; an account whose login never
// reached the SDK is idle, so the installation goes away like after a failed bind; anything else cannot be left.
enum class LateUnbindPlan : unsigned char { None, Park, Remove };
LateUnbindPlan late_unbind_plan = LateUnbindPlan::None;
LateUnbindPlan GoldLateUnbindDecide() {
    if (!late_bind_installed || !late_bind_activated || late_bind_parked
        || GetCurrentThreadId() != owner_thread.load()) return LateUnbindPlan::None;
    if (GoldLateBindAccountLoggedIn()) return LateUnbindPlan::Park;
    return GoldLateBindLoginNeverDispatched() ? LateUnbindPlan::Remove : LateUnbindPlan::None;
}

// Can the Gold side be left now? Changes nothing but the remembered answer.
bool GoldLateUnbindReady(const uintptr_t*, size_t) {
    late_unbind_plan = GoldLateUnbindDecide();
    return late_unbind_plan != LateUnbindPlan::None;
}

// Called after the room runtime closed, past the point of no return of LateUnbindRoom: it acts on the answer
// GoldLateUnbindReady gave and does not read the account a second time, so a change in between cannot stop the
// process. A call without that question decides now.
bool GoldLateUnbind() {
    const LateUnbindPlan plan = late_unbind_plan != LateUnbindPlan::None ? late_unbind_plan : GoldLateUnbindDecide();
    late_unbind_plan = LateUnbindPlan::None;
    if (plan == LateUnbindPlan::None || !late_bind_installed || !late_bind_activated || late_bind_parked
        || GetCurrentThreadId() != owner_thread.load()) return false;
    if (plan == LateUnbindPlan::Park) {
        late_bind_parked = true;
        // Without a room no original session of this process may be admitted to the local simulation.
        local_multiplayer_enabled = false;
        LocalLoginReport("late-bind-parked");
        return true;
    }
    late_bind_activated = false;
    if (!GoldLateBindUninstall()) { late_bind_activated = true; return false; }
    local_multiplayer_enabled = false;
    return true;
}

void GoldLateBindRegister() {
    CrossplayProduction::late_bind_install = &GoldLateBindInstall;
    CrossplayProduction::late_bind_uninstall = &GoldLateBindUninstall;
    CrossplayProduction::late_bind_activate = &GoldLateBindActivate;
    CrossplayProduction::late_unbind_ready = &GoldLateUnbindReady;
    CrossplayProduction::late_unbind_edition = &GoldLateUnbind;
}

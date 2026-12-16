// Authored fixtures for true late room binding (gold_late_bind.inc): no game image, no network.
namespace {
int lb_sequence = 0, lb_destroy_order = 0, lb_construct_order = 0, lb_login_order = 0;
void* lb_destroyed = nullptr; void* lb_constructed = nullptr; void* lb_login_this = nullptr;
char lb_text[64]{}; unsigned int lb_login_argument = 7;
void __cdecl LbDestroyed(void* self) { lb_destroyed = self; lb_destroy_order = ++lb_sequence; }
void __cdecl LbConstructed(void* self, const char* text) {
    lb_constructed = self; lb_construct_order = ++lb_sequence; strcpy_s(lb_text, text);
}
void __cdecl LbLogin(void* self, unsigned int argument) { lb_login_this = self; lb_login_argument = argument; lb_login_order = ++lb_sequence; }
__declspec(naked) void LbDestroyStub() { __asm { push ecx
    call LbDestroyed
    add esp, 4
    ret } }
__declspec(naked) void LbConstructStub() { __asm { push dword ptr [esp + 4]
    push ecx
    call LbConstructed
    add esp, 8
    mov eax, ecx
    ret 4 } }
__declspec(naked) void LbLoginStub() { __asm { push dword ptr [esp + 4]
    push ecx
    call LbLogin
    add esp, 8
    xor eax, eax
    ret 4 } }
void LbJump(uintptr_t rva, void* target) {
    auto* at = reinterpret_cast<unsigned char*>(image + rva);
    at[0] = 0xe9;
    const uint32_t relative = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(target) - reinterpret_cast<uintptr_t>(at) - 5);
    memcpy(at + 1, &relative, 4);
}
bool GoldLateBindGuards() {
    // Account scene: main -> service manager -> list with the account and the RendezVous.
    std::array<uintptr_t, 40> account{};
    std::array<uintptr_t, 18> main{};
    std::array<uintptr_t, 4> manager{};
    std::array<uintptr_t, 3> head{}, account_node{}, rendezvous_node{};
    std::array<uintptr_t, 9> rendezvous_service{};
    std::array<uintptr_t, 48> rendezvous{};
    std::array<uintptr_t, 12> client{};
    account[0] = image + kAccountVtable; account[0x24 / 4] = reinterpret_cast<uintptr_t>(client.data());
    client[0] = image + 0xaec42c;
    main[0] = image + 0xb55600; main[0x10 / 4] = reinterpret_cast<uintptr_t>(manager.data());
    manager[8 / 4] = reinterpret_cast<uintptr_t>(head.data());
    head[0] = reinterpret_cast<uintptr_t>(account_node.data());
    account_node[0] = reinterpret_cast<uintptr_t>(rendezvous_node.data()); account_node[2] = reinterpret_cast<uintptr_t>(account.data());
    rendezvous_node[0] = reinterpret_cast<uintptr_t>(head.data()); rendezvous_node[2] = reinterpret_cast<uintptr_t>(rendezvous_service.data());
    rendezvous_service[0] = image + 0xb56bbc; rendezvous_service[2] = reinterpret_cast<uintptr_t>(rendezvous.data());
    rendezvous[0] = image + 0xaec274;
    *reinterpret_cast<uintptr_t*>(image + 0xcf83dc) = reinterpret_cast<uintptr_t>(main.data());
    *reinterpret_cast<uintptr_t*>(image + 0xccf26c) = reinterpret_cast<uintptr_t>(client.data());
    *reinterpret_cast<uintptr_t*>(image + kAccountLoginSlot) = image + kAccountLogin;
    uintptr_t found = 0;
    if (GoldLateBindAccount() != reinterpret_cast<uintptr_t>(account.data()) || !GoldLateBindAccountIdle(found)
        || found != reinterpret_cast<uintptr_t>(account.data()) || !LocalLoginRendezVous()) return false;
    // Not idle: any login progress, an existing backend, a replaced Login slot, a second account.
    account[0x50 / 4] = 2; if (GoldLateBindAccountIdle(found)) return false; account[0x50 / 4] = 6;
    if (GoldLateBindAccountIdle(found)) return false; account[0x50 / 4] = 0;
    account[0x18 / 4] = 1; if (GoldLateBindAccountIdle(found)) return false; account[0x18 / 4] = 0;
    *reinterpret_cast<uintptr_t*>(image + kAccountLoginSlot) += 4; if (GoldLateBindAccountIdle(found)) return false;
    *reinterpret_cast<uintptr_t*>(image + kAccountLoginSlot) = image + kAccountLogin;
    rendezvous[0xb0 / 4] = 1; if (LocalLoginRendezVous()) return false; rendezvous[0xb0 / 4] = 0;
    std::array<uintptr_t, 40> other{}; std::array<uintptr_t, 3> other_node{};
    other[0] = image + kAccountVtable; other_node[2] = reinterpret_cast<uintptr_t>(other.data());
    other_node[0] = reinterpret_cast<uintptr_t>(rendezvous_node.data()); account_node[0] = reinterpret_cast<uintptr_t>(other_node.data());
    if (GoldLateBindAccount()) return false;
    account_node[0] = reinterpret_cast<uintptr_t>(rendezvous_node.data());
    if (GoldLateBindAccount() != reinterpret_cast<uintptr_t>(account.data())) return false;
    // Nothing is installed, so nothing may be activated or uninstalled; no plain process has a room launch.
    const DWORD thread = owner_thread.load();
    owner_thread.store(GetCurrentThreadId());
    late_bind_installed = false;
    if (GoldLateBindInstall() || GoldLateBindActivate() || GoldLateBindUninstall() || late_bind_installed) return false;
    // Activation: the stub Login runs once, after the configuration host string was destroyed and rebuilt.
    LbJump(0x794180, reinterpret_cast<void*>(&LbDestroyStub));
    LbJump(0x794120, reinterpret_cast<void*>(&LbConstructStub));
    LbJump(kAccountLogin, reinterpret_cast<void*>(&LbLoginStub));
    late_bind_installed = true; account_config_port = 61234;
    client[0] = image + 0xaec42c + 4; if (GoldLateBindActivate() || late_bind_activated || lb_sequence) return false;
    client[0] = image + 0xaec42c;
    *reinterpret_cast<uintptr_t*>(image + 0xccf26c) = 0; if (GoldLateBindActivate() || lb_sequence) return false;
    *reinterpret_cast<uintptr_t*>(image + 0xccf26c) = reinterpret_cast<uintptr_t>(client.data());
    account[0x50 / 4] = 1; if (GoldLateBindActivate() || lb_sequence) return false; account[0x50 / 4] = 0;
    if (!GoldLateBindActivate() || !late_bind_activated
        || lb_destroyed != &client[0x20 / 4] || lb_constructed != &client[0x20 / 4] || strcmp(lb_text, "127.0.0.1:61234")
        || lb_login_this != account.data() || lb_login_argument || lb_login_order != 3
        || lb_destroy_order != 1 || lb_construct_order != 2) return false;
    // A second activation, or an uninstall after activation, is refused.
    lb_sequence = 0; if (GoldLateBindActivate() || GoldLateBindUninstall() || lb_sequence) return false;
    // Leaving the room (unbind-room, Gold part). A login in flight decides nothing; another thread decides nothing.
    account[0x50 / 4] = 2; if (GoldLateUnbindReady(nullptr, 0) || GoldLateUnbind() || late_bind_parked) return false;
    // The login never reached the SDK and the account is idle again: the installation may be removed.
    account[0x50 / 4] = 0;
    if (!GoldLateBindLoginNeverDispatched() || !GoldLateUnbindReady(nullptr, 0)) return false;
    owner_thread.store(GetCurrentThreadId() + 1); if (GoldLateUnbindReady(nullptr, 0)) return false;
    owner_thread.store(GetCurrentThreadId());
    // A dispatched login that is not complete (or failed) can be neither parked nor removed.
    local_login_dispatched = true; if (GoldLateUnbindReady(nullptr, 0) || GoldLateUnbind()) return false;
    // Logged in with its own backend: the installation and the login are parked, nothing is called.
    void* const backend = &rendezvous[4];
    account[0x50 / 4] = 6; account[0x18 / 4] = reinterpret_cast<uintptr_t>(backend);
    local_login_backend = backend; account_login_owner = reinterpret_cast<uintptr_t>(account.data()); account_login_observed = true;
    local_login_port = 61233; local_multiplayer_enabled = true;
    if (!GoldLateBindAccountLoggedIn() || !GoldLateUnbindReady(nullptr, 0)) return false;
    account[0x18 / 4] += 4; if (GoldLateUnbindReady(nullptr, 0)) return false; account[0x18 / 4] -= 4;
    lb_sequence = 0;
    if (!GoldLateUnbind() || !late_bind_parked || local_multiplayer_enabled || !late_bind_installed || !late_bind_activated || lb_sequence) return false;
    if (GoldLateUnbindReady(nullptr, 0) || GoldLateUnbind()) return false;
    // Parked: no activation without a bind, and no plain process has a room launch to bind.
    if (GoldLateBindActivate() || GoldLateBindInstall() || !late_bind_parked || late_bind_rebinding) return false;
    // The next room of the same process: a real room launch through the handoff text.
    wchar_t folder[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, folder)) return false;
    const std::wstring wide = std::wstring(folder) + L"s7-gold-rebind-" + std::to_wstring(GetCurrentProcessId());
    std::string narrow; for (const wchar_t c : wide) narrow.push_back(static_cast<char>(c));
    Crossplay::Digest executable{}; executable[0] = 9;
    if (!CreateDirectoryW(wide.c_str(), nullptr) || !CrossplayProduction::PrepareLaunch(Crossplay::Edition::Gold, executable, wide)) return false;
    const auto handoff = [&](unsigned int auth, unsigned int config, const char* shown) {
        return "SLOT=2\nHOST_SLOT=1\nGENERATION=42\nMAP_SLOTS=413\nMAP=Maps/Skirmish/Monhaim\nCAPACITY=4\nPORT=32100\nSESSION=" + std::string(32, '1')
            + "\nKEY=" + std::string(64, '2') + "\nIDENTITY=7b" + std::string(30, '0') + "\nCONTENT=" + std::string(64, '4') + "\nNAME=" + shown
            + "\nPROFILE=" + narrow + "\nGOLD_AUTH_PORT=" + std::to_string(auth) + "\nGOLD_CONFIG_PORT=" + std::to_string(config) + "\n";
    };
    // Other ports mean another local service: the kept login cannot serve that room.
    if (!CrossplayProduction::BindRoomFromText(handoff(61235, 61234, "Second Room")) || GoldLateBindInstall() || late_bind_rebinding) return false;
    CrossplayProduction::UnbindRoom();
    if (!CrossplayProduction::BindRoomFromText(handoff(61233, 61236, "Second Room")) || GoldLateBindInstall() || late_bind_rebinding) return false;
    CrossplayProduction::UnbindRoom();
    if (!CrossplayProduction::BindRoomFromText(handoff(61233, 61234, "Second Room"))) return false;
    // The account is no longer logged in: refused. Another thread: refused.
    account[0x50 / 4] = 0; if (GoldLateBindInstall() || late_bind_rebinding) return false; account[0x50 / 4] = 6;
    owner_thread.store(GetCurrentThreadId() + 1); if (GoldLateBindInstall()) return false; owner_thread.store(GetCurrentThreadId());
    if (!GoldLateBindInstall() || !late_bind_rebinding || !late_bind_parked || !local_multiplayer_enabled
        || strcmp(local_participant_name, "Second Room") || GoldLateBindInstall()) return false;
    // The room runtime did not start: the reused installation stays parked.
    if (!GoldLateBindUninstall() || !late_bind_parked || late_bind_rebinding || local_multiplayer_enabled) return false;
    if (!GoldLateBindInstall() || !late_bind_rebinding) return false;
    // The login got lost before the runtime was up: activation is refused and the installation stays parked.
    account[0x18 / 4] = 0; if (GoldLateBindActivate() || !late_bind_parked) return false;
    account[0x18 / 4] = reinterpret_cast<uintptr_t>(backend);
    if (!GoldLateBindActivate() || late_bind_parked || late_bind_rebinding || lb_sequence) return false;
    // Bound again: neither a second activation nor an uninstall, and the room can be left again.
    if (GoldLateBindActivate() || GoldLateBindUninstall() || !GoldLateUnbindReady(nullptr, 0)) return false;
    // The answer stands: the account dropping its login after the question (the room's hooks are already gone
    // then) still parks instead of failing, and the question is not kept for a later call.
    account[0x50 / 4] = 0;
    if (!GoldLateUnbind() || !late_bind_parked || local_multiplayer_enabled || lb_sequence) return false;
    if (GoldLateUnbind() || GoldLateUnbindReady(nullptr, 0)) return false;
    // Parked with the login gone: no later room can reuse it (the restart case), and a refusal changes nothing.
    CrossplayProduction::UnbindRoom();
    if (!CrossplayProduction::BindRoomFromText(handoff(61233, 61234, "Third Room")) || GoldLateBindInstall() || GoldLateBindInstall()
        || !late_bind_parked || late_bind_rebinding || local_multiplayer_enabled) return false;
    // The same request is taken again once the login is there.
    account[0x50 / 4] = 6;
    if (!GoldLateBindInstall() || !late_bind_rebinding || !GoldLateBindUninstall() || late_bind_rebinding) return false;
    CrossplayProduction::UnbindRoom();
    // A first bind that does not happen leaves no room name, port, secret or simulation switch behind.
    char kept_login[65]{}, kept_secret[65]{};
    memcpy(kept_login, local_login_name, sizeof(kept_login)); memcpy(kept_secret, local_login_secret, sizeof(kept_secret));
    strcpy_s(local_login_name, "PlainName"); memset(local_participant_name, 0, sizeof(local_participant_name));
    local_login_port = 0; account_config_port = 0; local_multiplayer_enabled = false;
    GoldLateBindRestorePlain();
    if (strcmp(local_login_name, "PlainName") || late_bind_plain.held) return false;
    GoldLateBindKeepPlain();
    strcpy_s(local_login_name, "RoomIdentity"); strcpy_s(local_participant_name, "Room Player"); strcpy_s(local_login_secret, "0123456789abcdef");
    local_login_port = 61233; account_config_port = 61234; local_multiplayer_enabled = true;
    if (!late_bind_plain.held) return false;
    GoldLateBindRestorePlain();
    if (strcmp(local_login_name, "PlainName") || local_participant_name[0] || local_login_port || account_config_port
        || local_multiplayer_enabled || late_bind_plain.held) return false;
    for (const char c : local_login_secret) if (c) return false;
    memcpy(local_login_name, kept_login, sizeof(kept_login)); memcpy(local_login_secret, kept_secret, sizeof(kept_secret));
    RemoveDirectoryW(wide.c_str());
    late_bind_parked = late_bind_rebinding = false; local_login_dispatched = account_login_observed = false;
    local_login_backend = nullptr; account_login_owner = 0; local_login_port = 0; local_multiplayer_enabled = false;
    memset(local_participant_name, 0, sizeof(local_participant_name));
    late_bind_installed = late_bind_activated = false; account_config_port = 0;
    owner_thread.store(thread);
    *reinterpret_cast<uintptr_t*>(image + 0xcf83dc) = 0;
    *reinterpret_cast<uintptr_t*>(image + 0xccf26c) = 0;
    std::printf("Gold late bind: idle-account, RendezVous and duplicate-account guards, refused install/activate/uninstall without a bind, ordered host replacement then one original Login call, and leaving a room with the login parked and reused by the next room on unchanged ports passed.\n");
    return true;
}
}

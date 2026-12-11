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
    late_bind_installed = late_bind_activated = false; account_config_port = 0;
    owner_thread.store(thread);
    *reinterpret_cast<uintptr_t*>(image + 0xcf83dc) = 0;
    *reinterpret_cast<uintptr_t*>(image + 0xccf26c) = 0;
    std::printf("Gold late bind: idle-account, RendezVous and duplicate-account guards, refused install/activate/uninstall without a bind, and ordered host replacement then one original Login call passed.\n");
    return true;
}
}

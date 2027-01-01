// Exercises the session end guard against synthetic objects laid out like the game's.
// No game file is loaded and no native game function is called.
#include "session_end_guard.h"
#include <cstdio>

namespace {
using namespace SessionEndGuard;
int failures = 0;
void Check(bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }

uintptr_t At(const void* p) { return reinterpret_cast<uintptr_t>(p); }
struct Node { uintptr_t next, previous, value; };
struct Request { uintptr_t table; unsigned char body[0x18c]; uintptr_t& Word(unsigned at) { return *reinterpret_cast<uintptr_t*>(reinterpret_cast<unsigned char*>(this) + at); } };
struct Object { uintptr_t table; uintptr_t words[0x40]; };

uintptr_t deleted = 0, delete_flag = 0;
void __fastcall Delete(void* self, void*, unsigned flag) { deleted = At(self); delete_flag = flag; }
unsigned answers = 0;
void __fastcall Answer(void*, void*, void*, void*) { ++answers; }

uintptr_t session_table[Slots]{}, request_table[3]{}, other_table[3]{}, registry_table[1]{}, service_table[1]{};
unsigned char manager_memory[0xa60]{};
uintptr_t manager = At(manager_memory);
bool told_kept = false; unsigned told = 0;
void __cdecl Tell(bool kept, unsigned requests) { told_kept = kept; told = requests; }

void End(Object& session) {  // delete through the table, as the game does
    using Method = void (__thiscall*)(void*, unsigned);
    reinterpret_cast<Method>(reinterpret_cast<uintptr_t*>(session.table)[0])(&session, 1);
}
void Deliver(Request& request) {  // what every request does with its answer
    using Method = void (__thiscall*)(void*, void*, void*);
    auto* receiver = reinterpret_cast<uintptr_t*>(request.Word(Receiver));
    uintptr_t before = 0, after = 0; int result = 0;
    __asm mov before, esp
    reinterpret_cast<Method>(reinterpret_cast<uintptr_t*>(receiver[0])[AnswerSlot])(receiver, &result, &result);
    __asm mov after, esp
    Check(before == after, "the silent receiver keeps the stack");
}
}  // namespace

int main() {
    session_table[0] = At(reinterpret_cast<void*>(&Delete)); session_table[AnswerSlot] = At(reinterpret_cast<void*>(&Answer));
    request_table[2] = 0x1234; other_table[2] = 0x5678;
    Edition mine{At(session_table), session_table[0], At(&manager), At(registry_table), 0x1234};

    Edition wrong = mine; wrong.destroy += 1;
    Check(!Install(wrong) && session_table[0] == mine.destroy, "an unknown method is left alone");

    Object ending{At(session_table)}, other{At(session_table)};
    Request first{At(request_table)}, second{At(request_table)}, foreign{At(other_table)};
    first.Word(Receiver) = At(&ending); second.Word(Receiver) = At(&other); foreign.Word(Receiver) = At(&ending);
    Node requests_end{}, a{}, b{}, c{};
    requests_end.next = At(&a); a = {At(&b), 0, At(&first)}; b = {At(&c), 0, At(&second)}; c = {At(&requests_end), 0, At(&foreign)};
    uintptr_t open[2] = {At(&requests_end), 3};
    Object registry{At(registry_table)}, service{At(service_table)};
    *reinterpret_cast<uintptr_t*>(reinterpret_cast<unsigned char*>(&registry) + OpenRequests) = At(open);
    Node services_end{}, s1{}, s2{};
    services_end.next = At(&s1); s1 = {At(&s2), 0, At(&service)}; s2 = {At(&services_end), 0, At(&registry)};
    *reinterpret_cast<uintptr_t*>(manager_memory + Services) = At(&services_end);
    auto& kept = *reinterpret_cast<uintptr_t*>(manager_memory + KeptSession); kept = At(&other);

    Check(Install(mine) && session_table[0] != mine.destroy, "installed");
    Check(!Install(mine), "not installed twice");
    notify = &Tell;

    End(ending);
    Check(deleted == At(&ending) && delete_flag == 1, "the game still deletes the session");
    Check(kept == At(&other), "another session stays the kept one");
    Check(first.Word(Receiver) == At(&silent), "its open request answers nobody");
    Check(second.Word(Receiver) == At(&other), "a request of another session is left alone");
    Check(foreign.Word(Receiver) == At(&ending), "an object of another class is left alone");
    Check(!told_kept && told == 1, "one request reported");
    Deliver(first); Check(answers == 0, "the answer goes nowhere");
    Deliver(second); Check(answers == 1, "the other session gets its answer");

    End(other);
    Check(kept == 0 && deleted == At(&other), "the manager forgets the deleted session");
    Check(second.Word(Receiver) == At(&silent) && told_kept && told == 1, "both reported");

    // No list yet, no manager, and a list that never ends.
    *reinterpret_cast<uintptr_t*>(manager_memory + Services) = 0; deleted = 0; End(ending); Check(deleted == At(&ending), "without services");
    manager = 0; deleted = 0; End(ending); Check(deleted == At(&ending), "without a manager");
    manager = At(manager_memory); *reinterpret_cast<uintptr_t*>(manager_memory + Services) = At(&services_end);
    c.next = At(&a); deleted = 0; End(ending); Check(deleted == At(&ending), "a list in a circle ends");

    std::printf(failures ? "session end guard: %d failures\n" : "session end guard: PASS\n", failures);
    return failures != 0;
}

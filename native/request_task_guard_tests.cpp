// Exercises the request task guard against synthetic orders and synthetic call sites.
// No game file is loaded and no native game function is called.
#include "request_task_guard.h"
#include <cstdio>
#include <vector>

namespace {
using namespace RequestTaskGuard;
constexpr size_t ImageSize = 0x530000;
int failures = 0;
void Check(bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }

struct Order { unsigned char bytes[0xe8] = {}; };
void Link(Order& child, Order* parent) { memcpy(child.bytes + ParentOffset, &parent, 4); }

unsigned notified = 0;
void OnNotify(uint32_t, uint32_t) { ++notified; }

struct Registers { uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax; };  // order of pushad

// Calls a site with the given registers and returns all registers afterwards.
Registers CallWith(uintptr_t site, Registers given) {
    Registers after{};
    __asm {
        pushad
        mov eax, site
        push eax
        mov edi, given.edi
        mov esi, given.esi
        mov ebx, given.ebx
        mov edx, given.edx
        mov ecx, given.ecx
        mov eax, given.eax
        call dword ptr [esp]
        mov after.edi, edi
        mov after.esi, esi
        mov after.ebx, ebx
        mov after.edx, edx
        mov after.ecx, ecx
        mov after.eax, eax
        add esp, 4
        popad
    }
    return after;
}

void WriteCall(unsigned char* image, uintptr_t rva, uintptr_t target) {
    const auto distance = static_cast<int32_t>(target - (rva + 5));
    image[rva] = 0xe8;
    memcpy(image + rva + 1, &distance, 4);
    image[rva + 5] = 0xc3;
}

bool SameRoot(Call call) { return call == Call::GoldSameRoot || call == Call::HistorySameRoot; }

void TestEdition(Edition edition) {
    auto* image = static_cast<unsigned char*>(VirtualAlloc(nullptr, ImageSize, MEM_COMMIT | MEM_RESERVE,
                                                           PAGE_EXECUTE_READWRITE));
    if (!image) { Check(false, "memory"); return; }
    const auto base = reinterpret_cast<uintptr_t>(image);
    const Sites sites = SitesOf(edition);
    // Stand-ins: "may take" answers 1, "same root" answers 0, so nothing is refused without the guard.
    const unsigned char yes[] = {0xb8, 1, 0, 0, 0, 0xc3}, no[] = {0xb8, 0, 0, 0, 0, 0xc3};
    for (unsigned i = 0; i < sites.count; ++i) {
        memcpy(image + sites.rows[i].target, SameRoot(sites.rows[i].call) ? no : yes, sizeof(yes));
        WriteCall(image, sites.rows[i].rva, sites.rows[i].target);
    }
    const auto& last = sites.rows[sites.count - 1];
    WriteCall(image, last.rva, last.target + 1);
    const std::vector<unsigned char> before(image, image + ImageSize);
    Check(!Install(edition, base), "an unexpected call site is refused");
    Check(memcmp(before.data(), image, ImageSize) == 0, "a refused install changes nothing");
    WriteCall(image, last.rva, last.target);
    Check(Install(edition, base), "install");
    Check(!Install(edition, base), "a second install is refused");

    Order root, middle, asking, other;
    Link(middle, &root);
    Link(asking, &middle);
    for (unsigned i = 0; i < sites.count; ++i) {
        const auto& site = sites.rows[i];
        const uint32_t allowed = SameRoot(site.call) ? 0 : 1, refused = 1 - allowed;
        const auto answers = [&](Order& from, Order& by, uint32_t expected, const char* what) {
            const auto a = reinterpret_cast<uint32_t>(from.bytes), b = reinterpret_cast<uint32_t>(by.bytes);
            Registers given{1, 2, 0, 0, 3, 4, 5, 6};
            switch (site.call) {
                case Call::GoldPriority: given.eax = a; given.ecx = b; break;
                case Call::GoldSameRoot: given.eax = a; given.edi = b; break;
                case Call::HistoryPriority: given.edx = a; given.ecx = b; break;
                case Call::HistorySameRoot: given.ecx = a; given.edx = b; break;
            }
            const Registers after = CallWith(base + site.rva, given);
            Check(after.eax == expected, what);
            Check(after.edi == given.edi && after.esi == given.esi && after.ebx == given.ebx && after.edx == given.edx && after.ecx == given.ecx,
                  "registers are kept");
        };
        notified = 0;
        answers(other, asking, allowed, "unrelated order: original answer");
        answers(asking, root, allowed, "sub-order: original answer");
        answers(asking, asking, allowed, "same order: original answer");
        Check(notified == 0, "no message without a parent");
        answers(middle, asking, refused, "parent is refused");
        answers(root, asking, refused, "parent of the parent is refused");
        Check(notified == 2, "one message for each refusal");
    }
    VirtualFree(image, 0, MEM_RELEASE);
}
}  // namespace

int main() {
    notify = &OnNotify;
    TestEdition(Edition::Gold);
    TestEdition(Edition::UbisoftHistory);
    TestEdition(Edition::SteamHistory);
    Order other, loop;
    Link(loop, &loop);
    Check(!IsParent(other.bytes, loop.bytes), "a damaged chain ends");
    if (failures) std::printf("request task guard: %d failures\n", failures);
    else std::printf("request task guard: ok\n");
    return failures ? 1 : 0;
}

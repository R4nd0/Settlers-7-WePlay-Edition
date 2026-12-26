// The memory of shown versions: halves add up, way back, waiting, end of a tree's list. No engine code.
#include "lod_dissolve.h"
#include <cstdio>
#include <utility>
#include <vector>
using namespace lod_dissolve;
static int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)

static Item Tree(uint32_t kind, uint32_t level, uint32_t passes, const void* owner, const void* mesh = nullptr) {
    return {kind << 24 | level << 16 | 7, passes << 24 | 84 << 8 | (Mesh(kind) ? 3u : 0x99u), mesh, owner};
}
int main() {
    CHECK(Range(0, 64) == 0 && Range(0, 10) == 0xA00 && Range(10, 64) == 0x400A);
    CHECK(Progress(100, 100, 400) == 1 && Progress(499, 100, 400) == 63 && Progress(500, 100, 400) == 64);
    CHECK(EndCoverage(90, 100, .08f) == 64 && EndCoverage(100, 100, .08f) == 0 && EndCoverage(96, 100, .08f) == 32 && EndCoverage(90, 100, .2f) == 32);
    for (uint32_t part = 1; part < 64; ++part) {
        const uint32_t a = TreeRange(TreeCode(part, false)), b = TreeRange(TreeCode(part, true));
        CHECK((a & 255) == 0 && a >> 8 == part && (b & 255) == part && b >> 8 == 64);
    }
    CHECK(TreeRange(0) == 0 && TreeRange(3) == 0);
    {   // models
        Clock clock; Budget budget; ModelEntry entry; int model = 0, other = 0;
        auto frame = [&](uint32_t time, int wanted, const void* m) {
            clock.Next(time); budget.Reset(); return Choose(entry, false, m, wanted, clock, 400, budget); };
        auto c = frame(1000, 2, &model); CHECK(c.shown == 2 && c.old < 0);
        c = frame(1016, 2, &model); CHECK(c.old < 0);
        c = frame(1032, 1, &model); CHECK(c.shown == 1 && c.old == 2 && c.part == 1);
        c = frame(1132, 1, &model); CHECK(c.old == 2 && c.part == 16);
        c = frame(1132, 0, &model); CHECK(c.shown == 1 && c.old == 2);         // third version waits
        c = frame(1132, 2, &model); CHECK(c.shown == 2 && c.old == 1 && c.part >= 47 && c.part <= 49);
        c = frame(1233, 2, &model); CHECK(c.shown == 2 && c.old < 0);
        c = frame(1240, 0, &other); CHECK(c.shown == 0 && c.old < 0);          // other model at this address
        budget.limit = 0; c = frame(1250, 1, &other); CHECK(c.shown == 0 && c.old < 0 && budget.waiting == 1);
        budget.limit = 9; c = frame(1260, 1, &other); CHECK(c.shown == 1 && c.old == 0);
        c = frame(5000, 2, &other); CHECK(c.shown == 2 && c.old < 0);          // after a long gap
        clock.Next(5010); c = frame(5020, 1, &other); CHECK(c.shown == 1 && c.old < 0);  // not seen for a frame
    }
    {   // a few pixels: at once, without a place in the budget; a change that runs goes on
        Clock clock; clock.period = 100; Budget budget; budget.limit = 0; ModelEntry entry; int model = 0;
        auto frame = [&](uint32_t time, int wanted, bool tiny) { clock.Next(time); budget.Reset(); return Choose(entry, false, &model, wanted, clock, 400, budget, tiny); };
        frame(1010, 1, true); frame(1020, 1, true);
        auto c = frame(1030, 2, true); CHECK(c.shown == 1 && c.old < 0);           // together with the others of the period
        c = frame(1106, 2, true); CHECK(c.shown == 2 && c.old < 0 && !budget.used && !budget.waiting);
        c = frame(1206, Gone, true); CHECK(c.shown == Gone && c.old < 0 && Draw(c).first == -1);
        budget.limit = 9; c = frame(1306, 1, false); CHECK(c.shown == 1 && c.old == Gone && budget.used == 1);
        c = frame(1350, 1, true); CHECK(c.shown == 1 && c.old == Gone && c.part > 1 && budget.used == 1);
    }
    {   // with a period: what wants to change in between waits with its old version, then all have one range
        Clock clock; clock.period = 100; Budget budget; ModelEntry a, b; int model = 0;
        auto frame = [&](uint32_t time, int first, int second) {
            clock.Next(time); budget.Reset();
            return std::pair{Choose(a, false, &model, first, clock, 400, budget), Choose(b, false, &model, second, clock, 400, budget)}; };
        frame(1010, 1, 1); frame(1020, 1, 1);
        auto c = frame(1040, 2, 1); CHECK(c.first.shown == 1 && c.first.old < 0 && !budget.used && !budget.waiting);
        c = frame(1090, 2, 2); CHECK(c.first.shown == 1 && c.second.shown == 1);
        c = frame(1106, 2, 2); CHECK(c.first.shown == 2 && c.first.old == 1 && c.second.shown == 2 && c.first.part == c.second.part && c.first.part == 1);
        c = frame(1150, 1, 2); CHECK(c.first.shown == 2 && c.first.old == 1 && c.first.part == c.second.part && c.first.part > 1);  // the way back waits as well
        c = frame(1206, 1, 2); CHECK(c.first.shown == 1 && c.first.old == 2 && c.first.part >= 47 && c.second.shown == 2 && c.second.part <= 17);
        c = frame(1330, 1, 2); CHECK(c.first.shown == 1 && c.first.old < 0 && c.second.old == 1);
        c = frame(1520, 1, 2); CHECK(c.second.shown == 2 && c.second.old < 0);
        TreeEntry tree; const Part near_{1, 0, nullptr}, far_{2, 0, nullptr};
        auto grow = [&](uint32_t time, const Part& part) { clock.Next(time); return Choose(tree, false, &model, &part, 1, clock, 400, budget); };
        CHECK(grow(1610, near_) == 64 && grow(1620, far_) == 64 && tree.shown[0].key == 1 && !tree.old_count);
        CHECK(grow(1705, far_) == 1 && tree.shown[0].key == 2 && tree.old_count == 1);
        CHECK(grow(1750, near_) > 1 && tree.shown[0].key == 2);
        CHECK(grow(1805, near_) >= 47 && tree.shown[0].key == 1);
    }
    {   // the two passes of a model: together every pixel once, or the part that is left of a single version
        for (uint32_t part = 1; part < 64; ++part) {
            auto d = Draw({1, 2, part}); CHECK(d.first == 1 && d.second == 2 && d.lo == 0 && d.hi == part);
            d = Draw({Gone, 2, part}); CHECK(d.first == 2 && d.second < 0 && d.lo == part && d.hi == 64);
            d = Draw({1, Gone, part}); CHECK(d.first == 1 && d.second < 0 && d.lo == 0 && d.hi == part);
        }
        auto d = Draw({Gone, -1, 64}); CHECK(d.first < 0 && d.second < 0);
        d = Draw({3, -1, 64}); CHECK(d.first == 3 && d.lo == 0 && d.hi == 64);
    }
    {   // table with many objects and reuse
        struct Small { uint32_t key = 0, frame = 0, value = 0; };
        Table<Small> table(16); bool fresh;
        for (uint32_t frame = 10; frame < 60; ++frame)
            for (uint32_t k = 1; k <= 300; ++k) {
                auto* e = table.Get((k + frame / 10 * 1000) * 16, frame, fresh);
                CHECK(e && fresh == (frame % 10 == 0) && (fresh || e->value == k));
                e->frame = frame; e->value = k;
            }
        CHECK(table.Capacity() <= 4096);
    }
    {   // trees
        Trees trees; int resource = 0, mesh_a = 0, mesh_b = 0; alignas(16) char owner[4][16];
        uint32_t left = 64; bool shade = true;
        auto model = [&](const void*) { return TreeFacts{&resource, left, shade}; };
        std::vector<Item> list(64); uint32_t count = 0;
        auto frame = [&](uint32_t time, std::vector<Item> wanted) {
            trees.clock.Next(time); std::copy(wanted.begin(), wanted.end(), list.begin());
            count = trees.Frame(list.data(), static_cast<uint32_t>(wanted.size()), 64, 400, model); };
        const std::vector<Item> near_ = {Tree(1,0,1,owner[0]), Tree(2,0,1,owner[0]), Tree(3,0,1,owner[0]),
            Tree(1,0,2,owner[0]), Tree(7,0,1,owner[1]), Tree(4,0,1,owner[2],&mesh_a)};
        const std::vector<Item> far_ = {Tree(1,1,1,owner[0]), Tree(3,1,1,owner[0]),
            Tree(1,0,2,owner[0]), Tree(7,0,1,owner[1]), Tree(4,0,1,owner[2],&mesh_b)};
        frame(1000, near_); CHECK(count == 6);
        for (uint32_t i = 0; i < 5; ++i) CHECK((list[i].bits & 0xff) == 0);
        CHECK((list[5].bits & 0xff) == 3);
        frame(1016, near_); CHECK(count == 6);
        frame(1116, far_);
        CHECK(count == 5 + 3 + 1 && trees.budget.used == 2);
        uint32_t fresh = 0, old = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t code = list[i].bits & 0xff;
            if (code == TreeCode(1, false)) ++fresh; else if (code == TreeCode(1, true)) ++old;
            CHECK((list[i].bits >> 8 & 0xff) == 84 && Passes(list[i]) != 0);
        }
        CHECK(fresh == 3 && old == 4);
        frame(1316, far_); CHECK(count == 9);
        frame(1520, far_); CHECK(count == 5);
        for (uint32_t i = 0; i < count; ++i) CHECK((list[i].bits & 0x80) == 0);
        trees.budget.limit = 0;                                                   // waits with the old version
        frame(1536, near_); CHECK(count == 6);
        CHECK(Passes(list[2]) == 0 && (list[0].key >> 16 & 255) == 1 && (list[1].key >> 16 & 255) == 1
            && list[5].mesh == &mesh_b);
        trees.budget.limit = 100;
        frame(1552, near_); CHECK(count == 6 + 2 + 1);
        frame(1652, far_); CHECK(count == 5 + 3 + 1);                              // way back
        frame(9000, near_); CHECK(count == 6);
        // Its shadow alone leaves in time, turns round, stays away without a code, and comes back in time.
        auto shadow = [&](uint32_t code, bool drawn) {
            CHECK(count == 6);
            for (uint32_t i = 0; i < 5; ++i) CHECK(Passes(list[i]) == (Shadow(near_[i]) && !drawn ? 0u : Passes(near_[i])) && (!Passes(list[i]) || (list[i].bits & 0xff) == (Shadow(near_[i]) ? code : 0u))); };
        shade = false; frame(9008, near_); shadow(TreeCode(1, true), true);
        frame(9208, near_); shadow(TreeCode(32, true), true);
        shade = true; frame(9216, near_); shadow(TreeCode(Progress(9216, Reversed(9216, 9008, 400), 400), false), true);
        frame(9620, near_); shadow(0, true);
        shade = false; frame(9630, near_); frame(10040, near_); shadow(0, false); frame(10050, near_); shadow(0, false);
        shade = true; frame(10060, near_); shadow(TreeCode(1, false), true); frame(10470, near_); shadow(0, true);
        shade = false; trees.budget.limit = 0; frame(10480, near_); shadow(0, true); trees.budget.limit = 100;   // no room: it stays
        frame(12000, near_); shadow(0, false);                                   // first seen beyond its end: away from the start
        shade = true; frame(14000, near_);
        left = 20; frame(14016, near_); CHECK(count == 6);
        for (uint32_t i = 0; i < 6; ++i) CHECK((list[i].bits & 0xff) == (Shadow(near_[i]) ? 0u : TreeCode(20, false)) && Passes(list[i]) == Passes(near_[i]));
        CHECK(list[5].mesh == &mesh_a && Kind(list[5]) == 4);
        left = 0; shade = false; frame(16000, near_); for (uint32_t i = 0; i < 6; ++i) CHECK(!Passes(list[i]));
    }
    {
        Keys keys; int a, b; keys.Reset();
        const auto first = keys.Get(&a, 5, 1, 2);
        CHECK(keys.Get(&a, 5, 1, 2) == first && keys.Get(&a, 5, 1, 2) != first && keys.Get(&b, 5, 1, 2) != first && keys.Get(&a, 6, 1, 2) != first);
    }
    std::printf("%d lod-dissolve checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

// Level of detail without a visible change (docs/REMASTER-LOD.md): what was shown per object, which two
// versions share its pixels now and with which part. No engine or device code, tested on its own.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>

namespace lod_dissolve {
// Shared with the On12 host, which owns the memory (export WePlayLodDissolveState).
struct HostBlock {
    uint32_t size, version;
    volatile uint32_t ready, draw, fading, dropped, native_ready, reserved[9];
};
static_assert(sizeof(HostBlock) == 64);

constexpr uint32_t Whole = 0, Levels = 64;
constexpr uint32_t Range(uint32_t lo, uint32_t hi) { return lo == 0 && hi >= Levels ? Whole : lo | hi << 8; }

// Part of the new version, 1..63 while a change runs, 64 = finished.
inline uint32_t Progress(uint32_t now, uint32_t start, uint32_t duration) {
    const uint32_t elapsed = now - start;
    if (elapsed >= duration) return Levels;
    return 1 + static_cast<uint32_t>(static_cast<uint64_t>(elapsed) * 63 / duration);
}
// Start of the way back, so that the other half keeps the part it has.
inline uint32_t Reversed(uint32_t now, uint32_t start, uint32_t duration) {
    const uint32_t elapsed = now - start;
    return elapsed >= duration ? now : now - (duration - elapsed);
}
// Coverage at the end of the range, 0..64: it falls over the last `share` of the distance.
inline uint32_t EndCoverage(float distance, float last, float share) {
    const float part = (last - distance) / (last * share);
    if (!(part > 0)) return 0;
    return part >= 1 ? Levels : static_cast<uint32_t>(part * Levels);
}

struct Clock {
    uint32_t frame = 2, now = 0;
    // Changes begin (and turn round) only in the first frame of a period: what began together has the same range
    // all the way and is drawn in one batch. 0: in every frame.
    uint32_t period = 0;
    bool begin = true;
    // A long pause between two frames (loading, menu) ends every memory of the picture before it.
    void Next(uint32_t time) { frame += time - now > 1000 ? 2 : 1; begin = !period || time / period != now / period; now = time; }
    bool Previous(uint32_t seen) const { return seen + 1 == frame; }
};

// Open addressing by pointer. Entries that were not touched in the last frame are dead and are reused.
template<class Entry> class Table {
    std::unique_ptr<Entry[]> entries_;
    uint32_t mask_, used_ = 0;
    static uint32_t Hash(uint32_t key) { key *= 0x9E3779B1u; return key ^ key >> 15; }
    Entry* Slot(uint32_t key, uint32_t frame, bool& found) {
        Entry* dead = nullptr;
        for (uint32_t i = Hash(key);; ++i) {
            auto& entry = entries_[i & mask_];
            if (entry.key == key) { found = true; return &entry; }
            if (!entry.key) { found = false; return dead ? dead : &entry; }
            if (!dead && entry.frame + 1 < frame) dead = &entry;
        }
    }
    bool Rebuild(uint32_t frame) {
        const uint32_t size = mask_ + 1;
        uint32_t live = 0;
        for (uint32_t i = 0; i < size; ++i) if (entries_[i].key && entries_[i].frame + 1 >= frame) ++live;
        std::unique_ptr<Entry[]> old = std::move(entries_);
        const uint32_t next = live > size / 4 ? size * 2 : size;
        entries_.reset(new(std::nothrow) Entry[next]());
        if (!entries_) { entries_ = std::move(old); return false; }
        mask_ = next - 1; used_ = live;
        for (uint32_t i = 0; i < size; ++i)
            if (old[i].key && old[i].frame + 1 >= frame) { bool found; *Slot(old[i].key, 0, found) = old[i]; }
        return true;
    }
public:
    explicit Table(uint32_t size) : entries_(new Entry[size]()), mask_(size - 1) {}
    // The entry of the key. `fresh`: nothing is known about it. nullptr: no memory.
    Entry* Get(uint32_t key, uint32_t frame, bool& fresh) {
        if (used_ * 2 > mask_ && !Rebuild(frame) && used_ + 2 > mask_) return nullptr;
        bool found = false;
        Entry* entry = Slot(key, frame, found);
        fresh = !found;
        if (!found) { if (!entry->key) ++used_; *entry = Entry{}; entry->key = key; }
        return entry;
    }
    uint32_t Capacity() const { return mask_ + 1; }
};

// --- Models: the engine chooses one of up to four levels per frame. ---
struct ModelEntry {
    uint32_t key = 0, frame = 0, start = 0;
    const void* model = nullptr;
    int8_t shown = 0, old = -1;
};
struct ModelChoice { int shown, old; uint32_t part; };   // old < 0: only `shown`
constexpr int Gone = 7;                                  // beyond the end of the range: a version without a picture
struct ModelDraw { int first, second; uint32_t lo, hi; };  // levels of the two passes or -1; the second has hi..64
inline ModelDraw Draw(const ModelChoice& c) {
    if (c.old < 0) return {c.shown == Gone ? -1 : c.shown, -1, 0, Levels};
    if (c.shown == Gone) return {c.old, -1, c.part, Levels};
    return {c.shown, c.old == Gone ? -1 : c.old, 0, c.part};
}

struct Budget { uint32_t limit = 512, used = 0, waiting = 0; void Reset() { used = waiting = 0; } };

inline ModelChoice Choose(ModelEntry& entry, bool fresh, const void* model, int wanted, const Clock& clock,
                          uint32_t duration, Budget& budget, bool tiny = false) {
    if (fresh || !clock.Previous(entry.frame) || entry.model != model) {
        entry.model = model; entry.shown = static_cast<int8_t>(wanted); entry.old = -1;
    } else if (entry.old >= 0 && Progress(clock.now, entry.start, duration) >= Levels) entry.old = -1;
    entry.frame = clock.frame;
    if (entry.old >= 0) {
        if (wanted == entry.old && clock.begin) {
            entry.start = Reversed(clock.now, entry.start, duration);
            entry.old = entry.shown; entry.shown = static_cast<int8_t>(wanted);
        }
        ++budget.used;
    } else if (wanted != entry.shown && clock.begin) {
        if (tiny) entry.shown = static_cast<int8_t>(wanted); // a few pixels: nobody sees which version it is
        else if (budget.used < budget.limit) {
            ++budget.used;
            entry.old = entry.shown; entry.shown = static_cast<int8_t>(wanted); entry.start = clock.now;
        } else ++budget.waiting;                         // keeps the old version until there is room
    }
    if (entry.old < 0) return {entry.shown, -1, Levels};
    const uint32_t part = Progress(clock.now, entry.start, duration);
    return part >= Levels ? ModelChoice{entry.shown, -1, Levels} : ModelChoice{entry.shown, entry.old, part};
}

// --- Trees: the engine writes one to four draw items per tree; their set is the version. ---
struct Item { uint32_t key, bits; const void* mesh; const void* owner; };   // the engine's layout
static_assert(sizeof(void*) != 4 || sizeof(Item) == 16);
constexpr uint32_t MaximumParts = 6;
constexpr uint32_t Kind(const Item& item) { return item.key >> 24; }
constexpr uint32_t Passes(const Item& item) { return item.bits >> 24; }
constexpr bool Mesh(uint32_t kind) { return kind >= 4 && kind <= 6; }      // has a mesh and a real part byte
// The engine writes the items for the picture and for the shadow maps apart, with their own level.
constexpr bool Shadow(const Item& item) { return !(Passes(item) & (Mesh(Kind(item)) ? 0xe1u : 0xc1u)); }

struct Part { uint32_t key, bits; const void* mesh; };                     // bits: part byte and alpha border
struct TreeEntry {
    uint32_t key = 0, frame = 0, start = 0, version = 0;
    const void* resource = nullptr;
    uint8_t count = 0, old_count = 0;
    Part shown[MaximumParts]{}, old[MaximumParts]{};
};
inline uint32_t Version(const Part* parts, uint32_t count) {
    uint32_t hash = 2166136261u + count;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t values[] = {parts[i].key, parts[i].bits & 0xff,
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(parts[i].mesh))};
        for (const auto value : values) { hash = (hash ^ value) * 16777619u; hash ^= hash >> 13; }
    }
    return hash;
}
// Takes the parts the engine wants. Afterwards `shown` and, with old_count, `old` are what is drawn.
// Returns the part of `shown`; 64 = alone.
inline uint32_t Choose(TreeEntry& entry, bool fresh, const void* resource, const Part* wanted, uint32_t count,
                       const Clock& clock, uint32_t duration, Budget& budget) {
    const uint32_t version = Version(wanted, count);
    auto take = [&] {
        entry.version = version; entry.count = static_cast<uint8_t>(count);
        memcpy(entry.shown, wanted, count * sizeof(Part));
    };
    if (fresh || !clock.Previous(entry.frame) || entry.resource != resource) {
        entry.resource = resource; entry.old_count = 0; take();
        entry.frame = clock.frame;
        return Levels;
    }
    entry.frame = clock.frame;
    if (entry.old_count && Progress(clock.now, entry.start, duration) >= Levels) entry.old_count = 0;
    if (version == entry.version) {
        if (!entry.old_count) {                          // nothing changed: only the alpha border may move
            if (entry.shown[0].bits != wanted[0].bits) take();
            return Levels;
        }
        take();
    } else if (entry.old_count) {
        if (clock.begin && version == Version(entry.old, entry.old_count)) {
            entry.start = Reversed(clock.now, entry.start, duration);
            memcpy(entry.old, entry.shown, sizeof(entry.old)); entry.old_count = entry.count; take();
        }                                                // a third version waits for the end of this change
    } else if (!clock.begin) return Levels;
    else if (budget.used < budget.limit) {
        memcpy(entry.old, entry.shown, sizeof(entry.old)); entry.old_count = entry.count; take();
        entry.start = clock.now;
    } else { ++budget.waiting; return Levels; }
    ++budget.used;
    const uint32_t part = Progress(clock.now, entry.start, duration);
    if (part >= Levels) entry.old_count = 0;
    return part;
}

// Tree items carry their range in the part byte, which is free for SpeedTree items and only a sort key for
// meshes: 0x80 | part for the new version, 0xC0 | part for the old one (part 1..63).
constexpr uint32_t TreeCode(uint32_t part, bool old) { return (old ? 0xC0u : 0x80u) | part; }
constexpr uint32_t TreeRange(uint32_t code) {
    const uint32_t part = code & 63;
    return !(code & 0x80) || !part ? Whole : code & 0x40 ? Range(part, Levels) : Range(0, part);
}

// Sort keys for tagged meshes. The engine draws neighbours with equal keys in one batch, so a key belongs to
// one mesh with one range. `most` keeps a batch below the engine's hardware instancing where that has its
// own call.
class Keys {
    struct Entry { const void* mesh; uint32_t range, frame, id, count; };
    Entry entries_[2048]{};
    uint32_t next_ = 0;
public:
    void Reset() { next_ = 0; }
    uint32_t Get(const void* mesh, uint32_t range, uint32_t frame, uint32_t most) {
        uint32_t hash = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mesh)) ^ range * 0x9E3779B1u) * 0x9E3779B1u;
        for (uint32_t i = 0; i < 16; ++i) {
            auto& entry = entries_[((hash >> 9) + i) & 2047];
            if (entry.frame != frame) { entry = {mesh, range, frame, ++next_ & 0xffffff, 1}; return entry.id; }
            if (entry.mesh != mesh || entry.range != range) continue;
            if (++entry.count > most) { entry.id = ++next_ & 0xffffff; entry.count = 1; }
            return entry.id;
        }
        return ++next_ & 0xffffff;
    }
};

// The same for lists whose items have no bits to spare: the range stands beside the list, under the number that is the
// item's key. An item counts as marked only with its own mesh, so no key of the engine can be taken for one of these.
class Marks {
    static constexpr uint32_t Tag = 0xD1000000u;
    struct Mark { const void* mesh; uint32_t range; };
    std::unique_ptr<Keys> keys_{new Keys};
    std::unique_ptr<Mark[]> marks_{new Mark[Size]()};
    uint32_t frame_ = 1, last_ = 0;
public:
    static constexpr uint32_t Size = 1u << 13;
    void Reset() { ++frame_; keys_->Reset(); for (uint32_t i = 0; i < last_; ++i) marks_[i] = {}; last_ = 0; }
    // False: no number left, the item stays whole.
    bool Set(Item& item, uint32_t lo, uint32_t hi) {
        const uint32_t range = Range(lo, hi);
        if (range == Whole) return true;
        const uint32_t id = keys_->Get(item.mesh, range, frame_, 0xffffffffu);
        if (id >= Size) return false;
        marks_[id] = {item.mesh, range};
        if (id >= last_) last_ = id + 1;
        item.key = Tag | id;
        return true;
    }
    uint32_t Get(const Item& item) const {
        const uint32_t id = item.key ^ Tag;
        return id < last_ && marks_[id].mesh == item.mesh ? marks_[id].range : Whole;
    }
};

// What the engine knows about the tree of an item: its model and how much of it is left at the end of the range.
// Its shadow is whole or gone and changes in time: a share would split it from its batch.
struct TreeFacts { const void* resource; uint32_t end; bool shadow = true; };
constexpr Part Nothing{};                                                  // the version of a shadow that is gone
// Works on the engine's unsorted list of a frame. `facts(owner)` is asked once per tree.
class Trees {
    Table<TreeEntry> table_{1u << 14};
    Keys keys_;
    static void Write(Item& item, const Part& part, const Item& like, uint32_t code) {
        item.key = part.key; item.mesh = part.mesh; item.owner = like.owner;
        item.bits = (part.bits & 0xffffu) | (like.bits & 0xff000000u);
        if (code) item.bits = (item.bits & ~0xffu) | code;
    }
public:
    Clock clock;
    Budget budget;
    // Returns the new number of items. `room` counts all places including the ones in use.
    template<class Facts> uint32_t Frame(Item* items, uint32_t count, uint32_t room, uint32_t duration, Facts facts) {
        budget.Reset(); keys_.Reset();
        uint32_t end = count;
        const void* known = nullptr;
        TreeFacts tree{nullptr, Levels};
        for (uint32_t i = 0; i < count;) {
            const uint32_t kind = Kind(items[i]);
            const void* owner = items[i].owner;
            const bool card = kind == 7 && Passes(items[i]) != 0x40;
            if (!owner || !card && (kind < 1 || kind > 6 || Passes(items[i]) == 0x40)) { items[i].bits &= ~0xffu; ++i; continue; }
            if (owner != known) { known = owner; tree = facts(owner); }
            if (card) {
                items[i].bits &= ~0xffu;
                if (!tree.end) items[i].bits &= 0x00ffffffu;
                else if (tree.end < Levels) items[i].bits |= TreeCode(tree.end, false);
                ++i; continue;
            }
            const bool shadow = Shadow(items[i]);
            Part wanted[MaximumParts]; uint32_t at[MaximumParts], parts = 0;
            bool fits = true;
            uint32_t j = i;
            for (; j < count && items[j].owner == owner; ++j) {
                const uint32_t k = Kind(items[j]);
                if (k < 1 || k > 6) break;
                if (Shadow(items[j]) != shadow) break;
                if (!Mesh(k)) items[j].bits &= ~0xffu;    // the engine leaves this byte as it was
                if (parts == MaximumParts) { fits = false; continue; }
                at[parts] = j;
                wanted[parts++] = {items[j].key, items[j].bits & 0xffffu, Mesh(k) ? items[j].mesh : nullptr};
            }
            const Item like = items[i];
            i = j;
            if (!fits) continue;
            const uint32_t left = shadow ? Levels : tree.end;
            if (left < Levels) {                             // going: one version, less and less of it
                for (uint32_t p = 0; p < parts; ++p) {
                    if (!left) { items[at[p]].bits &= 0x00ffffffu; continue; }
                    const uint32_t code = TreeCode(left, false);
                    Part value = wanted[p];
                    if (Mesh(value.key >> 24)) value.key = (value.key & 0xff000000u) | keys_.Get(value.mesh, code, clock.frame, 0xffffffffu);
                    else value.mesh = items[at[p]].mesh;
                    Write(items[at[p]], value, like, code);
                }
                continue;
            }
            bool fresh = false;
            auto* entry = table_.Get(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(owner)) | (shadow ? 1u : 0u), clock.frame, fresh);
            if (!entry) continue;
            const bool gone = shadow && !tree.shadow;
            const uint32_t part = Choose(*entry, fresh, tree.resource, gone ? &Nothing : wanted, gone ? 1 : parts, clock, duration, budget);
            if (part >= Levels && !gone && entry->version == Version(wanted, parts)) continue;
            // Not what the engine wrote: put the shown and the old version in its place.
            uint32_t place = 0;
            auto put = [&](const Part& source, bool old) {
                if (!source.key) return;                     // nothing
                uint32_t target;
                if (place < parts) target = at[place++];
                else if (end + 2 < room) target = end++;
                else return;
                Part value = source;
                const uint32_t code = part >= Levels ? 0 : TreeCode(part, old);
                if (code && Mesh(source.key >> 24))
                    value.key = (source.key & 0xff000000u) | keys_.Get(source.mesh, code, clock.frame, 0xffffffffu);
                Write(items[target], value, like, code);
            };
            for (uint32_t p = 0; p < entry->count; ++p) put(entry->shown[p], false);
            for (uint32_t p = 0; p < entry->old_count; ++p) put(entry->old[p], true);
            for (; place < parts; ++place) items[at[place]].bits &= 0x00ffffffu;   // in no pass
        }
        return end;
    }
};
}

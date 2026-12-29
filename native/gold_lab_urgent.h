#pragma once
// Gold bot lab only: among waiting goods, the one a workyard stands still for travels first.
//
// NEO orders by the age of the request. A good for a yard that already has complete jobs in reserve then
// goes before a younger one that another yard needs to work at all. Here every job of a workyard gets a
// place in its yard's supply: what the yard works on and its complete jobs come first, then the jobs
// whose last goods are on the way, in the order in which they can become complete.
//   place 0  the yard has nothing to do until this job is complete      -> first
//   place 1  it is the next job after the present one                   -> normal
//   place 2+ or a job that still lacks a source for a good               -> later
// Goods for building sites, trade and army are normal. A request older than 3000 turns is never "later".
// Individual priorities of the player decide before this. Same answer on every computer: integers only,
// read once per turn from the job table. Reads only.
namespace GoldLabUrgent {
struct Job { uintptr_t job; uint32_t yard, order, outstanding; bool coming; uint8_t rank, place; };
struct Yard { uint32_t id, supply; };
constexpr uint32_t OldAge = 3000;
inline std::vector<Job> jobs;    // open jobs with goods on the way or missing, by address after Refresh
inline std::vector<Yard> yards;
inline uint32_t read = UINT32_MAX, reported = 0;
inline uint64_t decided = 0, asked[3] = {};
inline uintptr_t registry = 0;
inline uint32_t productionTable = 0, requestTable = 0;

inline uint32_t At32(uintptr_t address) { return *reinterpret_cast<const uint32_t*>(address); }

inline void Refresh(uintptr_t tasks, uint32_t turn) {
    if (read == turn && registry == tasks) return;
    read = turn;
    registry = tasks;
    jobs.clear();
    yards.clear();
    const uintptr_t first = At32(tasks), last = At32(tasks + 4);
    if (last < first || last - first > 65536u * 8) return;
    for (uintptr_t at = first; at < last; at += 8) {
        const uintptr_t job = At32(at + 4);
        if (!At32(at) || !job || At32(job) != productionTable || At32(job + 0x4c) != 0xd) continue;
        const uintptr_t begin = At32(job + 0x40), end = At32(job + 0x44);
        if (end <= begin || end - begin > 256) continue;  // makes its good from nothing
        const uint32_t state = At32(job + 4), yard = At32(job + 0x50);
        bool started = state == 1 || state == 4 || (At32(job + 0x58) & 255u), complete = true, coming = true;
        uint32_t outstanding = 0;
        for (uintptr_t slot = begin; slot < end; slot += 4) {
            const uintptr_t request = At32(slot);
            if (!request || At32(request) != requestTable) continue;
            const uint32_t is = At32(request + 4);
            const bool fetched = *reinterpret_cast<const uint8_t*>(request + 0x89) != 0;
            if (fetched) { started = true; continue; }
            if (is == 1 || is == 6) continue;
            complete = false;
            ++outstanding;
            if (is != 3 && is != 5) coming = false;
        }
        auto place = std::lower_bound(yards.begin(), yards.end(), yard, [](const Yard& y, uint32_t id) { return y.id < id; });
        if (place == yards.end() || place->id != yard) place = yards.insert(place, Yard{yard, 0});
        if (complete || started) ++place->supply;
        else jobs.push_back(Job{job, yard, At32(job + 0x14), outstanding, coming, 2, 2});
    }
    // The jobs of one yard in the order in which they can become complete. The place in the job table
    // decides a tie (stable), never an address.
    std::stable_sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) {
        if (a.yard != b.yard) return a.yard < b.yard;
        if (a.coming != b.coming) return a.coming;
        if (a.outstanding != b.outstanding) return a.outstanding < b.outstanding;
        return static_cast<int32_t>(a.order) < static_cast<int32_t>(b.order);
    });
    uint32_t yard = 0, place = 0, all = 0;
    bool open = false;
    for (Job& job : jobs) {
        if (!open || job.yard != yard) {
            yard = job.yard;
            open = true;
            place = std::lower_bound(yards.begin(), yards.end(), yard, [](const Yard& y, uint32_t id) { return y.id < id; })->supply;
            all = place;
        }
        job.place = static_cast<uint8_t>(all < 2 ? all : 2);
        ++all;
        job.rank = job.coming ? static_cast<uint8_t>(place < 2 ? place : 2) : 2;
        if (job.coming) ++place;
    }
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.job < b.job; });  // only for the search
}

// Jobs its yard still has before this one (0 to 2), whether or not the goods of this one can be had.
// 0 for everything that is not an open job of a workyard.
inline uint32_t Place(uintptr_t request) {
    const uintptr_t job = At32(request + 0x38);
    const auto found = std::lower_bound(jobs.begin(), jobs.end(), job, [](const Job& a, uintptr_t b) { return a.job < b; });
    return job && found != jobs.end() && found->job == job ? found->place : 0;
}

// 0 first, 1 normal, 2 later
inline uint32_t Rank(uintptr_t request, uint32_t birth, uint32_t turn) {
    const uintptr_t job = At32(request + 0x38);
    uint32_t rank = 1;
    if (job) {
        const auto found = std::lower_bound(jobs.begin(), jobs.end(), job, [](const Job& a, uintptr_t b) { return a.job < b; });
        if (found != jobs.end() && found->job == job) rank = found->rank;
        else if (At32(job) == productionTable && At32(job + 0x4c) == 0xd) rank = 1;
    }
    if (rank == 2 && turn > birth && turn - birth > OldAge) rank = 1;
    ++asked[rank];
    return rank;
}
}  // namespace GoldLabUrgent

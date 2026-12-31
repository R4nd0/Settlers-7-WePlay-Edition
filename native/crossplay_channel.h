#pragma once
#include "crossplay_seats.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Experimental loopback transport only. Connected means an authenticated
// channel, never a native participant, lobby, Ready result or running match.
namespace Crossplay {
using Id = std::array<unsigned char,16>;
using Digest = std::array<unsigned char,32>;
enum class Edition : unsigned char { Gold=1, UbisoftHistory=2, SteamHistory=3 };
enum class State { New, Connecting, Authenticating, Connected, Draining, Closed };
struct Config {
    uint16_t port = 0;
    unsigned char slot = 0;
    Edition edition{}, expected_peer{};
    Id session{}, native_identity{};
    Digest key{}, executable{}, content{};
};
struct Peer {
    Edition edition{};
    Id local_id{}, remote_id{}, native_identity{};
    // Session-scoped WePlay projections, never a cast or vendor identity.
    Id peer_in_local_namespace{}, local_in_peer_namespace{};
};
struct RoomConfig {
    uint16_t port = 0;
    Edition edition{};
    unsigned char slot = 0, host_slot = 0, member_count = 0;
    uint32_t generation = 0;
    Id session{}, native_identity{};
    Digest key{}, executable{}, content{};
};
struct RoomMember {
    Edition edition{};
    unsigned char logical_slot = 0;
    Id id{}, native_identity{}, in_local_namespace{};
};
// A seat nobody holds is an entry without an edition: a guest left the open room (docs/OPEN-ROOMS-PLAN.md).
struct RoomSnapshot {
    unsigned char host_slot = 0, member_count = 0, local_slot = 0;
    uint32_t generation = 0;
    Id session{};
    Digest content{};
    // The first member_count entries are indexed by transport slot minus one.
    static constexpr size_t MaximumMembers = CrossplaySeats::Maximum;
    std::array<RoomMember,MaximumMembers> members{};
    // Counts the accepted rosters: a larger value with the same session is a changed roster.
    uint32_t rosters = 0;
    // The open room's number of this roster, the same for every member. 0: a closed room, its one roster is final.
    unsigned char serial = 0;
    bool Has(unsigned slot) const {
        return slot && slot<=member_count && slot<=MaximumMembers && members[slot-1].edition!=Edition{};
    }
    // The members as 1u<<(slot-1), and how many they are.
    unsigned Mask() const {
        unsigned mask=0;
        for(unsigned slot=1;slot<=MaximumMembers;++slot)if(Has(slot))mask|=1u<<(slot-1);
        return mask;
    }
    unsigned Present() const {
        unsigned count=0;
        for(unsigned slot=1;slot<=MaximumMembers;++slot)count+=Has(slot)?1u:0u;
        return count;
    }
};
// What a game may tell the open room's broker. Remove (host): this guest is out. Repair: everybody synchronizes the
// lobby from the start again (the broker answers with a new roster). Started (host): the world begins.
enum class RoomControl : unsigned char { Remove=4, Repair=5, Started=6 };
// Without bytes: this member left the running match and the room goes on (broker frame 7). It comes after everything
// the member said.
struct RoomEvent {
    unsigned char source_slot = 0;
    std::vector<unsigned char> bytes;
};
class Channel {
public:
    static constexpr size_t MaximumPayload = 65536;
    static constexpr size_t MaximumBuffered = 8*1024*1024;
    Channel();
    ~Channel();
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    bool Start(const Config& config);
    bool Poll();
    bool Send(const std::vector<unsigned char>& bytes);
    bool Receive(std::vector<unsigned char>& bytes);
    // Explicit WPX2 path for the group relay. A connected room only
    // establishes transport membership; the game must separately admit peers.
    bool StartRoom(const RoomConfig& config);
    const RoomSnapshot* GetRoom() const;
    bool SendRoom(const std::vector<unsigned char>& bytes, unsigned char target_slot);
    bool BroadcastRoom(const std::vector<unsigned char>& bytes);
    bool ReceiveRoom(RoomEvent& event);
    // False in a closed room. The broker ignores it when another roster is already on its way.
    bool ControlRoom(RoomControl control, unsigned char value = 1);
    bool HasPendingWrites() const;
    // Writes what is queued now instead of with the next Poll. The game may be busy for many seconds before that.
    void Flush();
    void Close();
    State GetState() const;
    // Owner-thread view, valid only until the next Poll/Close. Copy bindings
    // before passing them to a separately guarded native session projection.
    const Peer* GetPeer() const;
private:
    bool SendTo(const std::vector<unsigned char>& bytes, unsigned char target);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}

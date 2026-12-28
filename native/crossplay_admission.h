#pragma once
#include "crossplay_participant.h"
#include "crossplay_group_roster.h"
#include "crossplay_session_config.h"
#include <functional>

namespace CrossplayNative {
enum class AdmissionState { New, AwaitingPeer, Applying, AwaitingCommit, RosterBound, Failed };
// One two-player roster interval. RosterBound describes matching native member
// lists and roles; the preparation frame and visible lobby can still differ.
// It never establishes readiness, content admission or gameplay transport.
class LobbyAdmission {
public:
    LobbyAdmission();
    ~LobbyAdmission();
    LobbyAdmission(const LobbyAdmission&) = delete;
    LobbyAdmission& operator=(const LobbyAdmission&) = delete;
    // Both launches first create their own native lobby. A shared host/guest
    // role then assigns slots through the authenticated common backend.
    // Call on the native owner thread with an original local Confirmed castle.
    bool Begin(Crossplay::Channel& channel, Crossplay::Edition edition,
               bool common_host, const void* own_castle, uint32_t extra);
    bool Poll();
    AdmissionState GetState() const;
    uint32_t OwnConnection() const;
    uint32_t PeerSourceConnection() const;
    uint32_t PeerLocalConnection() const;
    // Copy the already authenticated peer setup only while the actual native
    // roster remains bound. Does not construct/enqueue events or grant Ready.
    bool CapturePeerSetup(Participant& peer, CrossplayCastleSetup::Value& castle, uint32_t& extra);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

struct RoomRoute {
    uint32_t source_cid=UINT32_MAX, receiver_cid=UINT32_MAX, player_slot=0;
    bool host=false, local=false;
    Crossplay::Edition receiver{};
    Crossplay::Peer peer;
};

// The host's choice for one newcomer: a map position that is free in its original lobby now and not in `taken`
// (1u<<position), or 0 while there is none. `name`: the player's name, for the seat it had in a loaded save.
using RoomSeatChooser=std::function<unsigned char(uint32_t taken,const std::string& name)>;
// A lobby that already shows the room (its members were bound before) opens the position the host chose. True once the
// position is open there; asked again until then.
using RoomSeatPreparer=std::function<bool(unsigned char position,uint32_t host_connection)>;

// Owns one group admission interval on the native game thread. The caller
// starts an original local lobby with the agreed map before Begin. The host's
// map determines which native slots the members may occupy.
class RoomLobbyAdmission {
public:
    RoomLobbyAdmission();
    ~RoomLobbyAdmission();
    RoomLobbyAdmission(const RoomLobbyAdmission&)=delete;
    RoomLobbyAdmission& operator=(const RoomLobbyAdmission&)=delete;
    bool Begin(Crossplay::Channel& channel,unsigned char local_transport_slot,
        const std::array<unsigned char,CrossplayGroupRoster::Members>& map_slots,
        const void* own_castle,uint32_t extra,RoomSeatChooser seats={},RoomSeatPreparer prepare={});
    bool Poll();
    bool Poll(uint64_t now);
    // An open room goes on without a member that breaks the protocol or does not answer: the host removes it, a guest
    // stops listening to it (Expelled) and asks everybody to start again when it is the host (Repair). Both return
    // false once the room is given up.
    bool Blame(unsigned char source_slot);
    bool Repair();
    bool Expelled(unsigned char source_slot) const;
    // This guest left the running match: queues the original "removed" event once. The original session then drops its
    // row, agrees with the other games on the last turn and gives the seat to an AI. No route leads to it any more.
    bool Depart(unsigned char source_slot);
    bool Departed(unsigned char source_slot) const;
    // The member that left had this map position.
    bool DepartedPosition(uint32_t player_slot) const;
    // Map position the host gave this member, or 0 before the host's Hello.
    unsigned char MapSlot(unsigned char source_slot) const;
    AdmissionState GetState() const;
    // A route is usable only in the original session whose full roster still
    // matches. A started session is verified separately from lobby phase.
    bool Resolve(unsigned char source_slot,bool started,RoomRoute& route) const;
    bool CaptureConfigurationRoutes(unsigned char capacity,CrossplaySessionConfig::RoomConnections& routes) const;
    bool CaptureMemberSetup(uint32_t map_slot,Participant& player,CrossplayCastleSetup::Value& castle,uint32_t& extra) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}

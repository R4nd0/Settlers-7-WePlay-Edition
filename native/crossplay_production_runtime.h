#pragma once
#include "crossplay_production_context.h"
namespace CrossplayProduction {
enum class Phase { Dormant,LobbyCaptured,Connecting,Admitting,RosterBound,Closed,Failed };
// The ordinary entry point retains its mixed-mode gate until world/event/NEO
// integration and final package qualification are complete.
bool PrepareRuntime();
#ifdef S7_CROSSPLAY_ROOM_LOBBY
// Late binding (docs/OPEN-ROOMS-PLAN.md, step A). Takes the launcher's room
// handoff file, binds this running solo/LAN process to the room and starts the
// room runtime exactly as the startup path would have. Returns false without
// side effects on the room when anything is missing or invalid; the process
// stays a normal solo/LAN game. The hooks let the edition's bootstrap release
// and restore the NEO hooks of the LAN/solo mode: a room carries its own NEO hooks, so NEO works in both.
bool LateBindRoom();
inline bool (*late_bind_release_lan)()=nullptr;
inline bool (*late_bind_restore_lan)()=nullptr;
// RoomSavedCapturing, set by the runtime itself: null in the test programs that carry the bootstrap without it.
inline bool (*room_saved_capturing)()=nullptr;
// Gold only (no LAN NEO hooks there): its room patches and account login exist
// only in a room launch, so a late bind installs them (after the handoff is
// bound, before the runtime starts), removes them again if the runtime does not
// start, and finally starts the account login against the room's local service.
inline bool (*late_bind_install)()=nullptr;
inline bool (*late_bind_uninstall)()=nullptr;
inline bool (*late_bind_activate)()=nullptr;
// Leaving a late-bound room (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3): the process returns to the state of
// its plain start, so "bind-room" works again, as host or as guest. Owner thread only. Refused, with nothing
// changed, when the process is not late-bound, while the original game is in a lobby or a started session, or when
// a hook is not exactly the one the room installed. After the first release a failure stops the process.
bool LateUnbindRoom();
// The late-bound room is over (its runtime failed or closed): the menu script uses this, not a script flag, to tell
// a player who came back from the lobby or a match from one who was just bound and still has to open the browser.
bool RoomDeparted();
// The edition's bootstrap answers whether its own part can be undone now (read-only; pending lists the sites that
// still carry the room's NEO hooks) and then undoes it: History puts the LAN/solo NEO patches back, Gold keeps its
// late-bind installation and the account login for the next room.
inline bool (*late_unbind_ready)(const uintptr_t* pending,size_t count)=nullptr;
inline bool (*late_unbind_edition)()=nullptr;
#ifdef S7_LATE_UNBIND_TESTING
// Fixture only: the room runtime starts without the original game behind it (no native binding, no room channel),
// and the fixture says whether the original game is inside a session.
inline bool test_detached_runtime=false,test_session_present=false;
#endif
#endif
void PumpRuntime();
// Which end of the room the lobby tells the player, as text in the game (no Windows dialog): "" while nothing ended,
// "late" (late-bound: leave the lobby, then join again or open a new lobby), "room" (ended after the roster, before
// the world), "lobby" (the connection ended while the lobby was set up). Read-only.
std::string RoomEndNotice();
bool CloseRuntime();
Phase RuntimePhase();
bool RoomConfigurationApplied();
bool RoomGuestReadyActionAvailable();
bool RoomAllHumansReadyObserved();
bool RoomSynchronizeTeams();
bool RoomTeamsConfirmed();
bool RoomSetupConfirmed();
std::string RoomWorldState();
bool RoomHistorySaveRoster(bool confirm,std::string& output);
bool RoomGoldAIChoice(std::string& output);
bool RoomAIConfigured();
std::string RoomSavedState();
// The host's original sender is handing the selected save to this room (offline_bootstrap: no pacing by menu frames).
bool RoomSavedCapturing();
std::string RoomSavedSeats();
std::string RoomSavedRoster();
std::string RoomSavedProgressText();
std::string RoomNoticeText();
bool RoomSeatFree(unsigned slot,bool edit);
std::string RoomStartCaptureState();
std::string BootstrapMap();
bool BootstrapChoices(uint32_t& flags,std::string& map_template);
// Actual owned History values after exact configuration application. This is
// read-only metadata, not complete setup/root agreement or start permission.
bool AppliedGuestChoices(uint32_t& flags,std::string& map_template);
// Original guest-page presentation only. Full root/content/Ready/start
// agreements remain separate and cannot be constructed from this predicate.
bool GuestPresentationBound();
// Opt-in automation only: survives Lua page recreation. It does not activate
// a widget, enqueue a command or substitute an original readiness result.
bool GuestReadyActionAvailable();
// Read-only routing for the original SessionStarted UI callback. Requires an
// actual queued original start and its owned started session; never starts it.
bool StartUsesSavedWorld(bool& saved);
// Ownership of an actually started original Gold session on the admitted
// mixed channel. Read-only ownership may survive channel failure while that
// exact original world tears down; event and NEO authority do not. This does
// not compute or acknowledge native Ready.
bool GoldWorldOwnsStartedSession(uintptr_t session);
void ReportGoldTurnRefused(); // CrossplayDiag::gold_turn as a line of native-status.txt
#ifdef S7_CROSSPLAY_ROOM_WORLD
unsigned GoldWorldHumanSeats(uintptr_t session);
// Seats of members that left the running match; the game gives each to an AI (docs/gold/MIXED-ROOMS.md).
unsigned GoldWorldDepartedSeats(uintptr_t session);
bool GoldRoomSessionEnded(uintptr_t session);
#endif
// Exact AI rows admitted by the original chooser and common complete root.
// This predicate does not replace the original Ready result.
bool GoldWorldAIPlayer(uintptr_t session,uintptr_t rows,unsigned row);
unsigned GoldWorldExpectedAIPlayers(uintptr_t session);
// Explicit mixed NEO control namespace. Success returns a string; mutable
// stage commands return "1" only after the owned host selection is accepted.
// Fresh lobby selection never grants full root/start or saved-source authority.
bool NeoCommand(const std::string& command,std::string& output);
}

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
// Gold only (no LAN NEO hooks there): its room patches and account login exist
// only in a room launch, so a late bind installs them (after the handoff is
// bound, before the runtime starts), removes them again if the runtime does not
// start, and finally starts the account login against the room's local service.
inline bool (*late_bind_install)()=nullptr;
inline bool (*late_bind_uninstall)()=nullptr;
inline bool (*late_bind_activate)()=nullptr;
#endif
void PumpRuntime();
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
#ifdef S7_CROSSPLAY_ROOM_WORLD
unsigned GoldWorldHumanSeats(uintptr_t session);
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

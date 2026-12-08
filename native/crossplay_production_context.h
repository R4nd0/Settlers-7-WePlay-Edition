#pragma once
#include "crossplay_production_launch.h"
namespace CrossplayProduction {
// Called once from the existing verified suspended-entry initializer, after
// portable-profile preparation. A launch context is immutable and owner-bound.
bool PrepareLaunch(Crossplay::Edition edition,const Crossplay::Digest& verified_executable,
                   const std::wstring& actual_profile);
const Launch* CurrentLaunch();
#ifdef S7_CROSSPLAY_ROOM_LOBBY
// Late binding (docs/OPEN-ROOMS-PLAN.md, step A): a process that started
// without a room (solo or LAN) may take its room handoff later, on the owner
// thread, once. The handoff is text with the same fields as the environment
// handoff. A bound launch cannot be rebound; UnbindRoom restores the launch
// that was current before the bind (used when the runtime failed to start).
bool BindRoomFromText(const std::string& text);
// Reads and deletes <profile>\weplay-room-handoff.v2, then binds it.
bool BindRoomFromFile();
void UnbindRoom();
bool RoomIsLateBound();
#endif
}

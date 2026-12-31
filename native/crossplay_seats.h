#pragma once
#include <stdint.h>

// The one limit of a room: the game plays with at most eight players. Its session message always has eight places and
// its table of players has 25 rows, whatever the map. How many seats a room really has is the player count of its map.
namespace CrossplaySeats {
constexpr unsigned Maximum=8;
constexpr bool MapPlayers(unsigned count){return count>=2 && count<=Maximum;}
// A computer player can take any seat but the host's, which is always the first one.
constexpr bool Computer(uint32_t slot){return slot>=2 && slot<=Maximum;}
}

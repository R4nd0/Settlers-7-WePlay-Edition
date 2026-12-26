#include "pch.h"
#include "on12_draw_switches.h"

// Takes the switches over and returns those in force; any unknown bit only asks.
extern "C" DWORD WINAPI WePlayOn12Draws(DWORD flags) {
    if (!(flags & ~On12Draws::All)) On12Draws::Active.store(flags, std::memory_order_relaxed);
    return On12Draws::Active.load(std::memory_order_relaxed);
}

#ifndef S7_ON12_DRAW_SWITCHES_H // the build sees two copies of this file
#define S7_ON12_DRAW_SWITCHES_H
#include <atomic>
#include <cstdint>
// Switches of the runtime's cheaper draws (tools/graphics_lab/on12_draw_patch.py,
// docs/ON12-DRAW-CPU.md). Read on the runtime's thread, set by the scene host at
// any time: every place that asks keeps its bookkeeping valid either way.
namespace On12Draws {
enum : std::uint32_t { Settled = 1, Constants = 2, All = 3, Count = 2 };
inline std::atomic<std::uint32_t> Active{All};
inline bool On(std::uint32_t what) noexcept { return (Active.load(std::memory_order_relaxed) & what) != 0; }
}
#endif

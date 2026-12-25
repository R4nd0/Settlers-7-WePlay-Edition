#pragma once
#include <atomic>
#include <cstdint>
// Shared by the translation layer's edited sources and on12_loading_control.cpp.
namespace On12Loading {
inline std::atomic<bool> KeepUploads{true}, SkipFreshReads{true};
inline std::atomic<std::uint32_t> FreshLockCount{0};
// Idle upload memory kept for the next burst, by size class of 64 KiB: 20 MiB
// in single blocks, 1 MiB for each class up to 1 MiB, nothing above.
constexpr std::size_t KeptUploads(std::size_t level) noexcept { return level == 0 ? 320 : level < 16 ? 16 / (level + 1) : 0; }
}

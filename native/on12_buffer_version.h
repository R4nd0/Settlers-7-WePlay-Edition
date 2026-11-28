#pragma once
#include <atomic>
#include <cstdint>
#include <limits>

namespace On12NativeMailbox {
// Versions describe an entire buffer. Any write invalidates all draw ranges;
// mapped, shared or externally exposed data cannot establish stable geometry.
class BufferVersion {
public:
    void Changed()noexcept {
        if(version_.fetch_add(1,std::memory_order_acq_rel)==(std::numeric_limits<std::uint64_t>::max)())poisoned_.store(true,std::memory_order_release);
    }
    void BeginMap()noexcept {mapped_.fetch_add(1,std::memory_order_acq_rel);Changed();}
    void EndMap()noexcept {
        Changed();if(mapped_.fetch_sub(1,std::memory_order_acq_rel)==0)poisoned_.store(true,std::memory_order_release);
    }
    void External()noexcept {poisoned_.store(true,std::memory_order_release);Changed();}
    std::uint64_t Read()const noexcept {
        const auto first=version_.load(std::memory_order_acquire);
        if(mapped_.load(std::memory_order_acquire)||poisoned_.load(std::memory_order_acquire))return 0;
        const auto second=version_.load(std::memory_order_acquire);
        return first==second?second:0;
    }
private:
    std::atomic<std::uint64_t> version_{1};std::atomic<std::uint32_t> mapped_{0};std::atomic<bool> poisoned_{false};
};
}

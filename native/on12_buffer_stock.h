#pragma once
// Ready GPU memory for small static buffers of the D3D9On12 runtime.
//
// The game creates 100 to 480 small vertex/index buffers in the frame of a
// view change. A committed resource costs 0.15 to 0.2 ms of kernel work each,
// on the game's thread, and the same again when it is released. Here a small
// buffer is placed into a heap that already exists; heaps are created and
// used places are cleared by a worker thread on its own copy queue.
//
// A place is handed out only when it is zero like fresh committed memory; no
// clean place means the caller creates a committed resource as before. A
// place comes back when its ID3D12Resource object is destroyed (private data
// holds it), so whoever still holds the resource holds the memory.
#include <d3d12.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

namespace On12BufferStock {
constexpr UINT64 Place = 65536, HeapBytes = 16ull * 1024 * 1024;
constexpr unsigned Places = static_cast<unsigned>(HeapBytes / Place), MaxHeaps = 32, Reserve = 384, Batch = 256;
inline constexpr GUID HolderId = { 0x2f0b63a1, 0x9a0d, 0x4d5b, { 0x8e, 0x41, 0x55, 0x0c, 0x7b, 0x2e, 0x90, 0x17 } };

struct Statistics { std::uint32_t heaps, clean, taken, placed, missed, cleared, failed; };
struct Counters { std::atomic<std::uint32_t> heaps{0}, clean{0}, placed{0}, missed{0}, cleared{0}, returned{0}, failed{0}; };
inline Counters Count;
inline std::atomic<bool> Enabled{true};

template<class T> struct Ref {
    T* p = nullptr; Ref() = default; Ref(const Ref&) = delete; Ref& operator=(const Ref&) = delete; ~Ref() { if (p) p->Release(); }
    T* operator->() const { return p; } T** operator&() { return &p; } explicit operator bool() const { return p != nullptr; }
};
struct Heap { Ref<ID3D12Heap> heap; Ref<ID3D12Resource> whole; };

class Stock : public std::enable_shared_from_this<Stock> {
public:
    // Creates nothing on the caller's thread except the worker itself.
    static std::shared_ptr<Stock> Create(ID3D12Device* device) noexcept try {
        auto stock = std::shared_ptr<Stock>(new Stock);
        device->AddRef(); stock->device_.p = device;
        stock->wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); if (!stock->wake_) return nullptr;
        // A running thread needs the module's code: keep the module loaded.
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&Count), &module)) return nullptr;
        auto* keep = new std::shared_ptr<Stock>(stock);
        const HANDLE thread = CreateThread(nullptr, 256 * 1024, &Thread, keep, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (!thread) { delete keep; return nullptr; }
        SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(thread);
        return stock;
    } catch (...) { return nullptr; }

    ~Stock() { if (wake_) CloseHandle(wake_); if (done_) CloseHandle(done_); }

    // The device is going away: the worker ends and lets go of the device.
    void Close() noexcept { closed_ = true; SetEvent(wake_); }

    // A zeroed place as a buffer resource, or false: create it as before.
    bool Take(const D3D12_RESOURCE_DESC& description, REFIID id, void** result) noexcept try {
        Holder holder;
        {
            std::lock_guard<std::mutex> hold(lock_);
            if (clean_.empty()) { ++Count.missed; SetEvent(wake_); return false; }
            holder = clean_.back(); clean_.pop_back(); Count.clean = static_cast<std::uint32_t>(clean_.size());
            if (clean_.size() == Reserve / 2) SetEvent(wake_);
        }
        ID3D12Resource* resource = nullptr;
        auto* owner = new (std::nothrow) Owner(shared_from_this(), holder);
        if (!owner) { Return(holder, false); return false; }
        HRESULT hr = device_->CreatePlacedResource(holder.heap->heap.p, holder.place * Place, &description, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
        if (SUCCEEDED(hr)) hr = resource->SetPrivateDataInterface(HolderId, owner);
        if (SUCCEEDED(hr)) hr = resource->QueryInterface(id, result);
        if (resource) resource->Release();
        owner->Release(); // without a resource this gives the place back
        if (FAILED(hr)) { ++Count.failed; return false; }
        ++Count.placed; return true;
    } catch (...) { return false; }

private:
    struct Holder { std::shared_ptr<Heap> heap; unsigned place = 0; };
    class Owner final : public IUnknown {
    public:
        Owner(std::shared_ptr<Stock> stock, Holder holder) noexcept : stock_(std::move(stock)), holder_(std::move(holder)) {}
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id != __uuidof(IUnknown)) { *out = nullptr; return E_NOINTERFACE; } *out = this; AddRef(); return S_OK; }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
        ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --references_; if (!left) { stock_->Return(holder_, true); delete this; } return left; }
    private:
        std::atomic<ULONG> references_{1}; std::shared_ptr<Stock> stock_; Holder holder_;
    };

    Stock() = default;
    void Return(const Holder& holder, bool used) noexcept try {
        std::lock_guard<std::mutex> hold(lock_);
        if (closed_) return;
        (used ? dirty_ : clean_).push_back(holder); if (used) ++Count.returned;
        if (dirty_.size() == Batch) SetEvent(wake_);
    } catch (...) { /* the place is lost, its heap stays valid */ }

    static DWORD WINAPI Thread(void* opaque) {
        std::unique_ptr<std::shared_ptr<Stock>> keep(static_cast<std::shared_ptr<Stock>*>(opaque));
        try { (*keep)->Run(); } catch (...) { ++Count.failed; }
        (*keep)->Finish(); return 0;
    }
    bool Prepare() {
        D3D12_COMMAND_QUEUE_DESC q{}; q.Type = D3D12_COMMAND_LIST_TYPE_COPY;
        D3D12_HEAP_PROPERTIES p{}; p.Type = D3D12_HEAP_TYPE_DEFAULT; const auto d = Buffer(Place);
        done_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return done_ && SUCCEEDED(device_->CreateCommandQueue(&q, IID_PPV_ARGS(&queue_)))
            && SUCCEEDED(device_->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator_)))
            && SUCCEEDED(device_->CreateCommandList(0, q.Type, allocator_.p, nullptr, IID_PPV_ARGS(&list_))) && SUCCEEDED(list_->Close())
            && SUCCEEDED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))
            // Committed memory starts as zero: the source of every clearing.
            && SUCCEEDED(device_->CreateCommittedResource(&p, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&zero_)));
    }
    static D3D12_RESOURCE_DESC Buffer(UINT64 bytes) { D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = bytes; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; return d; }
    bool Grow() {
        auto heap = std::make_shared<Heap>();
        D3D12_HEAP_DESC h{}; h.SizeInBytes = HeapBytes; h.Properties.Type = D3D12_HEAP_TYPE_DEFAULT; h.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT; h.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
        const auto d = Buffer(HeapBytes);
        if (FAILED(device_->CreateHeap(&h, IID_PPV_ARGS(&heap->heap))) || FAILED(device_->CreatePlacedResource(heap->heap.p, 0, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&heap->whole)))) return false;
        std::lock_guard<std::mutex> hold(lock_);
        clean_.reserve(clean_.size() + Places); for (unsigned n = Places; n--;) clean_.push_back(Holder{heap, n});
        Count.clean = static_cast<std::uint32_t>(clean_.size()); ++Count.heaps; ++heaps_; return true;
    }
    bool Clear(std::vector<Holder>& work) {
        if (FAILED(allocator_->Reset()) || FAILED(list_->Reset(allocator_.p, nullptr))) return false;
        for (const auto& w : work) list_->CopyBufferRegion(w.heap->whole.p, w.place * Place, zero_.p, 0, Place);
        if (FAILED(list_->Close())) return false;
        ID3D12CommandList* lists[] = { list_.p }; queue_->ExecuteCommandLists(1, lists);
        if (FAILED(queue_->Signal(fence_.p, ++value_)) || !Wait()) return false;
        std::lock_guard<std::mutex> hold(lock_);
        clean_.insert(clean_.end(), work.begin(), work.end()); Count.clean = static_cast<std::uint32_t>(clean_.size()); Count.cleared += static_cast<std::uint32_t>(work.size());
        return true;
    }
    bool Wait() { return !fence_ || fence_->GetCompletedValue() >= value_ || (SUCCEEDED(fence_->SetEventOnCompletion(value_, done_)) && WaitForSingleObject(done_, INFINITE) == WAIT_OBJECT_0); }
    void Run() {
        if (!Prepare()) { ++Count.failed; return; }
        bool grow = true; std::vector<Holder> work;
        while (!closed_) {
            std::size_t clean = 0; work.clear();
            {
                std::lock_guard<std::mutex> hold(lock_); clean = clean_.size();
                const auto n = dirty_.size() < Batch ? dirty_.size() : Batch;
                work.assign(dirty_.end() - static_cast<std::ptrdiff_t>(n), dirty_.end()); dirty_.resize(dirty_.size() - n);
            }
            if (!work.empty()) { if (!Clear(work)) { ++Count.failed; return; } continue; }
            if (clean < Reserve && grow && heaps_ < MaxHeaps) { grow = Grow(); if (!grow) ++Count.failed; continue; }
            WaitForSingleObject(wake_, 100);
        }
    }
    void Finish() noexcept {
        closed_ = true; Wait(); // nothing below may still be in use
        std::lock_guard<std::mutex> hold(lock_); clean_.clear(); dirty_.clear(); Count.clean = 0;
    }

    Ref<ID3D12Device> device_; Ref<ID3D12CommandQueue> queue_; Ref<ID3D12CommandAllocator> allocator_; Ref<ID3D12GraphicsCommandList> list_; Ref<ID3D12Fence> fence_; Ref<ID3D12Resource> zero_;
    UINT64 value_ = 0; HANDLE wake_ = nullptr, done_ = nullptr; std::atomic<bool> closed_{false}; unsigned heaps_ = 0;
    std::mutex lock_; std::vector<Holder> clean_, dirty_;
};

// One stock per device; the runtime has one device at a time.
struct Registry { std::mutex lock; ID3D12Device* device = nullptr; std::shared_ptr<Stock> stock; bool failed = false; };
inline Registry& Known() { static auto* registry = new Registry; return *registry; } // never destroyed: no join at process exit

// Default memory as the translation layer names it: by type, or spelled out as
// video memory the processor cannot reach (graphics in the processor: not ours).
inline bool Video(const D3D12_HEAP_PROPERTIES& p) noexcept {
    return p.Type == D3D12_HEAP_TYPE_DEFAULT || (p.Type == D3D12_HEAP_TYPE_CUSTOM && p.CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE && p.MemoryPoolPreference == D3D12_MEMORY_POOL_L1);
}
// Only plain small buffers in default memory; everything else keeps its way.
inline bool Create(ID3D12Device* device, const D3D12_HEAP_PROPERTIES& properties, D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC& d, REFIID id, void** result) noexcept try {
    if (!Enabled.load(std::memory_order_relaxed) || d.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || d.Width > Place || !d.Width || (d.Alignment && d.Alignment != Place)
        || d.Flags != D3D12_RESOURCE_FLAG_NONE || !Video(properties) || (flags & ~D3D12_HEAP_FLAG_CREATE_NOT_RESIDENT)
        || properties.CreationNodeMask > 1 || properties.VisibleNodeMask > 1) return false;
    std::shared_ptr<Stock> stock;
    {
        auto& known = Known(); std::lock_guard<std::mutex> hold(known.lock);
        if (known.device != device) { if (known.stock) known.stock->Close(); known.stock = Stock::Create(device); known.device = device; known.failed = !known.stock; }
        if (known.failed) return false; stock = known.stock;
    }
    return stock->Take(d, id, result);
} catch (...) { return false; }
inline void Close(ID3D12Device* device) noexcept try { auto& known = Known(); std::lock_guard<std::mutex> hold(known.lock); if (known.device == device && known.stock) { known.stock->Close(); known.stock.reset(); known.device = nullptr; } } catch (...) {}
inline Statistics Report() noexcept { Statistics s{}; s.heaps = Count.heaps; s.clean = Count.clean; s.placed = Count.placed; s.taken = Count.placed - Count.returned; s.missed = Count.missed; s.cleared = Count.cleared; s.failed = Count.failed; return s; }
}

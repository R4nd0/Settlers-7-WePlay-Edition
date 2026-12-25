#pragma once
// Known graphics pipelines of the D3D9On12 runtime, created ahead of use.
//
// With an empty driver cache (new driver, new or changed program, cache
// cleaned by Windows) one pipeline costs up to 180 ms and more on the game's
// thread. The runtime therefore keeps the complete descriptions of the
// pipelines this PC has used, programs included, and creates them on worker
// threads at the next start. The driver's own cache is filled by that, too.
//
// Stored are descriptions, not driver blobs: a new driver makes them more
// useful, not invalid. A stored pipeline is used only if every byte of its
// description equals the wanted one; otherwise the runtime creates as before.
// The file stays on the player's PC; a damaged or foreign one is dropped.
#include <d3d12.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace On12PipelineStore {
constexpr std::uint32_t Magic = 0x53503757, Version = 1, MaxPipelines = 1536, MaxPrograms = 3072, MaxProgram = 1u << 20, MaxRoot = 8192, MaxElements = 32, MaxFile = 24u << 20, KeepStarts = 12;
inline constexpr GUID RootId = { 0x6b1c0f6e, 0x51a4, 0x4c0e, { 0x9d, 0x2a, 0x37, 0x11, 0x8e, 0x40, 0x5a, 0x61 } };

inline std::uint64_t Hash(const void* data, std::size_t bytes, std::uint64_t h = 1469598103934665603ull) noexcept {
    // Eight bytes at a time; the hash only finds candidates, bytes decide.
    auto p = static_cast<const unsigned char*>(data); std::uint64_t v;
    while (bytes >= 8) { std::memcpy(&v, p, 8); h = (h ^ v) * 0x9e3779b97f4a7c15ull; h ^= h >> 32; p += 8; bytes -= 8; }
    while (bytes--) h = (h ^ *p++) * 1099511628211ull;
    return h ^ h >> 29;
}

#pragma pack(push, 1)
struct Element { char name[24]; std::uint32_t index, format, slot, offset, classification, step; };
struct Header { std::uint32_t magic, version, runtime, start, roots, programs, pipelines, bytes; std::uint64_t check; };
struct Row { std::uint32_t root, vs, ps, elements, last; std::uint64_t state; };
#pragma pack(pop)

using Bytes = std::shared_ptr<const std::string>;
// Pointers and unused parts are cleared, so equal content is equal memory.
struct Description {
    Bytes root, vs, ps; std::vector<Element> elements; D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
    std::uint64_t Key() const noexcept { auto h = Hash(root->data(), root->size()); h = Hash(vs->data(), vs->size(), h); h = Hash(ps->data(), ps->size(), h); h = Hash(elements.data(), elements.size() * sizeof(Element), h); return Hash(&state, sizeof(state), h); }
    bool operator==(const Description& o) const noexcept { return *root == *o.root && *vs == *o.vs && *ps == *o.ps && elements.size() == o.elements.size() && !std::memcmp(elements.data(), o.elements.data(), elements.size() * sizeof(Element)) && !std::memcmp(&state, &o.state, sizeof(state)); }
};

// Copies field by field into zeroed memory: padding must not differ.
inline void Plain(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& f, D3D12_GRAPHICS_PIPELINE_STATE_DESC& t) noexcept {
    std::memset(&t, 0, sizeof(t));
    t.BlendState.AlphaToCoverageEnable = f.BlendState.AlphaToCoverageEnable; t.BlendState.IndependentBlendEnable = f.BlendState.IndependentBlendEnable;
    for (int n = 0; n < 8; ++n) {
        const auto& a = f.BlendState.RenderTarget[n]; auto& b = t.BlendState.RenderTarget[n];
        b.BlendEnable = a.BlendEnable; b.LogicOpEnable = a.LogicOpEnable; b.SrcBlend = a.SrcBlend; b.DestBlend = a.DestBlend; b.BlendOp = a.BlendOp; b.SrcBlendAlpha = a.SrcBlendAlpha; b.DestBlendAlpha = a.DestBlendAlpha; b.BlendOpAlpha = a.BlendOpAlpha; b.LogicOp = a.LogicOp; b.RenderTargetWriteMask = a.RenderTargetWriteMask;
        t.RTVFormats[n] = f.RTVFormats[n];
    }
    t.SampleMask = f.SampleMask; t.RasterizerState = f.RasterizerState;
    const auto& a = f.DepthStencilState; auto& b = t.DepthStencilState;
    b.DepthEnable = a.DepthEnable; b.DepthWriteMask = a.DepthWriteMask; b.DepthFunc = a.DepthFunc; b.StencilEnable = a.StencilEnable; b.StencilReadMask = a.StencilReadMask; b.StencilWriteMask = a.StencilWriteMask; b.FrontFace = a.FrontFace; b.BackFace = a.BackFace;
    t.IBStripCutValue = f.IBStripCutValue; t.PrimitiveTopologyType = f.PrimitiveTopologyType; t.NumRenderTargets = f.NumRenderTargets; t.DSVFormat = f.DSVFormat; t.SampleDesc = f.SampleDesc; t.NodeMask = f.NodeMask; t.Flags = f.Flags;
}

struct Entry { Description d; std::atomic<std::uint32_t> last{0}; int state = 0; /* 0 waiting, 1 in work, 2 ready, 3 failed, 4 only known */ ID3D12PipelineState* object = nullptr; };
struct Statistics { std::uint32_t loaded, ready, served, waited, fresh, failed, dropped, saved; std::uint64_t ahead_us, own_us, waited_us; };

// Covers the header too, except the checksum itself, which is its last field.
inline std::uint64_t Checksum(const Header& h, const char* body) noexcept { return Hash(body, h.bytes, Hash(&h, sizeof(h) - sizeof(h.check))); }
inline std::string Serialize(const std::vector<const Entry*>& entries, std::uint32_t runtime, std::uint32_t start) {
    std::map<std::string, std::uint32_t> index[2]; std::vector<const std::string*> list[2]; std::string rows, body;
    const auto Of = [&](int which, const Bytes& b) { const auto found = index[which].emplace(*b, static_cast<std::uint32_t>(list[which].size())); if (found.second) list[which].push_back(&found.first->first); return found.first->second; };
    for (const auto* e : entries) {
        Row r{ Of(0, e->d.root), Of(1, e->d.vs), Of(1, e->d.ps), static_cast<std::uint32_t>(e->d.elements.size()), e->last, 0 }; r.state = Hash(&e->d.state, sizeof(e->d.state));
        rows.append(reinterpret_cast<const char*>(&r), sizeof(r)); rows.append(reinterpret_cast<const char*>(e->d.elements.data()), e->d.elements.size() * sizeof(Element)); rows.append(reinterpret_cast<const char*>(&e->d.state), sizeof(e->d.state));
    }
    for (const auto& kind : list) for (const auto* b : kind) { const auto n = static_cast<std::uint32_t>(b->size()); body.append(reinterpret_cast<const char*>(&n), 4); body.append(*b); }
    body += rows;
    Header h{ Magic, Version, runtime, start, static_cast<std::uint32_t>(list[0].size()), static_cast<std::uint32_t>(list[1].size()), static_cast<std::uint32_t>(entries.size()), static_cast<std::uint32_t>(body.size()), 0 };
    h.check = Checksum(h, body.data());
    return std::string(reinterpret_cast<const char*>(&h), sizeof(h)) + body;
}

// False for anything that is not exactly a file of this runtime.
inline bool Parse(const std::string& file, std::uint32_t runtime, std::vector<std::unique_ptr<Entry>>& out, std::uint32_t& start) {
    Header h; if (file.size() < sizeof(h) || file.size() > MaxFile) return false; std::memcpy(&h, file.data(), sizeof(h));
    if (h.magic != Magic || h.version != Version || h.runtime != runtime || h.bytes != file.size() - sizeof(h) || h.roots > 256 || h.programs > MaxPrograms || h.pipelines > MaxPipelines || h.check != Checksum(h, file.data() + sizeof(h))) return false;
    std::size_t at = sizeof(h); const auto Take = [&](void* to, std::size_t n) { if (file.size() - at < n) return false; std::memcpy(to, file.data() + at, n); at += n; return true; };
    std::vector<Bytes> parts[2];
    for (int kind = 0; kind < 2; ++kind) for (std::uint32_t n = kind ? h.programs : h.roots; n--;) {
        std::uint32_t bytes = 0; if (!Take(&bytes, 4) || !bytes || bytes > (kind ? MaxProgram : MaxRoot) || file.size() - at < bytes) return false;
        parts[kind].push_back(std::make_shared<const std::string>(file, at, bytes)); at += bytes;
    }
    std::vector<std::unique_ptr<Entry>> rows;
    for (std::uint32_t n = 0; n < h.pipelines; ++n) {
        Row r; if (!Take(&r, sizeof(r)) || r.root >= parts[0].size() || r.vs >= parts[1].size() || r.ps >= parts[1].size() || r.elements > MaxElements) return false;
        auto e = std::make_unique<Entry>(); e->d.root = parts[0][r.root]; e->d.vs = parts[1][r.vs]; e->d.ps = parts[1][r.ps]; e->last = r.last; e->d.elements.resize(r.elements);
        for (auto& x : e->d.elements) if (!Take(&x, sizeof(x)) || x.name[sizeof(x.name) - 1]) return false;
        if (!Take(&e->d.state, sizeof(e->d.state)) || r.state != Hash(&e->d.state, sizeof(e->d.state))) return false;
        // Nothing in the file is ever used as an address.
        auto& s = e->d.state; if (s.pRootSignature || s.VS.pShaderBytecode || s.PS.pShaderBytecode || s.DS.pShaderBytecode || s.HS.pShaderBytecode || s.GS.pShaderBytecode || s.VS.BytecodeLength || s.PS.BytecodeLength || s.DS.BytecodeLength || s.HS.BytecodeLength || s.GS.BytecodeLength
            || s.StreamOutput.pSODeclaration || s.StreamOutput.NumEntries || s.StreamOutput.pBufferStrides || s.StreamOutput.NumStrides || s.InputLayout.pInputElementDescs || s.InputLayout.NumElements || s.CachedPSO.pCachedBlob || s.CachedPSO.CachedBlobSizeInBytes || s.NumRenderTargets > 8) return false;
        rows.push_back(std::move(e));
    }
    if (at != file.size()) return false; start = h.start; out = std::move(rows); return true;
}

class Store {
public:
    // The path is given once, by the scene host, before the world loads.
    void Open(const std::wstring& path) noexcept try { std::lock_guard<std::mutex> hold(lock_); if (path_.empty() && !path.empty()) { path_ = path; Start(); } } catch (...) {}
    void Device(ID3D12Device* device) noexcept try { std::lock_guard<std::mutex> hold(lock_); if (!device_) { device_ = device; device_->AddRef(); Start(); } } catch (...) {}
    // The device is going away (its context is being destroyed).
    void Close(ID3D12Device* device) noexcept try {
        std::unique_lock<std::mutex> hold(lock_); if (device != device_ || !device_) return;
        closing_ = true; change_.notify_all(); change_.wait(hold, [&] { return !threads_; });
        held_ = 0; for (auto& e : entries_) if (e->object) { e->object->Release(); e->object = nullptr; if (e->state == 2) e->state = 0; }
        for (auto& r : roots_) if (r.second) r.second->Release(); roots_.clear(); device_->Release(); device_ = nullptr; closing_ = false; next_ = 0;
    } catch (...) {}
    std::atomic<bool> enabled{true};

    // The graphics half of PipelineState::CreateImpl. S_FALSE: not handled.
    HRESULT Create(ID3D12Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& wanted, ID3D12PipelineState** result) noexcept try {
        if (!enabled || !active_ || device != device_ || wanted.DS.BytecodeLength || wanted.HS.BytecodeLength || wanted.GS.BytecodeLength || !wanted.VS.BytecodeLength || !wanted.PS.BytecodeLength || wanted.VS.BytecodeLength > MaxProgram || wanted.PS.BytecodeLength > MaxProgram
            || wanted.StreamOutput.NumEntries || wanted.CachedPSO.CachedBlobSizeInBytes || wanted.InputLayout.NumElements > MaxElements || !wanted.pRootSignature) return S_FALSE;
        char root[MaxRoot]; UINT bytes = sizeof(root); if (FAILED(wanted.pRootSignature->GetPrivateData(RootId, &bytes, root)) || !bytes) return S_FALSE;
        auto e = std::make_unique<Entry>(); auto& d = e->d;
        d.root = std::make_shared<const std::string>(root, bytes); d.vs = std::make_shared<const std::string>(static_cast<const char*>(wanted.VS.pShaderBytecode), wanted.VS.BytecodeLength); d.ps = std::make_shared<const std::string>(static_cast<const char*>(wanted.PS.pShaderBytecode), wanted.PS.BytecodeLength);
        Plain(wanted, d.state); d.elements.resize(wanted.InputLayout.NumElements);
        for (UINT n = 0; n < wanted.InputLayout.NumElements; ++n) {
            const auto& f = wanted.InputLayout.pInputElementDescs[n]; auto& t = d.elements[n]; std::memset(&t, 0, sizeof(t)); const auto length = std::strlen(f.SemanticName); if (length >= sizeof(t.name)) return S_FALSE;
            std::memcpy(t.name, f.SemanticName, length); t.index = f.SemanticIndex; t.format = f.Format; t.slot = f.InputSlot; t.offset = f.AlignedByteOffset; t.classification = f.InputSlotClass; t.step = f.InstanceDataStepRate;
        }
        const auto key = d.Key(); Entry* known = nullptr;
        {
            std::unique_lock<std::mutex> hold(lock_);
            for (auto range = index_.equal_range(key); range.first != range.second; ++range.first) if (range.first->second->d == d) { known = range.first->second; break; }
            if (known) {
                if (known->last != start_) { known->last = start_; changed_ = true; }
                if (known->state == 1) { const auto b = Now(); change_.wait(hold, [&] { return known->state != 1; }); ++stats_.waited; stats_.waited_us += Now() - b; }
                if (known->state == 2) { *result = known->object; known->object->AddRef(); ++stats_.served; return S_OK; }
                if (known->state == 0) known->state = 4; // this thread makes it now
                e.reset();
            }
        }
        const auto begin = Now(); ID3D12PipelineState* made = nullptr; const HRESULT hr = device->CreateGraphicsPipelineState(&wanted, IID_PPV_ARGS(&made));
        std::lock_guard<std::mutex> hold(lock_); stats_.own_us += Now() - begin; if (FAILED(hr)) { ++stats_.failed; return hr; }
        *result = made;
        if (!known && entries_.size() < MaxPipelines * 2) { ++stats_.fresh; e->d.root = Same(e->d.root); e->d.vs = Same(e->d.vs); e->d.ps = Same(e->d.ps); e->last = start_; e->state = 4; known = e.get(); index_.emplace(key, known); entries_.push_back(std::move(e)); changed_ = true; changed_at_ = GetTickCount64(); }
        // The runtime drops a pipeline with its shader object and asks again
        // for the same one after the next view change: keep a bounded number.
        if (known && !known->object && known->state != 1 && held_ < MaxPipelines) { made->AddRef(); known->object = made; known->state = 2; ++held_; }
        return hr;
    } catch (...) { return S_FALSE; }

    Statistics Report() noexcept { std::lock_guard<std::mutex> hold(lock_); return stats_; }

private:
    static std::uint64_t Now() noexcept { LARGE_INTEGER v, f; QueryPerformanceCounter(&v); QueryPerformanceFrequency(&f); return static_cast<std::uint64_t>(v.QuadPart / f.QuadPart * 1000000 + v.QuadPart % f.QuadPart * 1000000 / f.QuadPart); }
    // One copy in memory of each program, however many pipelines use it.
    Bytes Same(const Bytes& b) { const auto h = Hash(b->data(), b->size()); for (auto range = bytes_.equal_range(h); range.first != range.second; ++range.first) if (*range.first->second == *b) return range.first->second; bytes_.emplace(h, b); return b; }
    static HMODULE Module() noexcept { HMODULE m = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&RootId), &m); return m; }
    // Programs come from this runtime's converter: another build, another file.
    static std::uint32_t Runtime() noexcept { const auto* m = reinterpret_cast<const unsigned char*>(Module()); if (!m) return 0; const auto* n = reinterpret_cast<const IMAGE_NT_HEADERS*>(m + reinterpret_cast<const IMAGE_DOS_HEADER*>(m)->e_lfanew);
        const std::uint32_t id[] = { n->FileHeader.TimeDateStamp, n->OptionalHeader.SizeOfImage, n->OptionalHeader.SizeOfCode, n->OptionalHeader.AddressOfEntryPoint }; const auto h = Hash(id, sizeof(id)); return static_cast<std::uint32_t>(h ^ h >> 32); }

    void Start() { // lock held
        if (!device_ || path_.empty() || threads_) return;
        if (!read_) { read_ = true; runtime_ = Runtime(); Load(); }
        active_ = true; SYSTEM_INFO info{}; GetSystemInfo(&info); const unsigned count = info.dwNumberOfProcessors >= 12 ? 3 : info.dwNumberOfProcessors >= 6 ? 2 : 1;
        for (unsigned n = 0; n < count; ++n) { const HANDLE t = CreateThread(nullptr, 1024 * 1024, n ? &Helper : &Keeper, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr); if (t) { ++threads_; SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(t); } }
    }
    void Load() {
        const HANDLE f = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr); if (f == INVALID_HANDLE_VALUE) return;
        LARGE_INTEGER size{}; std::string raw; DWORD read = 0; bool good = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart <= MaxFile;
        if (good) { raw.resize(static_cast<std::size_t>(size.QuadPart)); good = ReadFile(f, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr) && read == raw.size(); } CloseHandle(f);
        if (!good || !Parse(raw, runtime_, entries_, start_)) { entries_.clear(); start_ = 0; ++stats_.dropped; }
        ++start_; stats_.loaded = static_cast<std::uint32_t>(entries_.size()); for (auto& e : entries_) { index_.emplace(e->d.Key(), e.get()); for (auto* b : { &e->d.root, &e->d.vs, &e->d.ps }) *b = Same(*b); }
    }
    static DWORD WINAPI Helper(void* p) { auto& s = *static_cast<Store*>(p); try { s.Ahead(); } catch (...) {} s.End(); return 0; }
    static DWORD WINAPI Keeper(void* p) { auto& s = *static_cast<Store*>(p); try { s.Ahead(); s.Keep(); } catch (...) {} s.End(); return 0; }
    void End() noexcept { std::lock_guard<std::mutex> hold(lock_); --threads_; change_.notify_all(); }
    void Ahead() {
        for (;;) {
            Entry* e = nullptr; ID3D12RootSignature* root = nullptr;
            { std::lock_guard<std::mutex> hold(lock_); if (closing_) return; while (next_ < entries_.size() && entries_[next_]->state != 0) ++next_; if (next_ >= entries_.size()) return; e = entries_[next_++].get(); e->state = 1;
              auto& r = roots_[*e->d.root]; if (!r && FAILED(device_->CreateRootSignature(0, e->d.root->data(), e->d.root->size(), IID_PPV_ARGS(&r)))) r = nullptr; root = r; }
            ID3D12PipelineState* made = nullptr; const auto begin = Now(); HRESULT hr = E_FAIL;
            if (root) {
                std::vector<D3D12_INPUT_ELEMENT_DESC> in(e->d.elements.size()); for (std::size_t n = 0; n < in.size(); ++n) { const auto& x = e->d.elements[n]; in[n] = { x.name, x.index, static_cast<DXGI_FORMAT>(x.format), x.slot, x.offset, static_cast<D3D12_INPUT_CLASSIFICATION>(x.classification), x.step }; }
                auto d = e->d.state; d.pRootSignature = root; d.VS = { e->d.vs->data(), e->d.vs->size() }; d.PS = { e->d.ps->data(), e->d.ps->size() }; d.InputLayout = { in.data(), static_cast<UINT>(in.size()) };
                hr = device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&made));
            }
            std::lock_guard<std::mutex> hold(lock_); stats_.ahead_us += Now() - begin; if (SUCCEEDED(hr)) { e->object = made; e->state = 2; ++held_; ++stats_.ready; } else { e->state = 3; ++stats_.failed; } change_.notify_all();
        }
    }
    // Writes new descriptions a few seconds after the last one, never in the
    // game's thread; oldest ones leave when the limit is reached.
    void Keep() {
        for (;;) {
            std::vector<const Entry*> keep; std::uint32_t start = 0;
            {
                std::unique_lock<std::mutex> hold(lock_); change_.wait_for(hold, std::chrono::seconds(2), [&] { return closing_; }); const bool last = closing_;
                if (!changed_ || (!last && GetTickCount64() - changed_at_ < 4000)) { if (last) return; continue; }
                changed_ = false; start = start_; keep.reserve(entries_.size());
                for (auto& e : entries_) if (e->state != 3 && start_ - e->last <= KeepStarts) keep.push_back(e.get());
                std::stable_sort(keep.begin(), keep.end(), [](const Entry* a, const Entry* b) { return a->last > b->last; });
                std::size_t bytes = 0; std::map<const std::string*, bool> seen; std::size_t n = 0;
                for (; n < keep.size() && n < MaxPipelines; ++n) { for (const auto* b : { keep[n]->d.vs.get(), keep[n]->d.ps.get() }) if (seen.emplace(b, true).second) bytes += b->size(); bytes += sizeof(Row) + sizeof(keep[n]->d.state) + keep[n]->d.elements.size() * sizeof(Element); if (bytes > MaxFile - (1u << 20) || seen.size() > MaxPrograms - 2) break; }
                keep.resize(n);
            }
            // Entries stay where they are and their description never changes:
            // the game need not wait for this.
            Write(Serialize(keep, runtime_, start));
        }
    }
    void Write(const std::string& raw) {
        if (raw.size() > MaxFile) return; const auto temporary = path_ + L".new";
        const HANDLE f = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) return;
        DWORD wrote = 0; const bool good = WriteFile(f, raw.data(), static_cast<DWORD>(raw.size()), &wrote, nullptr) && wrote == raw.size(); CloseHandle(f);
        if (good && MoveFileExW(temporary.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING)) { std::lock_guard<std::mutex> hold(lock_); ++stats_.saved; } else DeleteFileW(temporary.c_str());
    }

    std::mutex lock_; std::condition_variable change_; std::wstring path_; ID3D12Device* device_ = nullptr; std::atomic<bool> active_{false}; bool read_ = false, closing_ = false, changed_ = false;
    std::uint64_t changed_at_ = 0; std::uint32_t runtime_ = 0, start_ = 0; unsigned threads_ = 0; std::size_t next_ = 0; Statistics stats_{};
    std::vector<std::unique_ptr<Entry>> entries_; std::unordered_multimap<std::uint64_t, Entry*> index_; std::map<std::string, ID3D12RootSignature*> roots_; std::unordered_multimap<std::uint64_t, Bytes> bytes_; std::size_t held_ = 0;
};
inline Store& Known() { static auto* store = new Store; return *store; } // never destroyed: no join at process exit
}

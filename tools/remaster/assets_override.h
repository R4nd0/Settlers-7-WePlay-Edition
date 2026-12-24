// Texture overrides by content identity (docs/REMASTER-ASSETS.md).
//
// The game's texture stays the owner's object and stays valid: a replacement
// is a second texture in the default pool, handed out only when it is complete.
// Every failure leaves the original in use. One reader thread does file access
// and checks; all Direct3D calls happen in the caller's thread.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <d3d9.h>
#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace RemasterAssets {
using Key = std::array<unsigned char, 32>;
constexpr D3DFORMAT Bc7 = static_cast<D3DFORMAT>(MAKEFOURCC('B', 'C', '7', ' '));
constexpr D3DFORMAT Ati2 = static_cast<D3DFORMAT>(MAKEFOURCC('A', 'T', 'I', '2'));

#pragma pack(push, 1)
struct PackHeader { char magic[8]; std::uint32_t version, entries; };
struct PackEntry {
    Key key, payload;                   // identity of the original; SHA-256 of the replacement data
    std::uint64_t offset;
    std::uint32_t bytes, width, height, levels, format, reserved;
};
#pragma pack(pop)
static_assert(sizeof(PackEntry) == 96, "pack layout");

class Sha256 {
    BCRYPT_HASH_HANDLE hash = nullptr;
    static BCRYPT_ALG_HANDLE Provider() {
        static const BCRYPT_ALG_HANDLE handle = [] { BCRYPT_ALG_HANDLE h = nullptr; BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, 0); return h; }();
        return handle;
    }
public:
    Sha256() { if (Provider() && BCryptCreateHash(Provider(), &hash, nullptr, 0, nullptr, 0, 0) < 0) hash = nullptr; }
    ~Sha256() { if (hash) BCryptDestroyHash(hash); }
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    bool Add(const void* data, size_t bytes) { return hash && BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(bytes), 0) >= 0; }
    bool Finish(Key& out) { return hash && BCryptFinishHash(hash, out.data(), 32, 0) >= 0; }
};

struct Layout { UINT row = 0, rows = 0; };

// Tight bytes of one level; zero for a format the overrides do not handle.
inline Layout Level(D3DFORMAT format, UINT width, UINT height) {
    const UINT w = std::max(1u, (width + 3) / 4), h = std::max(1u, (height + 3) / 4);
    switch (static_cast<DWORD>(format)) {
    case D3DFMT_DXT1: return {w * 8, h};
    case D3DFMT_DXT3: case D3DFMT_DXT5: case static_cast<DWORD>(Ati2): case static_cast<DWORD>(Bc7): return {w * 16, h};
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: return {width * 4, height};
    case D3DFMT_L8: return {width, height};
    default: return {};
    }
}

// The name tools/remaster/assets_formats.py gives a stored format.
inline bool FormatTag(D3DFORMAT format, char (&tag)[4]) {
    switch (static_cast<DWORD>(format)) {
    case D3DFMT_DXT1: case D3DFMT_DXT3: case D3DFMT_DXT5: std::memcpy(tag, &format, 4); return true;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: std::memcpy(tag, "RGB3", 4); return true;
    case D3DFMT_L8: std::memcpy(tag, "L8\0\0", 4); return true;
    default: return false;
    }
}

// The same value from the bytes the engine is about to upload (level 0, tight rows).
inline bool Identity(UINT width, UINT height, D3DFORMAT format, const void* data, Key& key) {
    char tag[4]{};
    const Layout layout = Level(format, width, height);
    if (!data || !layout.row || !FormatTag(format, tag)) return false;
    Sha256 hash;
    return hash.Add(&width, 4) && hash.Add(&height, 4) && hash.Add(tag, 4) && hash.Add(data, static_cast<size_t>(layout.row) * layout.rows) && hash.Finish(key);
}

// SHA-256 over size, format and level 0. Needs a lockable (managed) texture.
inline bool Identity(IDirect3DTexture9* texture, Key& key) {
    D3DSURFACE_DESC desc{};
    char tag[4]{};
    if (!texture || FAILED(texture->GetLevelDesc(0, &desc)) || desc.Pool == D3DPOOL_DEFAULT || !FormatTag(desc.Format, tag)) return false;
    const Layout layout = Level(desc.Format, desc.Width, desc.Height);
    D3DLOCKED_RECT lock{};
    if (!layout.row || FAILED(texture->LockRect(0, &lock, nullptr, D3DLOCK_READONLY | D3DLOCK_NO_DIRTY_UPDATE))) return false;
    Sha256 hash;
    bool good = lock.Pitch >= static_cast<INT>(layout.row) && hash.Add(&desc.Width, 4) && hash.Add(&desc.Height, 4) && hash.Add(tag, 4);
    if (good && lock.Pitch == static_cast<INT>(layout.row)) good = hash.Add(lock.pBits, static_cast<size_t>(layout.row) * layout.rows);
    else for (UINT y = 0; good && y < layout.rows; ++y) good = hash.Add(static_cast<const char*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch, layout.row);
    good = SUCCEEDED(texture->UnlockRect(0)) && good;
    return good && hash.Finish(key);
}

struct Limits {
    std::uint64_t video_bytes = 512ull << 20;   // all replacements together
    SIZE_T free_address_bytes = 600u << 20;     // below this no new replacement starts
    std::uint32_t entry_bytes = 24u << 20;      // largest single replacement
};

struct Counters { unsigned identities = 0, misses = 0, queued = 0, applied = 0, rejected = 0, failed = 0; std::uint64_t video_bytes = 0; };

class Overrides {
    struct Job { void* owner; std::uint64_t ticket; PackEntry entry; std::vector<char> data; bool good = false; };
    struct Active { IDirect3DTexture9* texture; std::uint32_t bytes; };
    std::map<Key, PackEntry> entries;
    std::map<void*, std::uint64_t> tickets;
    std::map<void*, Active> active;
    std::deque<Job> waiting, ready;
    std::mutex lock;
    std::condition_variable wake;
    std::thread reader;
    HANDLE pack = INVALID_HANDLE_VALUE;
    Limits limits;
    std::uint64_t next = 0, pending = 0;
    bool stop = false;

    bool Read(Job& job) {
        try { job.data.resize(job.entry.bytes); } catch (...) { return false; }
        for (std::uint32_t done = 0; done < job.entry.bytes;) {
            OVERLAPPED at{};
            const std::uint64_t offset = job.entry.offset + done;
            at.Offset = static_cast<DWORD>(offset); at.OffsetHigh = static_cast<DWORD>(offset >> 32);
            DWORD got = 0;
            if (!ReadFile(pack, job.data.data() + done, std::min<DWORD>(job.entry.bytes - done, 1u << 20), &got, &at) || !got) return false;
            done += got;
        }
        Sha256 hash; Key actual{};
        return hash.Add(job.data.data(), job.data.size()) && hash.Finish(actual) && actual == job.entry.payload;
    }

    void Run() {
        std::unique_lock<std::mutex> guard(lock);
        for (;;) {
            // One finished payload at a time bounds the memory in flight.
            wake.wait(guard, [&] { return stop || (!waiting.empty() && ready.empty()); });
            if (stop) return;
            Job job = std::move(waiting.front()); waiting.pop_front();
            guard.unlock();
            job.good = Read(job);
            if (!job.good) std::vector<char>().swap(job.data);
            guard.lock();
            ready.push_back(std::move(job));
        }
    }

    static SIZE_T FreeAddress() { MEMORYSTATUSEX state{sizeof state}; return GlobalMemoryStatusEx(&state) ? static_cast<SIZE_T>(std::min<ULONGLONG>(state.ullAvailVirtual, ~SIZE_T{0})) : 0; }

    static bool Valid(const PackEntry& entry, std::uint64_t size) {
        if (!entry.width || !entry.height || entry.width > 8192 || entry.height > 8192 || !entry.levels || entry.levels > 14 || entry.offset > size || entry.bytes > size - entry.offset) return false;
        std::uint64_t total = 0;
        for (UINT n = 0; n < entry.levels; ++n) {
            const UINT w = entry.width >> n, h = entry.height >> n;
            if (!w && !h) return false;
            const Layout l = Level(static_cast<D3DFORMAT>(entry.format), std::max(1u, w), std::max(1u, h));
            if (!l.row) return false;
            // The D3D9 runtime sizes BC5/BC7 as one byte per pixel: levels below 4x4 would not hold a block.
            if ((entry.format == static_cast<DWORD>(Ati2) || entry.format == static_cast<DWORD>(Bc7)) && (w < 4 || h < 4)) return false;
            total += static_cast<std::uint64_t>(l.row) * l.rows;
        }
        return total == entry.bytes;
    }

    static HRESULT Create(IDirect3DDevice9* device, const Job& job, IDirect3DTexture9** out) {
        const auto& e = job.entry;
        const D3DFORMAT format = static_cast<D3DFORMAT>(e.format);
        IDirect3DTexture9 *staging = nullptr, *texture = nullptr;
        HRESULT hr = device->CreateTexture(e.width, e.height, e.levels, 0, format, D3DPOOL_SYSTEMMEM, &staging, nullptr);
        const char* source = job.data.data();
        for (UINT n = 0; SUCCEEDED(hr) && n < e.levels; ++n) {
            const Layout l = Level(format, std::max(1u, e.width >> n), std::max(1u, e.height >> n));
            D3DLOCKED_RECT rect{};
            hr = staging->LockRect(n, &rect, nullptr, 0);
            if (FAILED(hr)) break;
            // The reported pitch of BC5/BC7 is per pixel row; the driver reads tight block rows.
            const size_t pitch = format == Ati2 || format == Bc7 ? static_cast<size_t>(rect.Pitch) * 4 : rect.Pitch;
            for (UINT y = 0; y < l.rows; ++y, source += l.row) std::memcpy(static_cast<char*>(rect.pBits) + y * pitch, source, l.row);
            hr = staging->UnlockRect(n);
        }
        if (SUCCEEDED(hr)) hr = device->CreateTexture(e.width, e.height, e.levels, 0, format, D3DPOOL_DEFAULT, &texture, nullptr);
        if (SUCCEEDED(hr)) hr = device->UpdateTexture(staging, texture);
        if (staging) staging->Release();
        if (FAILED(hr) && texture) { texture->Release(); texture = nullptr; }
        *out = texture;
        return hr;
    }

public:
    Counters counters;
    ~Overrides() { Close(); }

    bool Open(const std::wstring& directory, const Limits& wanted = {}) {
        Close();
        limits = wanted;
        const HANDLE index = CreateFileW((directory + L"\\index.bin").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        pack = CreateFileW((directory + L"\\pack.bin").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        LARGE_INTEGER size{};
        PackHeader header{};
        DWORD got = 0;
        bool good = index != INVALID_HANDLE_VALUE && pack != INVALID_HANDLE_VALUE && GetFileSizeEx(pack, &size) && ReadFile(index, &header, sizeof header, &got, nullptr)
            && got == sizeof header && !std::memcmp(header.magic, "S7TXPAK1", 8) && header.version == 1 && header.entries <= 8192;
        for (std::uint32_t n = 0; good && n < header.entries; ++n) {
            PackEntry entry{};
            good = ReadFile(index, &entry, sizeof entry, &got, nullptr) && got == sizeof entry;
            // A single bad entry is dropped; its texture keeps the original.
            if (good && Valid(entry, size.QuadPart) && entry.bytes <= limits.entry_bytes) entries.emplace(entry.key, entry);
            else if (good) ++counters.rejected;
        }
        if (index != INVALID_HANDLE_VALUE) CloseHandle(index);
        if (!good || entries.empty()) { Close(); return false; }
        stop = false;
        reader = std::thread([this] { Run(); });
        return true;
    }

    // Call before the device goes away. Owners must have been given back their originals.
    void Close() {
        { std::lock_guard<std::mutex> guard(lock); stop = true; }
        wake.notify_all();
        if (reader.joinable()) reader.join();
        for (auto& item : active) item.second.texture->Release();
        active.clear(); tickets.clear(); waiting.clear(); ready.clear(); entries.clear();
        counters.video_bytes = pending = 0;
        if (pack != INVALID_HANDLE_VALUE) { CloseHandle(pack); pack = INVALID_HANDLE_VALUE; }
    }

    // After the game has filled its texture. True if a replacement was queued.
    bool Request(void* owner, IDirect3DTexture9* original) {
        Key key{};
        if (entries.empty() || !Identity(original, key)) { Forget(owner); return false; }
        return Request(owner, key);
    }

    bool Request(void* owner, const Key& key) {
        if (entries.empty()) return false;
        Forget(owner);
        ++counters.identities;
        const auto found = entries.find(key);
        if (found == entries.end()) { ++counters.misses; return false; }
        if (counters.video_bytes + pending + found->second.bytes > limits.video_bytes || FreeAddress() < limits.free_address_bytes) { ++counters.rejected; return false; }
        Job job{owner, ++next, found->second, {}, false};
        tickets[owner] = job.ticket;
        pending += job.entry.bytes;
        { std::lock_guard<std::mutex> guard(lock); waiting.push_back(std::move(job)); }
        ++counters.queued;
        wake.notify_all();
        return true;
    }

    // The game releases or refills the owner's texture: no replacement may outlive it.
    void Forget(void* owner) {
        tickets.erase(owner);
        const auto found = active.find(owner);
        if (found == active.end()) return;
        counters.video_bytes -= found->second.bytes;
        found->second.texture->Release();
        active.erase(found);
    }

    // At most one upload per call, between frames. swap(owner, replacement) binds it.
    template<class Swap> bool Pump(IDirect3DDevice9* device, Swap swap) {
        Job job{};
        {
            std::lock_guard<std::mutex> guard(lock);
            if (ready.empty()) return false;
            job = std::move(ready.front()); ready.pop_front();
        }
        wake.notify_all();
        pending -= job.entry.bytes;
        const auto ticket = tickets.find(job.owner);
        if (ticket == tickets.end() || ticket->second != job.ticket) return true;
        tickets.erase(ticket);
        IDirect3DTexture9* texture = nullptr;
        if (!job.good || FAILED(Create(device, job, &texture))) { ++counters.failed; return true; }
        active[job.owner] = {texture, job.entry.bytes};
        counters.video_bytes += job.entry.bytes;
        ++counters.applied;
        swap(job.owner, texture);
        return true;
    }

    // Before Reset: default-pool textures must be gone. restore(owner) rebinds the original.
    template<class Restore> void Lost(Restore restore) {
        for (auto& item : active) { restore(item.first); item.second.texture->Release(); }
        active.clear(); tickets.clear();
        counters.video_bytes = 0;
    }
    IDirect3DTexture9* Replacement(void* owner) const { const auto found = active.find(owner); return found == active.end() ? nullptr : found->second.texture; }
};
}

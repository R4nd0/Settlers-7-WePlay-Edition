// Laboratory Lua bridge core: file protocol and one protected Lua execution.
// Game-independent so the synthetic fixture can exercise it with a fake state.
//
// Value layout is LuaJIT x86 without GC64, as reviewed for the debugger
// adapter (tools/lua-debugger/agent.js): base at L+0x10, top at L+0x14,
// 8-byte TValues {payload, tag}; strings have tag 0xFFFFFFFB with length at
// GCstr+12 and bytes at GCstr+16.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace LuaBridge {

constexpr uint32_t RequestMagic = 0x424C3753;   // "S7LB"
constexpr uint32_t ResponseMagic = 0x524C3753;  // "S7LR"
constexpr uint32_t Version = 1;
constexpr uint32_t MaxCode = 64 * 1024;
constexpr uint32_t MaxResult = 1024 * 1024;

#pragma pack(push, 1)
struct RequestHeader { uint32_t magic, version, sequence, length; };
struct ResponseHeader { uint32_t magic, version, sequence; int32_t status; uint32_t type, length; };
#pragma pack(pop)
static_assert(sizeof(RequestHeader) == 16 && sizeof(ResponseHeader) == 24, "Fixed wire layout");

// Non-negative statuses are the original lua_load/lua_pcall results.
enum Status : int32_t { Ok = 0, NoState = -1, ReloadPending = -2, BadRequest = -3, Imbalance = -4 };
enum Type : uint32_t { Nil = 0, Boolean = 1, Number = 2, String = 3, Other = 4, Truncated = 0x80000000u };

using Load = int (__cdecl*)(void* L, void* reader, void* data, const char* chunk);
using PCall = int (__cdecl*)(void* L, int arguments, int results, int handler);
using SetTop = void (__cdecl*)(void* L, int index);
struct Api { Load load; PCall pcall; SetTop settop; void* reader; };

struct Result { int32_t status = Ok; uint32_t type = Nil; std::string payload; };

inline uintptr_t Word(uintptr_t address) { return *reinterpret_cast<const uint32_t*>(address); }
inline uintptr_t Base(void* L) { return Word(reinterpret_cast<uintptr_t>(L) + 0x10); }
inline uintptr_t Top(void* L) { return Word(reinterpret_cast<uintptr_t>(L) + 0x14); }

// Accepts exactly one complete request: header plus `length` code bytes.
inline bool ParseRequest(const char* raw, size_t size, uint32_t& sequence, std::string& code) {
    RequestHeader header{};
    if (!raw || size < sizeof(header)) return false;
    memcpy(&header, raw, sizeof(header));
    if (header.magic != RequestMagic || header.version != Version || header.sequence == 0
        || header.length == 0 || header.length > MaxCode || size != sizeof(header) + header.length)
        return false;
    sequence = header.sequence;
    code.assign(raw + sizeof(header), header.length);
    return true;
}

inline std::string EncodeResponse(uint32_t sequence, const Result& result) {
    ResponseHeader header{ResponseMagic, Version, sequence, result.status, result.type,
        static_cast<uint32_t>(result.payload.size())};
    std::string bytes(reinterpret_cast<const char*>(&header), sizeof(header));
    return bytes + result.payload;
}

inline void ReadValue(uintptr_t slot, Result& result) {
    const uint32_t tag = static_cast<uint32_t>(Word(slot + 4));
    result.payload.clear();
    if (tag == 0xffffffffu) { result.type = Nil; return; }
    if (tag == 0xfffffffeu || tag == 0xfffffffdu) {
        result.type = Boolean; result.payload.assign(1, tag == 0xfffffffdu ? '\1' : '\0'); return;
    }
    if (tag < 0xfffffff3u) {
        result.type = Number; result.payload.assign(reinterpret_cast<const char*>(slot), 8); return;
    }
    if (tag == 0xfffffffbu) {
        const uintptr_t string = Word(slot);
        uint32_t length = static_cast<uint32_t>(Word(string + 12));
        result.type = String;
        if (length > MaxResult) { length = MaxResult; result.type |= Truncated; }
        result.payload.assign(reinterpret_cast<const char*>(string + 16), length);
        return;
    }
    result.type = Other;
}

struct ReaderData { const char* text; size_t size; };

// Loads and runs one chunk with one result, reads that result (or the error
// message) and restores the exact previous stack top.
inline Result Execute(const Api& api, void* L, const std::string& code) {
    Result result;
    const uintptr_t base = Base(L), top = Top(L);
    if (top < base || (top - base) % 8) { result.status = Imbalance; return result; }
    const int index = static_cast<int>((top - base) / 8);
    ReaderData data{code.data(), code.size()};
    int status = api.load(L, api.reader, &data, "=s7-lab-bridge");
    if (status == 0) status = api.pcall(L, 0, 1, 0);
    result.status = status;
    if (Base(L) == base && Top(L) >= top + 8) ReadValue(Top(L) - 8, result);
    api.settop(L, index);
    if (Base(L) != base || Top(L) != top) result.status = Imbalance;
    return result;
}

}  // namespace LuaBridge

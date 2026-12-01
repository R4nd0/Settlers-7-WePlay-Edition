// Synthetic x86 checks for lua_bridge_core.h. No game, Lua VM or file is used:
// a fake lua_State with the reviewed LuaJIT layout and fake API functions.
#include <cstdio>
#include <cstring>
#include <string>
#include "lua_bridge_core.h"

namespace {
int failures = 0, checks = 0;
void Check(bool ok, int line) { ++checks; if (!ok) { ++failures; printf("Failed check %d (line %d)\n", checks, line); } }
#define CHECK(x) Check((x), __LINE__)

struct FakeString { uint32_t header[3]; uint32_t length; char bytes[64]; };
static_assert(offsetof(FakeString, length) == 12 && offsetof(FakeString, bytes) == 16, "GCstr layout");
struct Slot { uint32_t payload, tag; };
struct FakeState { unsigned char header[0x10]; Slot* base; Slot* top; Slot stack[32]; };
static_assert(offsetof(FakeState, base) == 0x10 && offsetof(FakeState, top) == 0x14, "lua_State layout");

FakeString message{{0, 0, 0}, 0, {}};
enum class Mode { String, Number, True, Nil, LoadError, RunError, Leak, Table } mode = Mode::String;
std::string seen_code;
const char* seen_chunk = nullptr;
int pcall_arguments = -1, pcall_results = -1;
void* expected_reader = reinterpret_cast<void*>(0x1234);

void PushString(FakeState* L, const char* text) {
    message.length = static_cast<uint32_t>(strlen(text));
    memcpy(message.bytes, text, message.length);
    L->top->payload = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&message));
    L->top->tag = 0xfffffffbu; ++L->top;
}

int __cdecl FakeLoad(void* state, void* reader, void* data, const char* chunk) {
    auto* L = static_cast<FakeState*>(state);
    auto* input = static_cast<LuaBridge::ReaderData*>(data);
    seen_code.assign(input->text, input->size); seen_chunk = chunk;
    if (reader != expected_reader) return 99;
    if (mode == Mode::LoadError) { PushString(L, "syntax error"); return 3; }
    L->top->payload = 0x7777; L->top->tag = 0xfffffff7u; ++L->top;  // function
    return 0;
}
int __cdecl FakePCall(void* state, int arguments, int results, int) {
    auto* L = static_cast<FakeState*>(state);
    pcall_arguments = arguments; pcall_results = results;
    --L->top;  // consume the function
    switch (mode) {
    case Mode::String: PushString(L, "hello"); return 0;
    case Mode::Number: { double v = 15.25; memcpy(L->top, &v, 8); ++L->top; return 0; }
    case Mode::True: L->top->tag = 0xfffffffdu; ++L->top; return 0;
    case Mode::Nil: L->top->tag = 0xffffffffu; ++L->top; return 0;
    case Mode::RunError: PushString(L, "boom"); return 2;
    case Mode::Leak: L->top->tag = 0xffffffffu; ++L->top; L->top->tag = 0xffffffffu; ++L->top; return 0;
    case Mode::Table: L->top->tag = 0xfffffff4u; ++L->top; return 0;
    default: return 0;
    }
}
bool broken_settop = false;
void __cdecl FakeSetTop(void* state, int index) {
    auto* L = static_cast<FakeState*>(state);
    L->top = L->base + index + (broken_settop ? 1 : 0);
}

LuaBridge::Result Run(Mode m, FakeState& L) {
    mode = m;
    const LuaBridge::Api api{&FakeLoad, &FakePCall, &FakeSetTop, expected_reader};
    return LuaBridge::Execute(api, &L, "return 1");
}

std::string Request(uint32_t magic, uint32_t version, uint32_t sequence, const std::string& code, int32_t extra = 0) {
    LuaBridge::RequestHeader h{magic, version, sequence, static_cast<uint32_t>(code.size() + extra)};
    return std::string(reinterpret_cast<const char*>(&h), sizeof(h)) + code;
}
}  // namespace

int main() {
    static FakeState L{};
    L.base = L.stack + 1; L.top = L.stack + 3;  // two existing values must survive
    L.stack[1] = {0xAAAA, 0xffffffffu}; L.stack[2] = {0xBBBB, 0xfffffffeu};
    Slot* const top = L.top;

    auto r = Run(Mode::String, L);
    CHECK(r.status == 0 && r.type == LuaBridge::String && r.payload == "hello");
    CHECK(L.top == top && L.stack[1].payload == 0xAAAA && L.stack[2].payload == 0xBBBB);
    CHECK(seen_code == "return 1" && strcmp(seen_chunk, "=s7-lab-bridge") == 0);
    CHECK(pcall_arguments == 0 && pcall_results == 1);
    r = Run(Mode::Number, L); double v = 0;
    CHECK(r.status == 0 && r.type == LuaBridge::Number && r.payload.size() == 8);
    memcpy(&v, r.payload.data(), 8); CHECK(v == 15.25 && L.top == top);
    r = Run(Mode::True, L);
    CHECK(r.type == LuaBridge::Boolean && r.payload == std::string(1, '\1') && L.top == top);
    r = Run(Mode::Nil, L); CHECK(r.status == 0 && r.type == LuaBridge::Nil && L.top == top);
    r = Run(Mode::Table, L); CHECK(r.status == 0 && r.type == LuaBridge::Other && L.top == top);
    r = Run(Mode::LoadError, L); CHECK(r.status == 3 && r.payload == "syntax error" && L.top == top);
    r = Run(Mode::RunError, L); CHECK(r.status == 2 && r.payload == "boom" && L.top == top);
    r = Run(Mode::Leak, L); CHECK(r.status == 0 && L.top == top);  // settop restores extra values
    broken_settop = true; r = Run(Mode::String, L); CHECK(r.status == LuaBridge::Imbalance); broken_settop = false;
    L.top = top;
    Slot* saved = L.top; L.top = L.base - 1; r = Run(Mode::String, L);
    CHECK(r.status == LuaBridge::Imbalance); L.top = saved;

    // Oversized string results are truncated and flagged.
    static unsigned char big[sizeof(uint32_t) * 4 + LuaBridge::MaxResult + 8];
    uint32_t long_length = LuaBridge::MaxResult + 5; memcpy(big + 12, &long_length, 4);
    Slot s{static_cast<uint32_t>(reinterpret_cast<uintptr_t>(big)), 0xfffffffbu};
    LuaBridge::Result t; LuaBridge::ReadValue(reinterpret_cast<uintptr_t>(&s), t);
    CHECK(t.type == (LuaBridge::String | LuaBridge::Truncated) && t.payload.size() == LuaBridge::MaxResult);

    uint32_t sequence = 0; std::string code;
    auto good = Request(LuaBridge::RequestMagic, 1, 7, "return 2");
    CHECK(LuaBridge::ParseRequest(good.data(), good.size(), sequence, code) && sequence == 7 && code == "return 2");
    CHECK(!LuaBridge::ParseRequest(good.data(), good.size() - 1, sequence, code));
    auto bad = Request(LuaBridge::RequestMagic ^ 1, 1, 7, "x"); CHECK(!LuaBridge::ParseRequest(bad.data(), bad.size(), sequence, code));
    bad = Request(LuaBridge::RequestMagic, 2, 7, "x"); CHECK(!LuaBridge::ParseRequest(bad.data(), bad.size(), sequence, code));
    bad = Request(LuaBridge::RequestMagic, 1, 0, "x"); CHECK(!LuaBridge::ParseRequest(bad.data(), bad.size(), sequence, code));
    bad = Request(LuaBridge::RequestMagic, 1, 7, ""); CHECK(!LuaBridge::ParseRequest(bad.data(), bad.size(), sequence, code));
    bad = Request(LuaBridge::RequestMagic, 1, 7, "x", 1); CHECK(!LuaBridge::ParseRequest(bad.data(), bad.size(), sequence, code));
    std::string huge(LuaBridge::MaxCode + 1, 'x');
    bad = Request(LuaBridge::RequestMagic, 1, 7, huge); CHECK(!LuaBridge::ParseRequest(bad.data(), bad.size(), sequence, code));
    CHECK(!LuaBridge::ParseRequest(good.data(), 10, sequence, code));

    LuaBridge::Result answer; answer.status = 2; answer.type = LuaBridge::String; answer.payload = "boom";
    const auto encoded = LuaBridge::EncodeResponse(9, answer);
    LuaBridge::ResponseHeader h{}; memcpy(&h, encoded.data(), sizeof(h));
    CHECK(encoded.size() == sizeof(h) + 4 && h.magic == LuaBridge::ResponseMagic && h.version == 1
        && h.sequence == 9 && h.status == 2 && h.type == LuaBridge::String && h.length == 4
        && encoded.substr(sizeof(h)) == "boom");

    printf("%s %d lua bridge checks\n", failures ? "FAIL" : "PASS", checks);
    return failures ? 1 : 0;
}

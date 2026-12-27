#pragma once
// dxwrapper 1.9.8700.25 (unchanged in 1.10.8800.25): the destructor of its
// texture object clears the back pointer of every surface left in its list.
// A surface object that was reused for another texture stays in the old list
// (SetTextureContainer never removes it), and the lookup table deletes all
// surfaces before all textures, only when the device goes away. Every entry
// this one instruction meets is therefore freed memory: the write is never
// right. It crashed the game while closing (2026-12-27). Leave it out.
#include <windows.h>
#include <cstring>

namespace WrapperTeardown {
constexpr DWORD Site=0xe6c6,Write=12; // module offset of the loop, offset of the write in it
constexpr unsigned char Loop[]{0x8b,0x46,0x2c,0x8b,0x08,0x51,0x8b,0x41,0x08,0x8d,0x4e,0x28,0xc7,0x40,0x4c,0,0,0,0,0x8d,0x45,0xec,0x50};
constexpr unsigned char Nothing[]{0x0f,0x1f,0x80,0,0,0,0}; // one nop of the same seven bytes
// The caller has identified the module by its file hash. Main thread, before the device goes away.
inline bool Repair(HMODULE wrapper){
    if(!wrapper)return false;
    auto* const loop=reinterpret_cast<unsigned char*>(wrapper)+Site;auto* const write=loop+Write;
    unsigned char wanted[sizeof(Loop)];std::memcpy(wanted,Loop,sizeof(Loop));std::memcpy(wanted+Write,Nothing,sizeof(Nothing));
    unsigned char now[sizeof(Loop)]{};SIZE_T read=0;
    if(!ReadProcessMemory(GetCurrentProcess(),loop,now,sizeof(now),&read)||read!=sizeof(now))return false;
    if(!std::memcmp(now,wanted,sizeof(now)))return true;
    if(std::memcmp(now,Loop,sizeof(now)))return false;
    DWORD before=0,unused=0;if(!VirtualProtect(write,sizeof(Nothing),PAGE_EXECUTE_READWRITE,&before))return false;
    std::memcpy(write,Nothing,sizeof(Nothing));
    const bool restored=VirtualProtect(write,sizeof(Nothing),before,&unused)!=FALSE;
    FlushInstructionCache(GetCurrentProcess(),write,sizeof(Nothing));
    return restored&&!std::memcmp(loop,wanted,sizeof(wanted));
}
}

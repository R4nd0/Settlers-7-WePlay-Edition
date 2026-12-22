#pragma once
#include "ui_rotation_program.h"
#include <windows.h>
#include <bcrypt.h>
#include <d3d9.h>
#include <cstdint>
#include <cstring>
#include <vector>

// Minimap paths and crosshairs displaced into the world picture on screens wider than 3276 pixels
// (docs/UI-ROTATION-CENTER-FIX.md). The Vision engine DLL is the same file in all three editions; its one
// CreateVertexShader call gets the corrected program for exactly the original GUI shader. Every other shader, and
// this one after any mismatch or failure, is created as before. Visual only: a refused install never stops the game.
namespace UiRotationEngine {
inline constexpr size_t OriginalWords=121,PatchedWords=168;
inline constexpr uint32_t TimeDateStamp=0x4b767b9b;
inline constexpr uintptr_t GuardAt=0x6fb9c,CallAt=0x6fba4;
inline constexpr size_t CallSize=8;
inline constexpr unsigned char Guard[]={
    0x8b,0x57,0x1c, 0x8b,0x08, 0x56, 0x52, 0x50,              // mov edx,[edi+1c]; mov ecx,[eax]; push out,code,device
    0x8b,0x81,0x6c,0x01,0x00,0x00, 0xff,0xd0,                 // mov eax,[ecx+16c]; call eax
    0x85,0xc0, 0x74,0x2a, 0x85,0xdb, 0x74,0x22};              // the HRESULT is all the caller uses
inline constexpr unsigned char OriginalHash[32]={
    0x0f,0xaf,0xd8,0x56,0x4b,0x81,0x2e,0xf5,0xd8,0x60,0x93,0x29,0x05,0x2d,0xf4,0xbe,
    0x74,0x1f,0x01,0x5c,0x3c,0x3b,0x51,0xb0,0x94,0x64,0x20,0xe0,0xfe,0x68,0x80,0xf3};
inline constexpr unsigned char PatchedHash[32]={
    0xff,0xa1,0x68,0x4d,0xd3,0x1f,0x91,0xe2,0xc3,0x71,0xf0,0x26,0x31,0x09,0xd3,0x2b,
    0xba,0xad,0x5e,0x05,0x55,0x96,0x00,0xc6,0xec,0xa2,0x76,0xa2,0xef,0x1e,0x73,0x04};
inline bool Matches(const uint32_t* words,size_t count,const unsigned char (&expected)[32]) {
    unsigned char digest[32]{};
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<uint32_t*>(words)),
        static_cast<ULONG>(count*4),digest,sizeof(digest))>=0 && !memcmp(digest,expected,sizeof(digest));
}
// Direct3D programs carry no length: walk the instructions, never past the END token or the length looked for.
inline bool OriginalLength(const uint32_t* code) {
    if(!code || code[0]!=0xfffe0300u)return false;
    for(size_t at=1;at<OriginalWords;) {
        const unsigned op=code[at]&0xffffu;
        if(op==0xffffu)return at+1==OriginalWords;
        at+=1+(op==0xfffeu?(code[at]>>16)&0x7fffu:(code[at]>>24)&15u);
    }
    return false;
}
inline bool Corrected(const uint32_t* code,std::vector<uint32_t>& corrected) noexcept {
    try {
        corrected.clear();
        if(!OriginalLength(code) || !Matches(code,OriginalWords,OriginalHash))return false;
        if(UiRotationProgram::Patch({code,code+OriginalWords},corrected) && corrected.size()==PatchedWords
            && Matches(corrected.data(),PatchedWords,PatchedHash))return true;
    } catch(...) {}
    corrected.clear();
    return false;
}
inline LONG created=0;
inline HRESULT STDMETHODCALLTYPE Create(IDirect3DDevice9* device,const DWORD* code,IDirect3DVertexShader9** output) noexcept {
    static_assert(sizeof(DWORD)==sizeof(uint32_t));
    std::vector<uint32_t> corrected;
    if(output && Corrected(reinterpret_cast<const uint32_t*>(code),corrected)) {
        IDirect3DVertexShader9* shader=nullptr;
        if(SUCCEEDED(device->CreateVertexShader(reinterpret_cast<const DWORD*>(corrected.data()),&shader)) && shader) {
            *output=shader;
            InterlockedIncrement(&created);
            return D3D_OK;
        }
    }
    return device->CreateVertexShader(code,output);
}
inline bool Install(unsigned char* module) noexcept {
    if(!module)return false;
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<64 || dos->e_lfanew>4096)return false;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS32*>(module+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_I386
        || nt->FileHeader.TimeDateStamp!=TimeDateStamp || nt->OptionalHeader.SizeOfImage<GuardAt+sizeof(Guard)
        || memcmp(module+GuardAt,Guard,sizeof(Guard)))return false;
    auto* at=module+CallAt;
    unsigned char call[CallSize]{0xe8,0,0,0,0,0x90,0x90,0x90};
    const auto relative=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Create)-reinterpret_cast<uintptr_t>(at)-5);
    memcpy(call+1,&relative,4);
    DWORD old=0,ignored=0;
    if(!VirtualProtect(at,CallSize,PAGE_EXECUTE_READWRITE,&old))return false;
    memcpy(at,call,CallSize);
    FlushInstructionCache(GetCurrentProcess(),at,CallSize);
    VirtualProtect(at,CallSize,old,&ignored);
    return true;
}
inline bool Install() noexcept {
    // The experimental D3D9On12 renderer finds the interface pass by the identity of the original program.
    wchar_t renderer[16]{};
    if(GetEnvironmentVariableW(L"WEPLAY_D3D9_RENDERER",renderer,16)==4 && !_wcsicmp(renderer,L"on12"))return false;
    return Install(reinterpret_cast<unsigned char*>(GetModuleHandleW(L"vBase90.dll")));
}
}

// The level of detail parts of the History adapter for Gold (docs/REMASTER-LOD.md, REMASTER-GROUND.md): dissolve, fine
// ground, marks of small things, shadow casters. The parts themselves are shared source. Here stands what they expect
// around them: one table from the Ubisoft address to Gold's, and small functions where Gold's compiler hands over
// arguments in registers. Included inside gold_startup.cpp's own namespace, behind AddBytes.
namespace gold_render {
struct Patch {
    uintptr_t va;                                                                // in the Gold image
    unsigned char original[6];
    const void* replacement;
    bool pointer_slot = false;
    unsigned char raw_length = 0;
};
enum Error { InvalidConfiguration, ChangedCallsite };
void SetError(Error) {}                                                          // the start ends without a patch either way
bool VisualFlag(const wchar_t* name, bool& enabled) { return GoldVisualFlag(name, enabled); }
uintptr_t NativeVA(uintptr_t va) { return image + va - 0x400000; }
template<typename T> T Native(uintptr_t va) { return reinterpret_cast<T>(NativeVA(va)); }
unsigned char* PatchAddress(const Patch& patch) { return Native<unsigned char*>(patch.va); }

struct Place { uintptr_t ubisoft, gold; };
constexpr Place Places[] = {
    // Things of the renderers: the scene, cell versions, models of the map, cells of rocks, index buffer, trees, clock.
    {0x13799c0,0x10e6818}, {0x13799d0,0x10e682c}, {0x13799d8,0x10e6834}, {0x1379ef8,0x10e6fb0}, {0x137a028,0x10e6e34},
    {0x137a254,0x10e6e6c}, {0x1379e90,0x10e6df0},
    // Constants: rings of cells, draws of the trees, shadow of a rock, distances of the groups.
    {0x1120a70,0xf1edb8}, {0x1120690,0xf1f538}, {0x115e8f8,0xf62a10}, {0x115eafc,0xf629bc}, {0x115eaf0,0xf62e60}, {0x115eaf4,0xf6262c},
};
constexpr uintptr_t Gold(uintptr_t ubisoft) { for (const auto& place : Places) if (place.ubisoft == ubisoft) return place.gold; return 0; }

// Engine functions, called by the shared source as in the History editions: object in ECX, arguments on the stack.
// Offsets from the image: the addresses of the Gold image less 0x400000.
__declspec(naked) void CallSelectLod() {                                         // node; squared distance, scale
    __asm {
        movss xmm1, dword ptr [esp+4]
        movss xmm0, dword ptr [esp+8]
        mov eax, image
        add eax, 3c4b20h
        call eax
        ret 8
    }
}
__declspec(naked) void CallAddCombo() {                                          // renderer; object, camera, passes
    __asm {
        pop eax
        push ecx
        push eax
        mov eax, image
        add eax, 3d1150h
        jmp eax
    }
}
__declspec(naked) void CallCollectModels() {
    __asm {
        mov eax, ecx
        mov ecx, image
        add ecx, 3d18a0h
        jmp ecx
    }
}
__declspec(naked) void CallCollectRocks() {
    __asm {
        mov eax, ecx
        mov ecx, image
        add ecx, 485580h
        jmp ecx
    }
}
__declspec(naked) void CallCollectCliffs() {
    __asm {
        pop eax
        push ecx
        push eax
        mov eax, image
        add eax, 481560h
        jmp eax
    }
}
__declspec(naked) void CallAddRock() {                                           // renderer; node, place, camera, scale, size, flag, passes
    __asm {
        push ebp
        mov ebp, esp
        push dword ptr [ebp+20h]
        push dword ptr [ebp+1ch]
        push dword ptr [ebp+18h]
        push dword ptr [ebp+14h]
        push dword ptr [ebp+0ch]
        push ecx
        mov ecx, [ebp+8]
        mov edx, image
        add edx, 485270h
        mov eax, [ebp+10h]
        call edx
        pop ebp
        ret 1ch
    }
}
__declspec(naked) void CallAddFarRocks() {                                       // groups; cell, passes
    __asm {
        push ebp
        mov ebp, esp
        push dword ptr [ebp+0ch]
        mov eax, [ebp+8]
        mov edx, ecx
        mov ecx, image
        add ecx, 49d650h
        call ecx
        pop ebp
        ret 8
    }
}
__declspec(naked) void CallReadLimit() {                                         // file; section, name, otherwise
    __asm {
        push ebp
        mov ebp, esp
        push dword ptr [ebp+10h]
        push dword ptr [ebp+0ch]
        push ecx
        mov edx, [ebp+8]
        mov eax, image
        add eax, 20210h
        call eax
        pop ebp
        ret 0ch
    }
}
__declspec(naked) void CallSort() {                                              // nothing; begin, end
    __asm {
        mov eax, [esp+8]
        sub eax, [esp+4]
        sar eax, 4
        push eax
        push dword ptr [esp+0ch]
        push dword ptr [esp+0ch]
        mov eax, image
        add eax, 3b7fd0h
        call eax
        add esp, 0ch
        ret 8
    }
}
__declspec(naked) void CallChooseGround() {                                      // renderer
    __asm {
        pop eax
        push ecx
        push eax
        mov eax, image
        add eax, 440e30h
        jmp eax
    }
}
__declspec(naked) void CallUpdateCell() {                                        // map; cell, changed
    __asm {
        pop eax
        push ecx
        push eax
        mov eax, image
        add eax, 357030h
        jmp eax
    }
}
unsigned char* __cdecl Scene() { return *Native<unsigned char**>(0x10e6818); }

template<uintptr_t Ubisoft> const void* Function() { return nullptr; }
template<> const void* Function<0x8c95f0>() { return reinterpret_cast<const void*>(&CallSelectLod); }
template<> const void* Function<0x8d52a0>() { return reinterpret_cast<const void*>(&CallAddCombo); }
template<> const void* Function<0x8d5990>() { return reinterpret_cast<const void*>(&CallCollectModels); }
template<> const void* Function<0x971670>() { return reinterpret_cast<const void*>(&CallCollectRocks); }
template<> const void* Function<0x96e540>() { return reinterpret_cast<const void*>(&CallCollectCliffs); }
template<> const void* Function<0x971380>() { return reinterpret_cast<const void*>(&CallAddRock); }
template<> const void* Function<0x984610>() { return reinterpret_cast<const void*>(&CallAddFarRocks); }
template<> const void* Function<0x4ebf20>() { return reinterpret_cast<const void*>(&CallReadLimit); }
template<> const void* Function<0x8bda20>() { return reinterpret_cast<const void*>(&CallSort); }
template<> const void* Function<0x938c70>() { return reinterpret_cast<const void*>(&CallChooseGround); }
template<> const void* Function<0x7fa3a0>() { return reinterpret_cast<const void*>(&CallUpdateCell); }
template<> const void* Function<0x8a5620>() { return reinterpret_cast<const void*>(&Scene); }
constexpr uintptr_t Functions[] = {0x8c95f0,0x8d52a0,0x8d5990,0x971670,0x96e540,0x971380,0x984610,0x4ebf20,0x8bda20,0x938c70,0x7fa3a0,0x8a5620};
constexpr bool IsFunction(uintptr_t ubisoft) { for (const uintptr_t known : Functions) if (known == ubisoft) return true; return false; }
template<typename T, uintptr_t Ubisoft> T Engine() {
    static_assert(IsFunction(Ubisoft) || Gold(Ubisoft) != 0, "this address has no place in the Gold image yet");
    if constexpr (IsFunction(Ubisoft)) return reinterpret_cast<T>(const_cast<void*>(Function<Ubisoft>()));
    else return Native<T>(Gold(Ubisoft));
}

#include "shadow_casters.inc"
#include "ground_level.inc"
#include "keep_props.inc"
#include "rock_shading.inc"
#include "lod_dissolve.inc"

bool AppendTo(std::vector<::Patch>& patches) {
    std::vector<const Patch*> selected;
    if (!AppendShadowCasters(selected) || !ground_level::Append(selected) || !keep_props::Append(selected) || !rock_shading::Append(selected) || !lod_sites::Append(selected)) return false;
    for (const auto* patch : selected) {
        unsigned char after[5] = {0xe8};
        size_t size = 5;
        if (patch->pointer_slot) { size = 4; memcpy(after, &patch->replacement, 4); }
        else if (patch->raw_length) { size = patch->raw_length; memcpy(after, patch->replacement, size); }
        else {
            const uint32_t relative = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(patch->replacement) - (NativeVA(patch->va) + 5));
            memcpy(after + 1, &relative, 4);
        }
        if (!AddBytes(patches, patch->va - 0x400000, patch->original, after, size)) return false;
    }
    return true;
}
}

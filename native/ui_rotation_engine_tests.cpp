// The engine call site, its stack contract and the shader selection. No game code or original shader is included.
#include "ui_rotation_engine.h"
#include <cstdio>
#include <cstdlib>
namespace {
unsigned checks=0;
void Check(bool value,const char* text){++checks;if(!value){std::printf("FAIL ui rotation engine: %s\n",text);std::exit(1);}}
struct Device{void** table;const DWORD* code=nullptr;unsigned creates=0;HRESULT result=D3D_OK;};
HRESULT STDMETHODCALLTYPE Create(Device* device,const DWORD* code,void** output){
    device->code=code;++device->creates;*output=device;return device->result;
}
// The shape the engine code around the site has: esi=out, edi+1c=code, eax=device; answers eax.
__declspec(naked) HRESULT __cdecl Run(void*,void*,void*,void*){
    __asm{
        push ebx
        push esi
        push edi
        push ebp
        mov ebp,esp
        mov eax,[ebp+20]
        mov edi,[ebp+24]
        mov esi,[ebp+28]
        mov ecx,[ebp+32]
        xor ebx,ebx
        call ecx
        cmp esp,ebp
        je balanced
        mov eax,0x80004005
        mov esp,ebp
    balanced:
        pop ebp
        pop edi
        pop esi
        pop ebx
        ret
    }
}
}
int main(){
    using namespace UiRotationEngine;
    static_assert(sizeof(Guard)==24 && Guard[CallAt-GuardAt]==0x8b);
    const size_t size=0x70000;
    auto* module=static_cast<unsigned char*>(VirtualAlloc(nullptr,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    Check(module!=nullptr,"module fixture");
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(module);dos->e_magic=IMAGE_DOS_SIGNATURE;dos->e_lfanew=128;
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(module+128);nt->Signature=IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine=IMAGE_FILE_MACHINE_I386;nt->FileHeader.TimeDateStamp=TimeDateStamp;nt->OptionalHeader.SizeOfImage=size;
    std::memcpy(module+GuardAt,Guard,sizeof(Guard));
    module[CallAt+CallSize]=0xc3;                              // return where the engine tests the HRESULT
    Check(!Install(nullptr) && !Install(module),"no engine module; changed code after the call");
    module[CallAt+CallSize]=Guard[CallAt+CallSize-GuardAt];
    nt->FileHeader.TimeDateStamp^=1;Check(!Install(module),"another engine build");nt->FileHeader.TimeDateStamp^=1;
    module[GuardAt]^=1;Check(!Install(module),"changed code before the call");module[GuardAt]^=1;
    Check(!std::memcmp(module+GuardAt,Guard,sizeof(Guard)),"a refused install changes nothing");
    DWORD old=0;Check(VirtualProtect(module+0x6f000,0x1000,PAGE_EXECUTE_READ,&old)!=0,"code protection");
    Check(Install(module) && module[CallAt]==0xe8 && module[CallAt+5]==0x90 && !Install(module),"installed once");
    MEMORY_BASIC_INFORMATION page{};
    Check(VirtualQuery(module+CallAt,&page,sizeof(page)) && page.Protect==PAGE_EXECUTE_READ,"protection restored");
    Check(!std::memcmp(module+GuardAt,Guard,CallAt-GuardAt)
        && !std::memcmp(module+CallAt+CallSize,Guard+(CallAt-GuardAt)+CallSize,sizeof(Guard)-(CallAt-GuardAt)-CallSize),"only the call changed");
    Check(VirtualProtect(module+0x6f000,0x1000,PAGE_EXECUTE_READWRITE,&old)!=0,"fixture return");module[CallAt+CallSize]=0xc3;
    void* table[119]{};table[91]=reinterpret_cast<void*>(&::Create);
    Device device{table};
    std::vector<uint32_t> program{0xfffe0300u};
    for(int i=0;i<19;++i)program.insert(program.end(),{0x05000051u,0xa00f0000u,0u,0u,0u,0u});
    program.insert(program.end(),{0x02000001u,0xe00f0000u,0x90e40000u,0x0000ffffu});
    program.resize(118);program.insert(program.end(),{0x0000ffffu});
    struct{unsigned char before[0x1c];const void* code;}engine{};
    void* output=nullptr;
    for(HRESULT result:{D3D_OK,static_cast<HRESULT>(D3DERR_INVALIDCALL)}){
        device.result=result;output=nullptr;engine.code=program.data();
        const auto before=device.creates;
        Check(Run(&device,&engine,&output,module+GuardAt)==result && output==&device && device.creates==before+1
            && device.code==reinterpret_cast<const DWORD*>(program.data()),"every other program is passed through once, with its result");
    }
    std::vector<uint32_t> same{0xfffe0300u,0x0076fffeu};       // 121 words long, another content
    same.resize(120);same.push_back(0x0000ffffu);
    std::vector<uint32_t> corrected;
    Check(OriginalLength(same.data()) && !Corrected(same.data(),corrected) && corrected.empty(),"the length alone does not select");
    same[0]=0xffff0300u;Check(!OriginalLength(same.data()),"a pixel program");
    same[0]=0xfffe0300u;same[1]=0x7ffffffeu;Check(!OriginalLength(same.data()),"an instruction beyond the length looked for");
    Check(!OriginalLength(nullptr) && !created,"no program");
    std::printf("PASS %u interface rotation checks: engine call site, stack, protection and shader selection; no game code executed.\n",checks);
}

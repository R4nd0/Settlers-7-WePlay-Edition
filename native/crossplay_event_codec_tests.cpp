// Synthetic ABI and rejection checks; no original game function is called.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "crossplay_guarded_read.h"
#include "crossplay_participant.cpp"
#include "crossplay_event_codec.h"
#include "crossplay_history_role.h"
#include "crossplay_session_config_codec.h"
#include "crossplay_ready_codec.h"
#include "crossplay_ready_state_codec.h"
#include <cstdio>
#include <cstdlib>
#include <thread>

extern "C" __declspec(dllexport) uint32_t __cdecl WePlayCodecTablesOracle(uint32_t value) {
    const auto edition=static_cast<Crossplay::Edition>(value);
    return CrossplayNativeCodec::Detail::Tables(CrossplayNativeCodec::Detail::ChatPin(edition),edition)?1u:0u;
}
extern "C" __declspec(dllexport) uint32_t __cdecl WePlayHistoryRoleMethodsOracle(uint32_t value) {
    return CrossplayNative::HistoryRoleDetail::Methods(static_cast<Crossplay::Edition>(value))?1u:0u;
}
extern "C" __declspec(dllexport) uint32_t __cdecl WePlaySessionConfigMethodsOracle(uint32_t value) {
    return CrossplayNativeCodec::SessionConfigDetail::Methods(static_cast<Crossplay::Edition>(value))?1u:0u;
}
extern "C" __declspec(dllexport) uint32_t __cdecl WePlayReadyMethodsOracle(uint32_t value) {
    return CrossplayNativeCodec::ReadyDetail::Methods(static_cast<Crossplay::Edition>(value))?1u:0u;
}
extern "C" __declspec(dllexport) uint32_t __cdecl WePlayReadyStateMethodsOracle(uint32_t value) {
    return CrossplayNativeCodec::ReadyStateDetail::Methods(static_cast<Crossplay::Edition>(value))?1u:0u;
}
extern "C" __declspec(dllexport) void* __cdecl WePlayGoldConfigCtorOracle(uintptr_t address,const void* map,void* output,uint32_t source,const void* save,const void* slots) {
    return CrossplayNativeCodec::SessionConfigDetail::GoldConstruct(address,map,output,source,save,slots);
}

namespace {
unsigned checks=0;
void Check(bool value,const char* why) {++checks;if(!value){std::fprintf(stderr,"FAIL %s\n",why);std::exit(1);}}
uintptr_t visitor_seen=0,event_seen=0,name_seen=0,ecx_seen=1;
uint32_t flags_seen=1;
uintptr_t config_args[5]{};
__declspec(naked) void ConfigConstructor() {
    __asm {
        mov config_args,ecx
        mov eax,[esp+4]
        mov config_args+4,eax
        mov edx,[esp+8]
        mov config_args+8,edx
        mov edx,[esp+12]
        mov config_args+12,edx
        mov edx,[esp+16]
        mov config_args+16,edx
        ret 16
    }
}
__declspec(naked) void Constructor() {
    __asm { mov dword ptr [eax],12345678h }
    __asm { ret }
}
__declspec(naked) void Writer() {
    __asm {
        mov visitor_seen,esi
        mov event_seen,edi
        mov eax,[esp+4]
        mov name_seen,eax
        mov eax,[esp+8]
        mov flags_seen,eax
        ret 8
    }
}
__declspec(naked) void Reader() {
    __asm {
        mov visitor_seen,edi
        mov ecx_seen,ecx
        mov eax,[esp+4]
        mov name_seen,eax
        mov eax,87654321h
        ret 4
    }
}
void GoldAbi(bool reading) {
    auto write=&CrossplayNativeCodec::Detail::GoldWrite;
    auto read=&CrossplayNativeCodec::Detail::GoldRead;
    const uintptr_t entry=reinterpret_cast<uintptr_t>(reading?Reader:Writer);
    uintptr_t before=0,after=0,observed_bx=0,observed_si=0,observed_di=0,result=0;
    if(reading) {
        __asm {
            pushad
            mov ebx,12345678h
            mov esi,34567890h
            mov edi,456789abh
            mov before,esp
            push 789abcdeh
            push 56789abch
            push entry
            call read
            add esp,12
            mov result,eax
            mov after,esp
            mov observed_bx,ebx
            mov observed_si,esi
            mov observed_di,edi
            popad
        }
    } else {
        __asm {
            pushad
            mov ebx,12345678h
            mov esi,34567890h
            mov edi,456789abh
            mov before,esp
            push 789abcdeh
            push 6789abcdh
            push 56789abch
            push entry
            call write
            add esp,16
            mov after,esp
            mov observed_bx,ebx
            mov observed_si,esi
            mov observed_di,edi
            popad
        }
    }
    Check(before==after,"custom Gold codec callee stack cleanup");
    Check(observed_bx==0x12345678 && observed_si==0x34567890 && observed_di==0x456789ab,"codec wrapper retains nonvolatiles");
    Check(visitor_seen==0x56789abc && name_seen==0x789abcde,"native visitor and field-name arguments");
    Check(reading?(result==0x87654321 && !ecx_seen):(event_seen==0x6789abcd && !flags_seen),"native read result/context or write object/flags");
}
void ReadySourcePolicy(Crossplay::Edition edition) {
    const auto pin=CrossplayNativeCodec::ReadyDetail::Pin(edition);unsigned char object[0x18]{};
    memcpy(object,&pin.event_vt,4);CrossplayChat::Put(object+4,CrossplayReady::Type);
    object[12]=1;CrossplayChat::Put(object+0x10,2);
    auto source=[&]{return CrossplayNativeCodec::ReadyDetail::Source(pin,object,0);};
    Check(source(),"actual zero History CID and native slot 2 allowed for Ready request");
    object[0x14]=1;Check(source(),"actual request header is independent of unused native tail");
    object[0x14]=255;Check(source(),"uninitialized History ReadyState is never read or serialized");object[0x14]=0;
    CrossplayChat::Put(object+0x10,UINT32_MAX);Check(source(),"uninitialized History NetworkSlot is never interpreted as a target");CrossplayChat::Put(object+0x10,2);
    CrossplayChat::Put(object+8,42);Check(!source(),"foreign source CID excluded before serializer");CrossplayChat::Put(object+8,0);
    object[12]=0;Check(!source(),"wrong native queue excluded");object[12]=1;
    object[4]^=1;Check(!source(),"wrong native type excluded");object[4]^=1;
    object[0]^=1;Check(!source(),"foreign event vtable excluded");object[0]^=1;
    Check(!CrossplayNativeCodec::ReadyDetail::Source(pin,nullptr,0),"unreadable native request excluded");
    Check(!CrossplayNativeCodec::ReadyDetail::Source(pin,object,UINT32_MAX),"sentinel guest excluded");
}
void ConfigSourcePolicy(Crossplay::Edition edition) {
    struct NativeString {const char* data;uint32_t capacity,length,extra;};
    struct Slot {uint32_t state;unsigned char ready,pad1[3];uint32_t slot;unsigned char privacy,pad2[3];uint32_t station,extra;};
    static_assert(sizeof(Slot)==24 && sizeof(NativeString)==16,"source policy fixture layout");
    const auto pin=CrossplayNativeCodec::SessionConfigDetail::Pin(edition);
    const CrossplaySessionConfig::Connections ids{42,0};
    unsigned char object[0x40]{};Slot slots[8]{};
    for(unsigned i=0;i<8;++i){slots[i].state=i<2?4u:0u;slots[i].slot=i<2?i+1:UINT32_MAX;}
    slots[0].ready=1;
    const char map[]="Maps/Skirmish/Monhaim";
    NativeString native_map{map,sizeof(map),sizeof(map)-1,0},save{};
    memcpy(object,&pin.event_vt,4);CrossplayChat::Put(object+4,CrossplaySessionConfig::Type);CrossplayChat::Put(object+8,ids.host);object[12]=1;
    memcpy(object+0x10,&native_map,16);memcpy(object+0x20,&save,16);
    uintptr_t vector[]={reinterpret_cast<uintptr_t>(slots),reinterpret_cast<uintptr_t>(slots)+sizeof(slots),reinterpret_cast<uintptr_t>(slots)+sizeof(slots)};
    const size_t offset=pin.gold?0x34:0x30;memcpy(object+offset,vector,12);
    auto source=[&]{return CrossplayNativeCodec::SessionConfigDetail::Source(pin,object,ids);};
    Check(source(),"bounded native source retains actual Ready with empty unused slots");
    slots[0].ready=2;Check(!source(),"nonboolean native Ready rejected before serializer");slots[0].ready=1;
    slots[1].station=1;Check(!source(),"unmapped nonzero Station rejected before serializer");slots[1].station=0;
    slots[2].state=4;Check(!source(),"unsupported third native participant rejected");slots[2].state=0;
    slots[1].slot=1;Check(!source(),"duplicate native network slot rejected");slots[1].slot=2;
    slots[1].state=3;Check(source(),"original intermediate confirmation state retained");slots[1].state=4;
    slots[2].state=2;slots[2].ready=1;slots[2].slot=3;Check(source(),"original AI slot retained");
    slots[2]={};slots[2].slot=UINT32_MAX;slots[3].state=5;Check(source(),"original closed slot retained");slots[3].state=0;
    vector[1]=vector[0]+sizeof(slots)-1;memcpy(object+offset,vector,12);Check(!source(),"partial native slot vector rejected");
    vector[1]=vector[0]+sizeof(slots);vector[2]=vector[0]+3*sizeof(slots);memcpy(object+offset,vector,12);Check(!source(),"unbounded native capacity rejected");
    vector[2]=vector[1];memcpy(object+offset,vector,12);
    native_map.length=UINT32_MAX;memcpy(object+0x10,&native_map,16);Check(!source(),"unbounded source string rejected before native writer");
    native_map.length=sizeof(map)-1;native_map.capacity=1;memcpy(object+0x10,&native_map,16);Check(!source(),"short native string capacity rejected");
    native_map.capacity=sizeof(map);memcpy(object+0x10,&native_map,16);
    save=native_map;memcpy(object+0x20,&save,16);Check(!source(),"resume save path cannot use fresh config route");
    using CrossplayNativeCodec::SessionConfigDetail::ForgetSave;
    char old_save[]="Savegames/MPSave";
    save={old_save,sizeof(old_save),sizeof(old_save)-1,7};memcpy(object+0x20,&save,16);
    Check(!source() && ForgetSave(object+0x20) && source(),"save of an earlier match forgotten for a fresh room");
    memcpy(&save,object+0x20,16);
    Check(save.data==old_save && save.capacity==sizeof(old_save) && !save.length && !save.extra && !old_save[0],"save storage stays with the game");
    Check(ForgetSave(object+0x20) && source(),"no save left to forget");
    save.length=4;save.capacity=2;memcpy(object+0x20,&save,16);Check(!ForgetSave(object+0x20) && !ForgetSave(nullptr),"unreadable save text left alone");
    save={};memcpy(object+0x20,&save,16);Check(source(),"source fixture restored without game calls");
}
}
int main() {
    uint32_t output=0;CrossplayNativeCodec::Detail::GoldCtor(reinterpret_cast<uintptr_t>(Constructor),&output);
    Check(output==0x12345678,"Gold stream constructor uses EAX output");GoldAbi(false);GoldAbi(true);
    auto* config_result=CrossplayNativeCodec::SessionConfigDetail::GoldConstruct(reinterpret_cast<uintptr_t>(ConfigConstructor),reinterpret_cast<void*>(11),reinterpret_cast<void*>(22),33,reinterpret_cast<void*>(44),reinterpret_cast<void*>(55));
    Check(config_result==reinterpret_cast<void*>(22) && config_args[0]==11 && config_args[1]==22 && config_args[2]==33
        && config_args[3]==44 && config_args[4]==55,"Gold configuration constructor retains custom ECX/stack ABI and original output");
    using CrossplayNativeCodec::Detail::Readable;
    Check(!Readable(nullptr,1) && !Readable(&output,0) && !Readable(reinterpret_cast<void*>(UINTPTR_MAX-1),4),"native range exclusions");
    auto* pages=static_cast<unsigned char*>(VirtualAlloc(nullptr,8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));Check(pages!=nullptr,"owned guard-page allocation");
    using CrossplayNativeCodec::ReadyStateDetail::WritableReadyRow;
    Check(WritableReadyRow(pages),"owned preparation Ready field writable");
    pages[0x71]=2;Check(!WritableReadyRow(pages),"noncanonical preparation state excluded");pages[0x71]=0;
    DWORD previous=0;Check(VirtualProtect(pages+4096,4096,PAGE_READONLY,&previous)!=FALSE,"owned Ready target page protection");
    Check(!WritableReadyRow(pages+4096-0x71),"readable row beginning on writable page cannot authorize a read-only Ready field");
    Check(!WritableReadyRow(nullptr) && !WritableReadyRow(reinterpret_cast<unsigned char*>(UINTPTR_MAX-1)),"Ready row null and wrap rejected");
    Check(VirtualProtect(pages+4096,4096,PAGE_NOACCESS,&previous)!=FALSE,"owned guard-page protection");
    Check(Readable(pages,4096) && !Readable(pages+4094,4) && !Readable(pages+4096,1),"unreadable native spans excluded");
    using CrossplayPages::Present;
    Check(Present(pages,4096) && !Present(pages+4094,4) && !Present(pages+4096,1),"page check excludes unreadable spans");
    Check(!Present(nullptr,1) && !Present(pages,0) && !Present(reinterpret_cast<void*>(UINTPTR_MAX-1),4),"page check range exclusions");
    {
        auto* fresh=static_cast<unsigned char*>(VirtualAlloc(nullptr,20*4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));DWORD was=0;
        Check(fresh && !Present(fresh,1) && Readable(fresh,1),"a page never touched is left to VirtualQuery");
        if(fresh){
            memset(fresh,1,20*4096);SetLastError(1234);
            Check(Present(fresh,16*4096) && GetLastError()==1234,"sixteen pages, last error kept");
            Check(!Present(fresh+1,16*4096) && Readable(fresh+1,16*4096),"longer spans are left to VirtualQuery");
            Check(VirtualProtect(fresh,4096,PAGE_READWRITE|PAGE_GUARD,&was) && !Present(fresh,1) && !Readable(fresh,1),"a guard page stays unreadable");
            Check(VirtualProtect(fresh,4096,PAGE_EXECUTE,&was) && !Readable(fresh,1),"an execute-only page stays unreadable");
            VirtualFree(fresh,0,MEM_RELEASE);
        }
        Check(!Present(fresh,1) && !Readable(fresh,1),"released memory is unreadable");
    }
    {
        using CrossplayGuardedRead::Word;using CrossplayGuardedRead::Copy;const auto at=reinterpret_cast<uintptr_t>(pages);
        {   // Touch: every page of the range counts, also one in the middle
            using CrossplayGuardedRead::Touch;DWORD kept=0;
            auto* three=static_cast<unsigned char*>(VirtualAlloc(nullptr,12288,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
            Check(three && Touch(three,12288) && Touch(three+4095,2) && Touch(three+12287,1),"touch reads whole committed pages");
            Check(!Touch(nullptr,4) && !Touch(three,0) && !Touch(UINTPTR_MAX-1,4),"touch bounds");
            Check(VirtualProtect(three+4096,4096,PAGE_NOACCESS,&kept)!=FALSE && !Touch(three,12288) && !Touch(three+4095,2)
                && Touch(three,4096) && Touch(three+8192,4096),"touch finds a closed page in the middle");
            Check(VirtualFree(three,0,MEM_RELEASE)!=FALSE && !Touch(three,4),"touch refuses released memory");
        }
        uint32_t value=7;unsigned char bytes[8]{};const uint32_t known=0x12345678;memcpy(pages+4092,&known,4);SetLastError(1234);
        Check(Word(at+4092,value) && value==known && GetLastError()==1234,"guarded read of the last word, last error kept");
        value=7;Check(!Word(at+4094,value) && !Word(at+4096,value) && value==7 && GetLastError()==1234,"guarded read stops at an unreadable page");
        Check(!Word(0,value) && !Word(0xffff,value) && !Word(UINT32_MAX-2,value) && value==7,"guarded read range exclusions");
        Check(Copy(bytes,at+4088,8) && !memcmp(bytes,pages+4088,8) && !Copy(bytes,at+4092,8),"guarded copy stops at an unreadable page");
        Check(!Copy(bytes,0,4) && !Copy(bytes,at,0) && !Copy(bytes,UINTPTR_MAX-1,4),"guarded copy range exclusions");
        auto* gone=VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READONLY);DWORD was=0;
        Check(gone && Word(reinterpret_cast<uintptr_t>(gone),value) && !value,"guarded read of a page never touched");
        Check(VirtualProtect(gone,4096,PAGE_READONLY|PAGE_GUARD,&was) && !Word(reinterpret_cast<uintptr_t>(gone),value),"a guard page answers false");
        VirtualFree(gone,0,MEM_RELEASE);Check(!Word(reinterpret_cast<uintptr_t>(gone),value),"released memory answers false");
    }
    using CrossplayNative::HistoryRoleDetail::Writable;
    Check(Writable(pages,4) && !Writable(pages+4096,4),"role setter requires writable owned memory");
    Check(VirtualProtect(pages,4096,PAGE_READONLY,&previous)!=FALSE,"owned read-only page protection");
    Check(Readable(pages,4) && !Writable(pages,4),"read-only native fields cannot reach role setter");
    Check(!Writable(nullptr,4) && !Writable(reinterpret_cast<void*>(UINTPTR_MAX-1),4),"role write bounds reject null and wrapping span");
    Check(VirtualFree(pages,0,MEM_RELEASE)!=FALSE,"owned guard-page release");
    CrossplayNative::ParticipantEvent binding;std::vector<unsigned char> wire{1,2,3};
    for(auto edition:{Crossplay::Edition::Gold,Crossplay::Edition::UbisoftHistory,Crossplay::Edition::SteamHistory}) {
        ConfigSourcePolicy(edition);
        ReadySourcePolicy(edition);
        Check(!binding.Bind(edition),"test executable cannot acquire native image identity");
        Check(!CrossplayNativeCodec::EncodeChat(edition,binding,0,1,nullptr,wire) && wire.empty(),"unbound encode cannot touch game addresses or retain output");
        Check(!CrossplayNativeCodec::EnqueueChat(edition,binding,0,1,wire),"unbound receive cannot invoke a native factory");
        const CrossplaySessionConfig::Connections ids{1,0};
        Check(!CrossplayNativeCodec::EncodeSessionConfig(edition,binding,ids,nullptr,wire) && wire.empty(),"unbound config cannot serialize a foreign object");
        Check(!CrossplayNativeCodec::EnqueueSessionConfig(edition,binding,ids,wire),"unbound config cannot enter a native queue");
        Check(!CrossplayNativeCodec::CaptureGoldSessionConfig(binding,ids,wire) && wire.empty(),"unbound initial snapshot cannot access or construct native configuration");
        Check(!CrossplayNativeCodec::EncodeReadyRequest(edition,binding,ids,nullptr,wire) && wire.empty(),"unbound Ready source cannot serialize an object");
        CrossplayNativeCodec::PendingReadyToggle pending;
        Check(!CrossplayNativeCodec::EnqueueReadyToggle(edition,binding,ids,wire,pending) && !pending.configuration,"unbound Ready receiver cannot invoke native factory");
        Check(CrossplayNativeCodec::ObserveReadyToggle(binding,pending)==CrossplayNativeCodec::ReadyObservation::Invalid,"empty Ready observation cannot acknowledge a request");
        CrossplayReadyState::Snapshot observed{42,1,1};
        Check(!CrossplayNativeCodec::CaptureGoldReadySnapshot(binding,pending,1,observed) && !observed.revision,"no snapshot without actual native pending ownership");
        CrossplayNativeCodec::PendingHistoryReadyState history_pending;
        Check(!CrossplayNativeCodec::ApplyHistoryReadySnapshot(edition,binding,ids,{1,1,1},history_pending) && !history_pending.session,"unbound snapshot cannot change preparation or enqueue updates");
        Check(CrossplayNativeCodec::ObserveHistoryReadySnapshot(edition,binding,ids,history_pending)==CrossplayNativeCodec::ReadyObservation::Invalid,"missing snapshot consumer cannot report applied");
    }
    bool denied=false;std::thread other([&]{denied=!CrossplayNativeCodec::Roster(binding,0,1);});other.join();Check(denied,"foreign-thread binding excluded");
    std::printf("PASS %u native codec ABI/range/ownership rejection checks; no game code executed\n",checks);
}

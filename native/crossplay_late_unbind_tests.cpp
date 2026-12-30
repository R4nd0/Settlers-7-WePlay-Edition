#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include "crossplay_production_ui.h"
#include "crossplay_production_observer.h"
#include "crossplay_logistics_intent.h"
#include "crossplay_room_hooks.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
// Leaving a late-bound room and binding the next one in the same process (docs/CROSSPLAY-USABILITY-PLAN.md,
// stage 3): console commands unbind-room and room-departed, launch record and mode after every step, refusals
// inside a session, on another thread and when the edition cannot undo its part, release order of the room's NEO
// hooks against the edition's LAN patches. The room runtime runs detached (no original game, no room channel); the
// session dispatcher table is modeled in the fixture's own memory, the NEO entries of Ubisoft History at their
// pinned addresses.
namespace {
using Crossplay::Edition;
using namespace CrossplayProduction;
unsigned checks=0;
void Check(bool value,unsigned line){++checks;if(!value){std::fprintf(stderr,"Late-unbind contract failed at line %u (check %u)\n",line,checks);std::exit(1);}}
#define CHECK(x) Check((x),__LINE__)
std::wstring Profile,Data;
const std::string Nonce(32,'c');
std::string Text(const std::string& profile,bool host,unsigned port){
    const std::vector<std::pair<std::string,std::string>> lines={
        {"SLOT",host?"1":"2"},{"HOST_SLOT","1"},{"GENERATION","42"},{"MAP_SLOTS","413"},{"MAP","Maps/Skirmish/Monhaim"},{"CAPACITY","4"},
        {"PORT",std::to_string(port)},{"SESSION",std::string(32,'1')},{"KEY",std::string(64,'2')},{"IDENTITY","7b"+std::string(30,'0')},
        {"CONTENT",std::string(64,'4')},{"NAME","WePlay Player"},{"PROFILE",profile}};
    std::string text;for(const auto& line:lines)text+=line.first+"="+line.second+"\n";
    return text;
}
std::string Narrow(const std::wstring& value){std::string text;for(const auto c:value)text.push_back(static_cast<char>(c));return text;}
void Write(const std::wstring& path,const std::string& body){
    HANDLE handle=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    CHECK(handle!=INVALID_HANDLE_VALUE);DWORD put=0;CHECK(WriteFile(handle,body.data(),static_cast<DWORD>(body.size()),&put,nullptr) && put==body.size());
    CloseHandle(handle);
}
std::string Read(const std::wstring& path){
    HANDLE handle=CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    char bytes[128]{};DWORD got=0;ReadFile(handle,bytes,sizeof(bytes),&got,nullptr);CloseHandle(handle);
    return std::string(bytes,got);
}
std::string Ask(const char* command){std::string output="stale";return UiCommand(command,output)?output:std::string("<false>");}
std::wstring DataRoot(){return Data;}
// Edition part (the bootstrap's LAN/solo NEO patches), modeled: what was asked, in which order, in which state.
constexpr uintptr_t IntentEntry=0x782ee0,CompareEntry=0x78f380;
uintptr_t table[2]{};
unsigned char dispatcher[8]={0x55,0x8b,0xec,0x6a,0xff};
const uintptr_t Table=reinterpret_cast<uintptr_t>(table),Dispatcher=reinterpret_cast<uintptr_t>(dispatcher);
bool lan_installed=true,ready_answer=true,release_answer=true;
unsigned releases=0,restores=0,readies=0;
std::vector<uintptr_t> ready_pending;
bool ready_saw_runtime=false,restore_saw_originals=false,restore_saw_runtime=true;
const unsigned char IntentOriginal[]={0x55,0x8b,0xec,0x6a,0xff};
unsigned char CompareOriginal[5]={0xa1};
// The two places of the scarce goods rule (crossplay_logistics_scarce.h), modeled as its guards want them.
constexpr uintptr_t StockEntry=0x7a6f10,StockCall=0x7a7d57,FoundTest=0x7a7dcd;
const unsigned char StockOriginal[]={0x55,0x8b,0xec,0x51,0xa1},CallOriginal[]={0x57,0x8b,0xce,0xe8,0xb4,0xf1,0xff,0xff,0x83,0x7f,0x08,0x00},
    FoundOriginal[]={0x83,0x7f,0x08,0x00,0x0f,0x85,0xf3,0x01,0x00,0x00,0x57};
bool Originals(){
    return !memcmp(reinterpret_cast<void*>(IntentEntry),IntentOriginal,5) && !memcmp(reinterpret_cast<void*>(CompareEntry),CompareOriginal,5)
        && !memcmp(reinterpret_cast<void*>(StockCall-3),CallOriginal,12) && !memcmp(reinterpret_cast<void*>(FoundTest),FoundOriginal,11);
}
bool ObserverInstalled(){return *reinterpret_cast<const uintptr_t*>(Table+4)==reinterpret_cast<uintptr_t>(&SessionObserver::Dispatch);}
bool ReleaseLan(){++releases;if(!release_answer || !lan_installed)return false;lan_installed=false;return true;}
bool RestoreLan(){
    ++restores;if(lan_installed)return false;
    restore_saw_originals=Originals() && !CrossplayLogisticsActive::installed && !CrossplayLogisticsIntent::installed;
    restore_saw_runtime=ObserverInstalled() || RuntimePhase()!=Phase::Dormant;
    lan_installed=true;return true;
}
bool UnbindReady(const uintptr_t* pending,size_t count){
    ++readies;ready_pending.assign(pending,pending+count);ready_saw_runtime=ObserverInstalled();
    return ready_answer && !lan_installed;
}
bool Guards(Edition){return true;}
// The code around the intent entry as the fingerprint of the intent step sees it (modeled; 64 bytes from the entry).
uint64_t intent_range_hash=0;
uint64_t RangeHash(){
    uint64_t value=14695981039346656037ull;
    for(unsigned i=0;i<64;++i)value=(value^reinterpret_cast<const unsigned char*>(IntentEntry)[i])*1099511628211ull;
    return value;
}
size_t RoomGuards(Edition,CrossplayRoomHooks::Step step,CrossplayGuardRegions::Region* out,size_t capacity){
    if(step!=CrossplayRoomHooks::Step::Intent || !capacity)return 0;
    out[0]={IntentEntry,64,intent_range_hash};return 1;
}
DWORD WINAPI Foreign(void*){
    std::string output;
    return (LateUnbindRoom()?1u:0u)|(RoomDeparted()?2u:0u)|(UiCommand("unbind-room",output)?4u:0u)|(LateBindRoom()?8u:0u);
}
unsigned ForeignThread(){
    HANDLE thread=CreateThread(nullptr,0,&Foreign,nullptr,0,nullptr);CHECK(thread!=nullptr);
    WaitForSingleObject(thread,INFINITE);DWORD code=99;GetExitCodeThread(thread,&code);CloseHandle(thread);return code;
}
}
int main(){
    if(!VirtualAlloc(reinterpret_cast<void*>(0x780000),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE)
        || !VirtualAlloc(reinterpret_cast<void*>(0x7a0000),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE)){
        std::puts("SKIP Windows fixture: modeled address occupied; use offline fixture.");return 77;
    }
    // Original session dispatcher (History prologue) behind its table slot; original NEO entries.
    table[1]=Dispatcher;
    SessionObserver::test_profile={Table,Dispatcher,0x113f2f4,0x94,0x90,false};
    const auto global=CrossplayLogisticsBinding::Pin(Edition::UbisoftHistory).global;memcpy(CompareOriginal+1,&global,4);
    memcpy(reinterpret_cast<void*>(IntentEntry),IntentOriginal,5);memcpy(reinterpret_cast<void*>(CompareEntry),CompareOriginal,5);
    memcpy(reinterpret_cast<void*>(StockEntry),StockOriginal,5);memcpy(reinterpret_cast<void*>(StockCall-3),CallOriginal,12);memcpy(reinterpret_cast<void*>(FoundTest),FoundOriginal,11);
    CrossplayLogisticsActive::test_guards=&Guards;CrossplayLogisticsIntent::test_guards=&Guards;
    intent_range_hash=RangeHash();CrossplayRoomHooks::test_guards=&RoomGuards;
    wchar_t temp[MAX_PATH]{};CHECK(GetTempPathW(MAX_PATH,temp)>0);
    Profile=std::wstring(temp)+L"s7-late-unbind-"+std::to_wstring(GetCurrentProcessId());Data=Profile+L"-data";
    CHECK(CreateDirectoryW(Profile.c_str(),nullptr)!=FALSE && CreateDirectoryW(Data.c_str(),nullptr)!=FALSE);
    Write(Data+L"\\global-games-v1.txt","weplay-games-ui-v1|"+Nonce+"|1\n");
    const std::wstring handoff=Profile+L"\\weplay-room-handoff.v2",request=Data+L"\\global-join-v1.txt";
    const std::string profile=Narrow(Profile);
    const std::string left="directory-join:"+Nonce+":"+std::string(31,'0')+"3";
    Crossplay::Digest executable{};executable[0]=7;
    // No launch yet: nothing answers.
    CHECK(!LateUnbindRoom() && !RoomDeparted());
    CHECK(PrepareLaunch(Edition::UbisoftHistory,executable,Profile));
    test_detached_runtime=true;directory_data_root=&DataRoot;
    late_bind_release_lan=&ReleaseLan;late_bind_restore_lan=&RestoreLan;late_unbind_ready=&UnbindReady;late_unbind_edition=&RestoreLan;
    // Plain start: nothing to unbind.
    CHECK(Ask("mode")=="solo" && Ask("late-bound")=="0" && Ask("room-departed")=="0" && Ask("unbind-room")=="0");
    CHECK(!readies && !restores && lan_installed && !ObserverInstalled() && RuntimePhase()==Phase::Dormant);
    // A bind whose LAN release fails leaves the plain state.
    release_answer=false;Write(handoff,Text(profile,false,32100));
    CHECK(Ask("bind-room")=="0" && Ask("mode")=="solo" && Ask("late-bound")=="0" && lan_installed && !ObserverInstalled());
    release_answer=true;
    for(unsigned round=0;round<4;++round){
        // Guest, host, guest, host: every bind after an unbind is like the first one.
        const bool host=(round&1)!=0;const char* mode=host?"room-host":"room-guest";
        Write(handoff,Text(profile,host,32100+round));
        const unsigned released=releases,restored=restores,asked=readies;
        CHECK(Ask("bind-room")=="1" && GetFileAttributesW(handoff.c_str())==INVALID_FILE_ATTRIBUTES);
        CHECK(Ask("mode")==mode && Ask("late-bound")=="1" && RoomIsLateBound());
        const auto* launch=CurrentLaunch();
        CHECK(launch && launch->mixed && launch->IsRoom() && launch->host==host && launch->room.channel.port==32100+round);
        CHECK(releases==released+1 && !lan_installed && ObserverInstalled() && RuntimePhase()==Phase::Connecting);
        // A bound process takes no second room and no directory request.
        Write(handoff,Text(profile,!host,32200));CHECK(Ask("bind-room")=="0" && Ask("mode")==mode);DeleteFileW(handoff.c_str());
        CHECK(Ask(left.c_str())=="<false>" && GetFileAttributesW(request.c_str())==INVALID_FILE_ATTRIBUTES);
        const bool neo=round>=2;
        if(neo){
            // The room's own NEO hooks, as its map screen and roster step install them.
            std::string capability;
            CHECK(NeoCommand("capabilities",capability) && capability=="NEO-FIFO-INTENT-1" && !Originals());
            CHECK(CrossplayLogisticsActive::installed && CrossplayLogisticsIntent::installed && CrossplayLogisticsScarce::installed);
            CrossplayLogisticsActive::begun=CrossplayLogisticsActive::selected=true;CrossplayLogisticsActive::ledger.enabled=true;
        }
        // The room is alive: not departed. Other threads get nothing.
        CHECK(Ask("room-departed")=="0" && !RoomDeparted());
        CHECK(ForeignThread()==0 && Ask("mode")==mode && ObserverInstalled());
        // Inside a session: refused, nothing asked of the edition, nothing changed.
        test_session_present=true;
        CHECK(Ask("unbind-room")=="0" && readies==asked && Ask("mode")==mode && Ask("late-bound")=="1" && ObserverInstalled());
        test_session_present=false;
        // The edition cannot undo its part now: refused before anything is released.
        ready_answer=false;
        CHECK(Ask("unbind-room")=="0" && readies==asked+1 && ready_saw_runtime && restores==restored);
        CHECK(Ask("mode")==mode && ObserverInstalled() && RuntimePhase()!=Phase::Dormant && !lan_installed);
        if(neo)CHECK(!Originals() && CrossplayLogisticsActive::installed && CrossplayLogisticsIntent::installed);
        ready_answer=true;
        if(round==1 || round==3){
            // The room ends (its channel is gone): the runtime fails and the room counts as departed.
            PumpRuntime();PumpRuntime();
            CHECK(RuntimePhase()==Phase::Failed && Ask("room-departed")=="1" && RoomDeparted() && Ask("mode")==mode);
        }
        if(neo){
            // A foreign change of a room hook: refused, nothing released.
            auto* entry=reinterpret_cast<unsigned char*>(IntentEntry);entry[2]^=1;
            CHECK(Ask("unbind-room")=="0" && Ask("mode")==mode && ObserverInstalled() && CrossplayLogisticsActive::installed);
            entry[2]^=1;
            // A foreign change next to it, inside the range the release fingerprints after its rollback: the
            // release would stop the process there, so it is refused before the edition is asked or anything is released.
            const unsigned asked_before=readies;entry[40]^=1;
            CHECK(Ask("unbind-room")=="0" && readies==asked_before && Ask("mode")==mode && ObserverInstalled()
                && CrossplayLogisticsActive::installed && CrossplayLogisticsIntent::installed && !lan_installed && !Originals());
            entry[40]^=1;
            // The same for the places of the scarce goods rule.
            for(const uintptr_t at:{StockCall+1,FoundTest+2}){
                auto* byte=reinterpret_cast<unsigned char*>(at);*byte^=1;
                CHECK(Ask("unbind-room")=="0" && readies==asked_before && Ask("mode")==mode && CrossplayLogisticsScarce::installed && !lan_installed);
                *byte^=1;
            }
        }
        const unsigned before=readies;
        CHECK(Ask("unbind-room")=="1");
        CHECK(readies==before+1 && ready_saw_runtime && restores==restored+1 && lan_installed && !restore_saw_runtime);
        CHECK(ready_pending.size()==(neo?4u:0u));
        if(neo){
            CHECK(ready_pending[0]==IntentEntry && ready_pending[1]==CompareEntry && ready_pending[2]==StockCall && ready_pending[3]==FoundTest && restore_saw_originals && Originals());
            CHECK(!CrossplayLogisticsScarce::installed && !CrossplayLogisticsActive::installed && !CrossplayLogisticsIntent::installed && !CrossplayLogisticsActive::begun
                && !CrossplayLogisticsActive::selected && !CrossplayLogisticsActive::ledger.enabled);
        }
        // Back in the state of the plain start.
        launch=CurrentLaunch();
        CHECK(launch && !launch->mixed && !launch->IsRoom() && !launch->host && !RoomIsLateBound());
        CHECK(Ask("mode")=="solo" && Ask("late-bound")=="0" && Ask("room-departed")=="0" && !ObserverInstalled());
        CHECK(RuntimePhase()==Phase::Dormant && *reinterpret_cast<const uintptr_t*>(Table+4)==Dispatcher);
        CHECK(Ask("unbind-room")=="0" && restores==restored+1 && ForeignThread()==0);
        // The script reports the departure through the normal request path, accepted again.
        CHECK(Ask(left.c_str())=="1" && Read(request)==Nonce+":"+std::string(31,'0')+"3");
        CHECK(DeleteFileW(request.c_str())!=FALSE);
    }
    DeleteFileW((Data+L"\\global-games-v1.txt").c_str());RemoveDirectoryW(Data.c_str());RemoveDirectoryW(Profile.c_str());
    std::printf("Late-unbind contract: %u checks passed (bind, unbind and bind again as guest and host; no game started).\n",checks);
    return 0;
}

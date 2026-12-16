#define S7_GOLD_LOGISTICS_BINDING_TESTING
#define S7_CROSSPLAY_LOGISTICS_TESTING
#include "crossplay_logistics_intent.h"
#include <cstdio>
// Release of the room's NEO comparator hooks (leaving a late-bound room, docs/CROSSPLAY-USABILITY-PLAN.md stage 3).
// The entries are modeled at their pinned addresses; the original code around them is not present, so the
// fingerprint seam compares only the modeled prefixes. No original game code runs and no game is started.
namespace {
using Crossplay::Edition;
unsigned checks=0;
#define REQUIRE(x) do{++checks;if(!(x)){std::printf("FAIL line %u check %u\n",__LINE__,checks);return 1;}}while(0)
bool Ready(){return false;}
constexpr unsigned char GoldSort[]={0x55,0x8b,0xec,0x8b,0x08};
constexpr unsigned char GoldInline[]={0x8b,0x5b,0x14,0x3b,0x58,0x14,0x0f,0x9c,0xc0};
bool Same(uintptr_t at,const unsigned char* bytes,size_t size){return !memcmp(reinterpret_cast<const void*>(at),bytes,size);}
void Compare(Edition edition,unsigned char* bytes){
    const auto global=CrossplayLogisticsBinding::Pin(edition).global;bytes[0]=0xa1;memcpy(bytes+1,&global,4);
}
bool ActiveOriginal(Edition edition){
    if(edition==Edition::Gold)return Same(0x91ad00,GoldSort,sizeof(GoldSort)) && Same(0x91b747,GoldInline,sizeof(GoldInline));
    unsigned char bytes[5]{};Compare(edition,bytes);
    return Same(CrossplayLogisticsBinding::Pin(edition).compare,bytes,5);
}
bool IntentOriginal(Edition edition){
    unsigned char bytes[6]{};CrossplayLogisticsIntent::OriginalPrefix(edition,bytes);
    const auto pin=CrossplayLogisticsIntent::Pin(edition);
    return Same(pin.entry,bytes,pin.prefix);
}
bool GoldSortOriginal(){return Same(0x91ad00,GoldSort,sizeof(GoldSort));}
bool GoldInlineOriginal(){return Same(0x91b747,GoldInline,sizeof(GoldInline));}
bool JumpTo(uintptr_t at,uintptr_t target){
    const auto* code=reinterpret_cast<const unsigned char*>(at);int32_t delta=0;memcpy(&delta,code+1,4);
    return code[0]==0xe9 && at+5+delta==target;
}
DWORD WINAPI ForeignRelease(void*){
    return (CrossplayLogisticsIntent::Releasable()?1u:0u)|(CrossplayLogisticsIntent::Release()?2u:0u)
        |(CrossplayLogisticsActive::Releasable()?4u:0u)|(CrossplayLogisticsActive::Release()?8u:0u);
}
void Dirty(){
    using namespace CrossplayLogisticsActive;
    begun=selected=resume_armed=resume_restored=true;resume_unrestored_comparisons=7;resume_payload="saved";resume_replay_turn=9;
    comparisons=3;changes=2;excluded=1;pending_reason=6;pending_turn=44;ledger.enabled=true;ledger.turn=12;
    ledger.world={1,2,3,4};ledger.marks[5]={65541,3,0x1000,neo_fifo::Intent::Prefer};
    CrossplayLogisticsIntent::accepted=11;CrossplayLogisticsIntent::ignored=13;
}
bool Clean(){
    using namespace CrossplayLogisticsActive;
    return !installed && !begun && !selected && !resume_armed && !resume_restored && !resume_unrestored_comparisons
        && resume_payload.empty() && !resume_replay_turn && !comparisons && !changes && !excluded && !pending_reason
        && pending_turn==UINT32_MAX && !ledger.enabled && !ledger.turn && !ledger.world.logic && !ledger.marks[5].id
        && !owner && !ready && !history_entry && !history_resume && !history_global && !history_original
        && !CrossplayLogisticsBinding::pin.global && !CrossplayLogisticsBinding::pin.compare
        && !CrossplayLogisticsIntent::installed && !CrossplayLogisticsIntent::owner && !CrossplayLogisticsIntent::resume
        && !CrossplayLogisticsIntent::pin.entry && !CrossplayLogisticsIntent::accepted && !CrossplayLogisticsIntent::ignored
        && !GoldLogisticsSort::installed && !GoldLogisticsSort::owner && !GoldLogisticsSort::ready && !GoldLogisticsSort::policy
        && !GoldLogisticsInline::installed && !GoldLogisticsInline::owner && !GoldLogisticsInline::ready && !GoldLogisticsInline::policy;
}
}
int main(){
    // History entries 0x782cb0..0x78f385, Gold entries 0x90abf0..0x91b750.
    for(const uintptr_t at:{uintptr_t{0x780000},uintptr_t{0x900000},uintptr_t{0x910000}}){
        if(!VirtualAlloc(reinterpret_cast<void*>(at),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE)){
            std::puts("SKIP Windows fixture: modeled address occupied; use offline fixture.");return 77;
        }
    }
    const DWORD thread=GetCurrentThreadId();
    CrossplayLogisticsActive::test_guards=&ActiveOriginal;CrossplayLogisticsIntent::test_guards=&IntentOriginal;
    GoldLogisticsSort::test_guard=&GoldSortOriginal;GoldLogisticsInline::test_guard=&GoldInlineOriginal;
    for(const auto edition:{Edition::UbisoftHistory,Edition::SteamHistory,Edition::Gold}){
        const bool gold=edition==Edition::Gold;
        const auto compare=CrossplayLogisticsBinding::Pin(edition).compare;const auto intent=CrossplayLogisticsIntent::Pin(edition);
        unsigned char prefix[6]{},original[5]{};CrossplayLogisticsIntent::OriginalPrefix(edition,prefix);
        memcpy(reinterpret_cast<void*>(intent.entry),prefix,6);
        if(gold){memcpy(reinterpret_cast<void*>(0x91ad00),GoldSort,sizeof(GoldSort));memcpy(reinterpret_cast<void*>(0x91b747),GoldInline,sizeof(GoldInline));}
        else{Compare(edition,original);memcpy(reinterpret_cast<void*>(compare),original,5);}
        // Nothing installed: nothing to release.
        REQUIRE(!CrossplayLogisticsActive::Releasable() && !CrossplayLogisticsActive::Release());
        REQUIRE(!CrossplayLogisticsIntent::Releasable() && !CrossplayLogisticsIntent::Release());
        for(unsigned round=0;round<2;++round){
            // A second installation after a release works exactly like the first.
            REQUIRE(CrossplayLogisticsActive::Install(edition,thread,&Ready) && CrossplayLogisticsActive::installed);
            REQUIRE(CrossplayLogisticsIntent::Install(edition,thread) && CrossplayLogisticsIntent::installed);
            REQUIRE(!ActiveOriginal(edition) && !IntentOriginal(edition));
            REQUIRE(JumpTo(intent.entry,reinterpret_cast<uintptr_t>(gold?&CrossplayLogisticsIntent::GoldBridge:&CrossplayLogisticsIntent::HistoryBridge)));
            if(gold)REQUIRE(JumpTo(0x91ad00,reinterpret_cast<uintptr_t>(&GoldLogisticsSort::Bridge)) && JumpTo(0x91b747,reinterpret_cast<uintptr_t>(&GoldLogisticsInline::Bridge)));
            else REQUIRE(JumpTo(compare,reinterpret_cast<uintptr_t>(&CrossplayLogisticsActive::HistoryBridge)));
            REQUIRE(CrossplayLogisticsActive::Releasable() && CrossplayLogisticsIntent::Releasable());
            Dirty();
            // Another thread neither qualifies nor releases anything.
            HANDLE foreign=CreateThread(nullptr,0,&ForeignRelease,nullptr,0,nullptr);REQUIRE(foreign!=nullptr);
            WaitForSingleObject(foreign,INFINITE);DWORD code=99;GetExitCodeThread(foreign,&code);CloseHandle(foreign);
            REQUIRE(code==0 && CrossplayLogisticsActive::installed && CrossplayLogisticsIntent::installed && !IntentOriginal(edition) && !ActiveOriginal(edition));
            // A foreign change of the entry is never restored over.
            auto* entry=reinterpret_cast<unsigned char*>(intent.entry);
            entry[1]^=1;REQUIRE(!CrossplayLogisticsIntent::Releasable() && !CrossplayLogisticsIntent::Release() && CrossplayLogisticsIntent::installed);entry[1]^=1;
            entry[0]=0xe8;REQUIRE(!CrossplayLogisticsIntent::Releasable() && !CrossplayLogisticsIntent::Release());entry[0]=0xe9;
            if(intent.prefix==6){entry[5]=0xcc;REQUIRE(!CrossplayLogisticsIntent::Releasable());entry[5]=0x90;}
            if(gold){
                auto* sort=reinterpret_cast<unsigned char*>(0x91ad00);auto* site=reinterpret_cast<unsigned char*>(0x91b747);
                sort[2]^=1;REQUIRE(!CrossplayLogisticsActive::Releasable() && !CrossplayLogisticsActive::Release() && CrossplayLogisticsActive::installed);sort[2]^=1;
                site[3]^=1;REQUIRE(!CrossplayLogisticsActive::Releasable() && !CrossplayLogisticsActive::Release());site[3]^=1;
                site[8]=0xcc;REQUIRE(!CrossplayLogisticsActive::Releasable());site[8]=0x90;
            }else{
                auto* site=reinterpret_cast<unsigned char*>(compare);
                site[4]^=1;REQUIRE(!CrossplayLogisticsActive::Releasable() && !CrossplayLogisticsActive::Release() && CrossplayLogisticsActive::installed);site[4]^=1;
            }
            REQUIRE(CrossplayLogisticsActive::begun && CrossplayLogisticsActive::ledger.enabled && CrossplayLogisticsIntent::accepted==11);
            // Intent first, then the comparator: original bytes and no state left.
            SetLastError(0x7777);
            REQUIRE(CrossplayLogisticsIntent::Release() && IntentOriginal(edition) && !CrossplayLogisticsIntent::installed);
            REQUIRE(!ActiveOriginal(edition) && CrossplayLogisticsActive::installed);
            REQUIRE(CrossplayLogisticsActive::Release() && ActiveOriginal(edition));
            REQUIRE(Clean() && GetLastError()==0x7777);
            REQUIRE(!CrossplayLogisticsIntent::Release() && !CrossplayLogisticsActive::Release());
            if(!gold)REQUIRE(Same(compare,original,5));
        }
    }
    std::printf("PASS NEO hook release: %u checks; original bytes restored only over own jumps, state forgotten, reinstall works. Synthetic only; no game hooks.\n",checks);
    return 0;
}

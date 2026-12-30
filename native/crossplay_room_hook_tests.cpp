#define S7_GOLD_LOGISTICS_BINDING_TESTING
#define S7_CROSSPLAY_LOGISTICS_TESTING
#include "crossplay_room_hooks.h"
#include "crossplay_gold_start_hold.h"
#include "crossplay_gold_sdk_ready_hold.h"
#include "crossplay_history_start_hold.h"
#include "crossplay_configuration_observer.h"
#include "crossplay_gold_workshop_angles.h"
#include "crossplay_gold_combat_rounding.h"
#include "crossplay_gold_walk_rounding.h"
#include "crossplay_gold_action_point_rounding.h"
#include "crossplay_gold_building_math.h"
#include "crossplay_gold_resource_math.h"
#include "crossplay_gold_movement_wrapper.h"
#include "crossplay_gold_animal_path_points.h"
#include "crossplay_production_ui.h"
#include <cstdio>
#include <vector>
// Room hooks against the fingerprints of original code (leaving and re-binding a room, docs/CROSSPLAY-USABILITY-PLAN.md
// stage 3). Part one reads the real tables of all three editions: which fingerprint covers which hook site, and
// whether the install and release orders keep every fingerprint over original bytes. Part two releases the Gold hooks
// of a saved-game room in the release order over modeled code. No original game code runs and no game is started.
namespace {
using Crossplay::Edition;using CrossplayRoomHooks::Step;using CrossplayGuardRegions::Region;using CrossplayGuardRegions::Site;
using CrossplayGuardRegions::Overlaps;
unsigned checks=0;
#define REQUIRE(x) do{++checks;if(!(x)){std::printf("FAIL line %u check %u\n",__LINE__,checks);return 1;}}while(0)
constexpr Step AllSteps[]={Step::Edition,Step::Runtime,Step::Active,Step::Intent,Step::Scarce,Step::EngineMode,Step::GoldResume};
const char* Name(Step step){
    switch(step){case Step::Edition:return "Edition";case Step::Runtime:return "Runtime";case Step::Active:return "Active";
    case Step::Intent:return "Intent";case Step::Scarce:return "Scarce";case Step::EngineMode:return "EngineMode";default:return "GoldResume";}
}
const char* Name(Edition edition){return edition==Edition::Gold?"Gold":edition==Edition::UbisoftHistory?"Ubisoft":"Steam";}
// Code and table slots the runtime object patches for a room (CloseRuntime releases them).
std::vector<Site> RuntimeSites(Edition edition){
    std::vector<Site> out;const bool gold=edition==Edition::Gold;
    const auto outgoing=CrossplayProduction::OutgoingObserver::Pin(edition);
    for(const auto site:outgoing.sites)out.push_back({site,5});
    out.push_back({CrossplayProduction::SessionObserver::Pin(edition).table+4,4});
    out.push_back({CrossplayProduction::ConfigurationObserver::Pin(edition).table+4,4});
    if(gold){
        out.push_back(CrossplayNativeStart::GoldStartHold::HookSite);
        out.push_back(CrossplayNativeObserver::GoldLocalObserver::HookSite);
        for(unsigned i=0;i<2;++i)out.push_back({CrossplayNativeReady::GoldSdkReadyHold::Site(i),5});
        out.push_back({0xf4e074+0x34,4});
    }else out.push_back({CrossplayNativeStart::HistoryStartHold::Pin(edition).site,5});
    return out;
}
std::vector<Region> RuntimeGuards(Edition edition){
    std::vector<Region> out;const bool gold=edition==Edition::Gold;
    const auto outgoing=CrossplayProduction::OutgoingObserver::Pin(edition);
    out.push_back({outgoing.dispatcher,static_cast<unsigned>(outgoing.bytes),outgoing.fingerprint});
    const auto configuration=CrossplayProduction::ConfigurationObserver::Pin(edition);
    out.push_back({configuration.dispatcher,static_cast<unsigned>(configuration.method_bytes),configuration.fingerprint});
    if(gold){
        out.push_back(CrossplayNativeStart::GoldStartHold::GuardRegion);
        for(const auto& region:CrossplayNativeReady::GoldSdkReadyHold::GuardRegions)out.push_back(region);
    }else{
        const auto pin=CrossplayNativeStart::HistoryStartHold::Pin(edition);out.push_back({pin.start,208,pin.fingerprint});
    }
    return out;
}
// The console entry of the menu bridge is hooked for the whole process in every edition. Gold world hooks stay
// installed once a world started, so a second room finds them in place from its first step.
std::vector<Site> PersistentSites(Edition edition){
    std::vector<Site> out;out.push_back({CrossplayProduction::UiConsole::Pin(edition).entry,6});
    if(edition!=Edition::Gold)return out;
    out.push_back({GoldWorkshopAngles::ConstructorCall,5});
    for(unsigned i=0;i<GoldCombatRounding::SiteCount;++i)out.push_back({GoldCombatRounding::Sites()[i].at,GoldCombatRounding::Sites()[i].size});
    for(unsigned i=0;i<GoldWalkRounding::SiteCount;++i)out.push_back({GoldWalkRounding::Sites()[i].at,GoldWalkRounding::Sites()[i].size});
    for(unsigned i=0;i<GoldActionPointRounding::SiteCount;++i)out.push_back({GoldActionPointRounding::Sites()[i].at,GoldActionPointRounding::Sites()[i].size});
    for(const auto table:GoldBuildingMath::tables)out.push_back({table+59*4,4});
    for(const auto table:GoldResourceMath::tables)out.push_back({table+39*4,4});
    out.push_back({GoldMovementWrapper::Target,6});
    out.push_back({GoldAnimalPathPoints::first,5});out.push_back({GoldAnimalPathPoints::second,5});
    out.push_back({GoldAnimalMovementTime::site,5});
    return out;
}
std::vector<Site> SitesOf(Edition edition,Step step){
    if(step==Step::Runtime)return RuntimeSites(edition);
    Site rows[8]{};const size_t count=CrossplayRoomHooks::Sites(edition,step,rows,8);
    return std::vector<Site>(rows,rows+count);
}
std::vector<Region> GuardsOf(Edition edition,Step step){
    if(step==Step::Runtime)return RuntimeGuards(edition);
    Region rows[48]{};const size_t count=CrossplayRoomHooks::Guards(edition,step,rows,48);
    return std::vector<Region>(rows,rows+count);
}
struct Installed {Step step;Site site;bool persistent;};
unsigned Report(bool print,Edition edition,const char* when,Step step,const Region& region,const Installed& hit){
    if(print)std::printf("  %s %s of %s: fingerprint %#zx+%u covers the hook at %#zx (%s)\n",Name(edition),when,Name(step),
        static_cast<size_t>(region.at),region.length,static_cast<size_t>(hit.site.at),hit.persistent?"process":Name(hit.step));
    return 1;
}
bool Permutation(const Step* order,size_t count){
    if(count!=sizeof(AllSteps)/sizeof(*AllSteps))return false;
    for(const auto step:AllSteps){unsigned seen=0;for(size_t i=0;i<count;++i)seen+=order[i]==step;if(seen!=1)return false;}
    return true;
}
// A step takes its fingerprints when it is installed and after it wrote its bytes back. Count the moments at which
// one of them would read a hook of another step.
unsigned Walk(Edition edition,const Step* install,size_t install_count,const Step* release,size_t release_count,bool print){
    unsigned violations=0;std::vector<Installed> installed;
    for(const auto& site:PersistentSites(edition))installed.push_back({Step::Runtime,site,true});
    for(size_t i=0;i<install_count;++i){
        const auto step=install[i];
        for(const auto& region:GuardsOf(edition,step))for(const auto& hook:installed)
            if(Overlaps(region,hook.site))violations+=Report(print,edition,"install",step,region,hook);
        for(const auto& site:SitesOf(edition,step))installed.push_back({step,site,false});
    }
    for(size_t i=0;i<release_count;++i){
        const auto step=release[i];std::vector<Installed> left;
        for(const auto& hook:installed)if(hook.persistent || hook.step!=step)left.push_back(hook);
        installed.swap(left);
        for(const auto& region:GuardsOf(edition,step))for(const auto& hook:installed)
            if(Overlaps(region,hook.site))violations+=Report(print,edition,"release",step,region,hook);
    }
    return violations;
}
// Modeled Gold code for part two.
constexpr uintptr_t InlineRange=0x91afe0;constexpr unsigned InlineBytes=7122;
uint64_t modeled_hash=0;
uint64_t Fnv(uintptr_t at,unsigned size){
    uint64_t value=14695981039346656037ull;
    for(unsigned i=0;i<size;++i)value=(value^reinterpret_cast<const unsigned char*>(at)[i])*1099511628211ull;
    return value;
}
bool Same(uintptr_t at,const unsigned char* bytes,size_t size){return !memcmp(reinterpret_cast<const void*>(at),bytes,size);}
bool Ready(){return false;}
// The inline fingerprint as the game build has it: the whole function around the comparison, reset site included.
bool InlineGuard(){return Fnv(InlineRange,InlineBytes)==modeled_hash;}
bool SortGuard(){return Same(GoldLogisticsSort::Entry,GoldLogisticsSort::OriginalEntry,5);}
bool ActiveGuard(Edition){return true;}
bool IntentGuard(Edition edition){
    unsigned char bytes[6]{};CrossplayLogisticsIntent::OriginalPrefix(edition,bytes);
    const auto pin=CrossplayLogisticsIntent::Pin(edition);return Same(pin.entry,bytes,pin.prefix);
}
size_t ModeledGuards(Edition edition,Step step,Region* out,size_t capacity){
    if(edition!=Edition::Gold || step!=Step::Active || !capacity)return 0;
    out[0]={InlineRange,InlineBytes,modeled_hash};return 1;
}
bool AllOriginal(){
    const unsigned char reset[]={0xc7,0x43,4,1,0,0,0};
    return InlineGuard() && SortGuard() && IntentGuard(Edition::Gold)
        && Same(GoldLogisticsInline::Site,GoldLogisticsInline::OriginalSite,9) && Same(CrossplayGoldResume::HookSites[3].at,reset,7);
}
unsigned char resume_code[3][8]{};
void InstallResume(DWORD thread){
    // As CrossplayGoldResume::Install leaves it for a Gold guest of a History host; the first three hooks sit in
    // fixture memory, the reset hook at its pinned site inside the inline range.
    using namespace CrossplayGoldResume;
    allow_history_guest_reset=true;
    for(unsigned i=0;i<4;++i){
        auto& hook=hooks[i];hook={};
        hook.at=i<3?reinterpret_cast<uintptr_t>(resume_code[i]):HookSites[3].at;hook.size=HookSites[i].size;
        hook.target=hook.at+0x40;memcpy(hook.before,reinterpret_cast<void*>(hook.at),hook.size);
        hook.after[0]=0xe9;const int32_t delta=static_cast<int32_t>(hook.target-hook.at-5);memcpy(hook.after+1,&delta,4);
        for(unsigned byte=5;byte<hook.size;++byte)hook.after[byte]=0x90;
        memcpy(reinterpret_cast<void*>(hook.at),hook.after,hook.size);
    }
    owner=thread;installed=true;
}
}
int main(){
    // Part one: the real tables.
    const auto install=CrossplayRoomHooks::InstallOrder;const auto release=CrossplayRoomHooks::ReleaseOrder;
    const size_t install_count=sizeof(CrossplayRoomHooks::InstallOrder)/sizeof(Step),release_count=sizeof(CrossplayRoomHooks::ReleaseOrder)/sizeof(Step);
    REQUIRE(Permutation(install,install_count) && Permutation(release,release_count));
    // The edition step brackets the room (History removes its LAN patches first and puts them back last).
    REQUIRE(install[0]==Step::Edition && release[release_count-1]==Step::Edition);
    unsigned regions=0,sites=0,known=0;
    for(const auto edition:{Edition::UbisoftHistory,Edition::SteamHistory,Edition::Gold}){
        const bool gold=edition==Edition::Gold;
        // Every fingerprint of every step against every hook of every other step and of the process.
        unsigned crossing=0;bool expected_only=true;
        for(const auto guard_step:AllSteps)for(const auto& region:GuardsOf(edition,guard_step)){
            ++regions;REQUIRE(region.at && region.length && region.hash);
            for(const auto& site:PersistentSites(edition))REQUIRE(!Overlaps(region,site));
            for(const auto hook_step:AllSteps)if(hook_step!=guard_step)for(const auto& site:SitesOf(edition,hook_step))if(Overlaps(region,site)){
                ++crossing;
                // The one known case: the Gold inline fingerprint covers the reset hook of the saved-game resume.
                if(!(gold && guard_step==Step::Active && hook_step==Step::GoldResume && region.at==GoldLogisticsInline::GuardRegions[0].at
                    && site.at==CrossplayGoldResume::HookSites[3].at)){
                    expected_only=false;
                    std::printf("  %s: fingerprint %#zx+%u of %s covers the hook at %#zx of %s\n",Name(edition),
                        static_cast<size_t>(region.at),region.length,Name(guard_step),static_cast<size_t>(site.at),Name(hook_step));
                }
            }
        }
        for(const auto step:AllSteps)for(const auto& site:SitesOf(edition,step)){++sites;REQUIRE(site.at && site.size);}
        sites+=static_cast<unsigned>(PersistentSites(edition).size());
        REQUIRE(expected_only && crossing==(gold?1u:0u));known+=crossing;
        // Steps of the room own something for this edition.
        REQUIRE(SitesOf(edition,Step::Intent).size()==1 && SitesOf(edition,Step::Active).size()==(gold?2u:1u));
        REQUIRE(SitesOf(edition,Step::Scarce).size()==(gold?1u:2u));
        REQUIRE(SitesOf(edition,Step::GoldResume).size()==(gold?4u:0u) && !GuardsOf(edition,Step::Intent).empty() && !GuardsOf(edition,Step::Active).empty());
        // Both orders keep every fingerprint over original bytes.
        REQUIRE(Walk(edition,install,install_count,release,release_count,true)==0);
        // The order rc4.18-dev.13 shipped (logistics before the resume hooks) is found: the Gold inline fingerprint
        // would have read the reset hook after its rollback and stopped the process.
        const Step shipped[]={Step::Runtime,Step::Scarce,Step::Intent,Step::Active,Step::GoldResume,Step::EngineMode,Step::Edition};
        REQUIRE(Walk(edition,install,install_count,shipped,7,false)==(gold?1u:0u));
        // Installing the resume hooks before the logistics hooks is found as well.
        const Step early[]={Step::Edition,Step::Runtime,Step::GoldResume,Step::Active,Step::Intent,Step::Scarce,Step::EngineMode};
        REQUIRE(Walk(edition,early,7,release,release_count,false)==(gold?1u:0u));
    }
    // The two History sites the LAN patches share with the room are inside the History fingerprints, which is why
    // the edition step comes last (LateUnbindRoom hands them to the edition as pending).
    for(const auto edition:{Edition::UbisoftHistory,Edition::SteamHistory}){
        unsigned covered=0;
        for(const auto step:{Step::Intent,Step::Active})for(const auto& site:SitesOf(edition,step))
            for(const auto guard_step:{Step::Intent,Step::Active})for(const auto& region:GuardsOf(edition,guard_step))covered+=Overlaps(region,site);
        REQUIRE(covered>=2);
    }

    // Part two: Gold hooks of a saved-game room over modeled code.
    for(const uintptr_t at:{uintptr_t{0x900000},uintptr_t{0x910000},uintptr_t{0x940000}}){
        if(!VirtualAlloc(reinterpret_cast<void*>(at),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE)){
            std::puts("SKIP Windows fixture: modeled address occupied; use offline fixture.");return 77;
        }
    }
    const DWORD thread=GetCurrentThreadId();const auto edition=Edition::Gold;
    uint32_t seed=0x51a7e7u;
    for(unsigned i=0;i<InlineBytes;++i){seed=seed*1664525u+1013904223u;*reinterpret_cast<unsigned char*>(InlineRange+i)=static_cast<unsigned char>(seed>>24);}
    const unsigned char reset[]={0xc7,0x43,4,1,0,0,0,0xc7,0x43,0x18,0,0,0,0};
    memcpy(reinterpret_cast<void*>(CrossplayGoldResume::HookSites[3].at),reset,sizeof(reset));
    memcpy(reinterpret_cast<void*>(GoldLogisticsInline::Site),GoldLogisticsInline::OriginalSite,9);
    memcpy(reinterpret_cast<void*>(GoldLogisticsSort::Entry),GoldLogisticsSort::OriginalEntry,5);
    unsigned char prefix[6]{};CrossplayLogisticsIntent::OriginalPrefix(edition,prefix);
    memcpy(reinterpret_cast<void*>(CrossplayLogisticsIntent::Pin(edition).entry),prefix,6);
    const auto scarce=CrossplayLogisticsScarce::Pin(edition);const unsigned char stock[]={0x55,0x8b,0xec,0x83,0xec,0x0c};unsigned char call[5];
    CrossplayLogisticsScarce::Branch(call,0xe8,scarce.call,scarce.stock);
    memcpy(reinterpret_cast<void*>(scarce.stock),stock,6);memcpy(reinterpret_cast<void*>(scarce.call),call,5);
    modeled_hash=Fnv(InlineRange,InlineBytes);
    CrossplayLogisticsActive::test_guards=&ActiveGuard;CrossplayLogisticsIntent::test_guards=&IntentGuard;
    GoldLogisticsSort::test_guard=&SortGuard;GoldLogisticsInline::test_guard=&InlineGuard;
    CrossplayRoomHooks::test_guards=&ModeledGuards;
    REQUIRE(AllOriginal());
    for(unsigned round=0;round<2;++round){
        // A second room after a release is installed like the first: logistics in the lobby, resume at the saved start.
        REQUIRE(CrossplayLogisticsActive::Install(edition,thread,&Ready) && CrossplayLogisticsIntent::Install(edition,thread)
            && CrossplayLogisticsScarce::Install(edition,thread) && neo_scarce_goods::chooser && !Same(scarce.call,call,5));
        REQUIRE(!InlineGuard() && CrossplayRoomHooks::ReleaseFingerprints(edition));
        CrossplayRoomHooks::Restores restores{};
        REQUIRE(CrossplayRoomHooks::PendingRestores(edition,restores)==4);
        InstallResume(thread);
        REQUIRE(CrossplayGoldResume::OwnsHooks() && CrossplayGoldResume::HookCount()==4);
        REQUIRE(CrossplayRoomHooks::PendingRestores(edition,restores)==8 && restores[3].at==CrossplayGoldResume::HookSites[3].at
            && restores[3].size==7 && !memcmp(restores[3].bytes,reset,7));
        // Taken over the bytes the releases will write back, it holds.
        REQUIRE(CrossplayRoomHooks::ReleaseFingerprints(edition));
        // A foreign change inside the range is a refusal before anything is released.
        auto* foreign=reinterpret_cast<unsigned char*>(InlineRange+0x400);
        *foreign^=1;REQUIRE(!CrossplayRoomHooks::ReleaseFingerprints(edition));*foreign^=1;
        // So is the reset hook when nobody is going to restore it before the inline rollback: with only the
        // logistics bytes written back the fingerprint differs, and that rollback would stop the process.
        CrossplayGoldResume::installed=false;REQUIRE(!CrossplayRoomHooks::ReleaseFingerprints(edition));CrossplayGoldResume::installed=true;
        REQUIRE(CrossplayRoomHooks::ReleaseFingerprints(edition) && CrossplayLogisticsActive::Releasable() && CrossplayLogisticsIntent::Releasable());
        // Release as LateUnbindRoom does, in the release order. A wrong order stops this process at the inline rollback.
        for(const auto step:CrossplayRoomHooks::ReleaseOrder)switch(step){
        case Step::GoldResume:REQUIRE(CrossplayGoldResume::Release() && CrossplayLogisticsActive::installed);break;
        case Step::Scarce:REQUIRE(CrossplayLogisticsScarce::Releasable() && CrossplayLogisticsScarce::Release());break;
        case Step::Intent:REQUIRE(CrossplayLogisticsIntent::Release());break;
        case Step::Active:REQUIRE(CrossplayLogisticsActive::Release());break;
        default:break;
        }
        REQUIRE(Same(scarce.call,call,5) && !CrossplayLogisticsScarce::installed && !neo_scarce_goods::chooser);
        REQUIRE(AllOriginal() && !CrossplayGoldResume::installed && !CrossplayLogisticsActive::installed && !CrossplayLogisticsIntent::installed
            && !GoldLogisticsSort::installed && !GoldLogisticsInline::installed);
        REQUIRE(CrossplayRoomHooks::PendingRestores(edition,restores)==0 && CrossplayRoomHooks::ReleaseFingerprints(edition));
    }
    std::printf("PASS room hooks: %u checks; %u fingerprints against %u hook sites of three editions, %u known crossing kept apart by the "
        "install and release order, Gold saved-game hooks released in that order twice. Synthetic only; no game hooks.\n",checks,regions,sites,known);
    return 0;
}

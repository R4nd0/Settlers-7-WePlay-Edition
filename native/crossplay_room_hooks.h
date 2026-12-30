#pragma once
#include "crossplay_logistics_intent.h"
#include "crossplay_logistics_scarce.h"
#include "crossplay_gold_resume_postload.h"
#include <array>

// What a late-bound room installs outside its runtime object, as data: in which order it is installed and released,
// which code sites each step patches and which fingerprints each step evaluates. A fingerprint only matches over
// original bytes, and the logistics modules stop the process when theirs differs after a rollback. So:
//  - a step is installed only after every step whose fingerprint covers one of its sites, and released before it;
//  - LateUnbindRoom checks every fingerprint of the release against the bytes the releases will write back, before
//    it changes anything (ReleaseFingerprints), so a difference is a refusal and not a stop.
// crossplay_room_hook_tests.cpp scans the real tables below against every room hook site and walks both orders.
namespace CrossplayRoomHooks {
using CrossplayGuardRegions::Region;using CrossplayGuardRegions::Site;using CrossplayGuardRegions::Restore;
enum class Step:unsigned char{
    Edition,     // History: the LAN/solo NEO patches (absent while a room is bound). Gold: the late-bind account state.
    Runtime,     // observers, start holds and the lobby gate of the runtime object (CloseRuntime)
    Active,      // CrossplayLogisticsActive: the History comparator or the two Gold comparator hooks
    Intent,      // CrossplayLogisticsIntent
    Scarce,      // CrossplayLogisticsScarce: Gold one, History two places of the search for a finished good
    EngineMode,  // SharedEngineMode: a data flag, no code site
    GoldResume,  // CrossplayGoldResume: three hooks, four for a Gold guest of a History host
};
// Enforced where the steps are installed: LateBindRoom (Edition before PrepareRuntime), Runtime::Pump (its own hooks,
// then InstallNeo: Active, Intent, Scarce), PrepareRoomSavedWorld (NeoModules() must hold, then PrepareEngineMode, then
// CrossplayGoldResume::Install). The Gold reset hook of GoldResume lies inside the fingerprint of Active.
inline constexpr Step InstallOrder[]={Step::Edition,Step::Runtime,Step::Active,Step::Intent,Step::Scarce,Step::EngineMode,Step::GoldResume};
// LateUnbindRoom releases in exactly this order (it iterates this array).
inline constexpr Step ReleaseOrder[]={Step::Runtime,Step::GoldResume,Step::Scarce,Step::Intent,Step::Active,Step::EngineMode,Step::Edition};

// Code sites a step patches for the edition, at their largest extent.
inline size_t Sites(Crossplay::Edition edition,Step step,Site* out,size_t capacity){
    size_t count=0;const auto add=[&](uintptr_t at,unsigned size){if(at && count<capacity)out[count++]={at,size};};
    const bool gold=edition==Crossplay::Edition::Gold;
    if(step==Step::Intent){const auto pin=CrossplayLogisticsIntent::Pin(edition);add(pin.entry,pin.prefix);}
    else if(step==Step::Scarce){const auto pin=CrossplayLogisticsScarce::Pin(edition);add(pin.call,5);add(pin.after,5);}
    else if(step==Step::Active){
        if(gold){add(GoldLogisticsSort::Entry,sizeof(GoldLogisticsSort::OriginalEntry));add(GoldLogisticsInline::Site,sizeof(GoldLogisticsInline::OriginalSite));}
        else add(CrossplayLogisticsBinding::Pin(edition).compare,5);
    }else if(step==Step::GoldResume && gold)for(const auto& site:CrossplayGoldResume::HookSites)add(site.at,site.size);
    return count;
}
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
// Fixtures model the guarded code in their own memory and name the ranges a step fingerprints there (none: 0).
inline size_t (*test_guards)(Crossplay::Edition,Step,Region*,size_t)=nullptr;
#endif
// Fingerprints a step evaluates when it is installed and again after it wrote its original bytes back.
inline size_t Guards(Crossplay::Edition edition,Step step,Region* out,size_t capacity){
    size_t count=0;const auto add=[&](const Region& region){if(count<capacity)out[count++]=region;};
    const bool gold=edition==Crossplay::Edition::Gold;
    if(step==Step::Intent){
        const auto table=CrossplayLogisticsIntent::GuardRegions(edition);for(size_t i=0;i<table.count;++i)add(table.rows[i]);
    }else if(step==Step::Active){
        if(gold){
            for(const auto& region:GoldLogisticsInline::GuardRegions)add(region);
            for(const auto& region:GoldLogisticsSort::GuardRegions)add(region);
        }
        const auto table=CrossplayLogisticsBinding::GuardRegions(edition);for(size_t i=0;i<table.count;++i)add(table.rows[i]);
        const auto clock=CrossplayNativeClock::Pin(edition);
        if(clock.table)add({clock.table,28,clock.table_hash});
        if(clock.setter)add({clock.setter,clock.setter_bytes,clock.setter_hash});
    }else if(step==Step::GoldResume && gold){
        for(const auto& region:GoldLogisticsBinding::GuardRegions)add(region);
        for(const auto& region:CrossplayGoldResume::GuardRegions)add(region);
    }
    return count;
}

using Restores=std::array<Restore,8>;
// The original bytes the installed steps are going to write back when the room is released.
inline size_t PendingRestores(Crossplay::Edition edition,Restores& out){
    size_t count=0;
    const auto add=[&](uintptr_t at,const unsigned char* bytes,unsigned size){
        if(!at || !size || size>sizeof(out[0].bytes) || count>=out.size())return false;
        out[count].at=at;out[count].size=size;memcpy(out[count].bytes,bytes,size);++count;return true;
    };
    const bool gold=edition==Crossplay::Edition::Gold;
    if(gold && CrossplayGoldResume::installed)for(unsigned i=0;i<CrossplayGoldResume::HookCount();++i){
        const auto& hook=CrossplayGoldResume::hooks[i];
        if(!add(hook.at,hook.before,hook.size))return SIZE_MAX;
    }
    if(CrossplayLogisticsIntent::installed){
        unsigned char original[6]{};CrossplayLogisticsIntent::OriginalPrefix(edition,original);
        if(!add(CrossplayLogisticsIntent::pin.entry,original,CrossplayLogisticsIntent::pin.prefix))return SIZE_MAX;
    }
    if(CrossplayLogisticsScarce::installed){
        unsigned char call[5],after[5];CrossplayLogisticsScarce::Original(call,after);const auto& site=CrossplayLogisticsScarce::site;
        if(!add(site.call,call,5) || (site.after && !add(site.after,after,5)))return SIZE_MAX;
    }
    if(CrossplayLogisticsActive::installed){
        if(gold){
            if(!add(GoldLogisticsSort::Entry,GoldLogisticsSort::OriginalEntry,sizeof(GoldLogisticsSort::OriginalEntry))
                || !add(GoldLogisticsInline::Site,GoldLogisticsInline::OriginalSite,sizeof(GoldLogisticsInline::OriginalSite)))return SIZE_MAX;
        }else{
            unsigned char original[5]={0xa1};memcpy(original+1,&CrossplayLogisticsActive::history_global,4);
            if(!add(CrossplayLogisticsActive::history_entry,original,5))return SIZE_MAX;
        }
    }
    return count;
}
// The fingerprint of a region as it will read once the pending restores are written.
inline uint64_t HashAfter(const Region& region,const Restore* restores,size_t count){
    if(!region.at || !region.length || !CrossplayNativeCodec::Detail::Readable(reinterpret_cast<const void*>(region.at),region.length))return 0;
    uint64_t value=14695981039346656037ull;
    for(unsigned i=0;i<region.length;++i){
        const uintptr_t at=region.at+i;unsigned char byte=*reinterpret_cast<const unsigned char*>(at);
        for(size_t r=0;r<count;++r)if(at>=restores[r].at && at-restores[r].at<restores[r].size)byte=restores[r].bytes[at-restores[r].at];
        value=(value^byte)*1099511628211ull;
    }
    return value;
}
inline bool OriginalAfter(const Region* regions,size_t region_count,const Restore* restores,size_t count){
    for(size_t i=0;i<region_count;++i)if(HashAfter(regions[i],restores,count)!=regions[i].hash)return false;
    return region_count!=0;
}
// Every fingerprint the logistics releases evaluate after their rollback (Intent::Release, GoldLogisticsInline and
// GoldLogisticsSort::Rollback, Active::Release), taken now over the bytes those releases and the Gold resume
// release will have written back. False means the release would stop the process: refuse it instead.
inline bool ReleaseFingerprints(Crossplay::Edition edition){
    Restores restores{};const size_t count=PendingRestores(edition,restores);
    if(count==SIZE_MAX)return false;
    std::array<Region,48> regions{};
    const auto original=[&](Step step){
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
        if(test_guards){
            const size_t modeled=test_guards(edition,step,regions.data(),regions.size());
            return !modeled || (modeled<=regions.size() && OriginalAfter(regions.data(),modeled,restores.data(),count));
        }
#endif
        const size_t found=Guards(edition,step,regions.data(),regions.size());
        return found<regions.size() && OriginalAfter(regions.data(),found,restores.data(),count);
    };
    if(CrossplayLogisticsIntent::installed && !original(Step::Intent))return false;
    if(CrossplayLogisticsActive::installed && !original(Step::Active))return false;
    return true;
}
}

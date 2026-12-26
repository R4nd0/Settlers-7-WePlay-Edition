// Part of on12_spatial_hook.cpp: the registered features (docs/ON12-HOOK-MODULES.md).
// A new one: include its file here and name it in the list. It may use every
// module above this file, and no other file of the hook needs a change.
#pragma once
#include "on12_hook_feature.h"
#include "on12_spatial_hook_dissolve.h"
#include "on12_spatial_hook_effects.h"
#include "on12_spatial_hook_farground.h"
#include "on12_spatial_hook_cards.h"
#include "on12_spatial_hook_cloth.h"
#include "on12_spatial_hook_cover.h"
#include "on12_spatial_hook_foliage.h"
#include "on12_spatial_hook_geometry.h"
#include "on12_spatial_hook_materials.h"
#include "on12_spatial_hook_remaster.h"
#include "on12_spatial_hook_roads.h"
#include "on12_spatial_hook_shadow.h"
#include "on12_spatial_hook_sun_mask.h"
#include "on12_spatial_hook_ui.h"
#include "on12_spatial_hook_units.h"
#include "on12_spatial_hook_water.h"

#include <utility>

namespace {
// Which features may replace a program pair. Most features already know a pair that is not theirs
// (Foreign: integers only); asking each of them for every draw is what this table saves. A feature
// that is not named here is asked for every draw.
template<class Feature> struct FeaturePrograms{static constexpr bool known=false;static bool Foreign(IDirect3DVertexShader9*,IDirect3DPixelShader9*)noexcept{return false;}};
// Held: features that exchange nothing but the pixel program of a draw. Their exchange may stay for the next
// draw of the same programs (DispatchedFeatures::held). Returns the counter of their draws.
template<class Feature> struct FeatureHold{static constexpr bool possible=false,idle=false;static void Count()noexcept{}};
// idle: exchanges nothing at a scene draw; any other feature without a line here ends the hold.
template<> struct FeatureHold<SunMaskFeature>{static constexpr bool possible=false,idle=true;static void Count()noexcept{}};
template<> struct FeatureHold<RemasterFeature>:FeatureHold<SunMaskFeature>{};template<> struct FeatureHold<UiFeature>:FeatureHold<SunMaskFeature>{};template<> struct FeatureHold<DissolveFeature>:FeatureHold<SunMaskFeature>{};
// Changes states, but only after the first cover of a frame, and then nothing is held (CoverDrawing below).
template<> struct FeatureHold<CoverFeature>:FeatureHold<SunMaskFeature>{};
// Its meshes go around the draw in GeometryDraw, outside of this exchange, and touch streams and indices only.
template<> struct FeatureHold<GeometryFeature>:FeatureHold<SunMaskFeature>{};
static_assert(std::is_same_v<GeometryFeature::Draw,On12Graphics::HookFeature::Draw>&&std::is_same_v<RemasterFeature::Draw,On12Graphics::HookFeature::Draw>,"idle: no exchange of its own around a draw");
// Around the draw as well, in CardsDraw: textures and their filter only.
template<> struct FeatureHold<CardsFeature>:FeatureHold<SunMaskFeature>{};
template<> struct FeatureHold<MaterialFeature>{static constexpr bool possible=true,idle=false;static void Count()noexcept{++materials.counters.draws;}};
template<> struct FeatureHold<RoadFeature>{static constexpr bool possible=true,idle=false;static void Count()noexcept{++roads.counters.draws;}};
template<> struct FeatureHold<ClothFeature>{static constexpr bool possible=true,idle=false;static void Count()noexcept{++cloth.counters.draws;}};
template<> struct FeatureHold<UnitsFeature>{static constexpr bool possible=true,idle=false;static void Count()noexcept{++units.counters.draws;}};
template<> struct FeatureHold<FarGroundFeature>{static constexpr bool possible=true,idle=false;static void Count()noexcept{++farground.counters.draws;FarGroundFeature::Look();}};
bool SunMaskDue()noexcept{return SunMaskWanted()&&scene_light_frame==presents+1&&sun_mask_tried!=presents+1&&!sun_mask_stopped;}
#define S7_FEATURE_PROGRAMS(Feature,active,test) template<> struct FeaturePrograms<Feature>{static constexpr bool known=true;static bool Foreign(IDirect3DVertexShader9* vs,IDirect3DPixelShader9* ps)noexcept{return !active||test(vs,ps);}}
S7_FEATURE_PROGRAMS(MaterialFeature,material_active,materials.Unchanged);
S7_FEATURE_PROGRAMS(WaterFeature,water_active,water.Foreign);
S7_FEATURE_PROGRAMS(FoliageFeature,foliage_active,foliage.Foreign);
S7_FEATURE_PROGRAMS(EffectsFeature,effects_active,effects.Foreign);
S7_FEATURE_PROGRAMS(RoadFeature,roads_active,roads.Foreign);
S7_FEATURE_PROGRAMS(ClothFeature,cloth_active,cloth.Foreign);
S7_FEATURE_PROGRAMS(UnitsFeature,units_active,units.Foreign);
S7_FEATURE_PROGRAMS(FarGroundFeature,farground_active,farground.Foreign);
template<> struct FeaturePrograms<ShadowFeature>{static constexpr bool known=true;static bool Foreign(IDirect3DVertexShader9*,IDirect3DPixelShader9* ps)noexcept{return !cascades_active||cascades.Foreign(ps);}};
#undef S7_FEATURE_PROGRAMS

template<class List> struct FeatureOrder;
template<template<class...> class List,class... Feature> struct FeatureOrder<List<Feature...>>{using Bits=std::index_sequence_for<Feature...>;};
template<class List,class Bits=typename FeatureOrder<List>::Bits> struct DispatchedFeatures;
template<template<class...> class List,class... Feature,size_t... Bit> struct DispatchedFeatures<List<Feature...>,std::index_sequence<Bit...>>:List<Feature...>{
    using All=List<Feature...>;
    static constexpr unsigned Everyone=((1u<<Bit)|...),Always=((FeaturePrograms<Feature>::known?0u:1u<<Bit)|...);
    // Direct mapped. A row holds for one frame at most: a pair no feature has met yet is asked again.
    struct Row{IDirect3DVertexShader9* vs=nullptr;IDirect3DPixelShader9* ps=nullptr;std::uint64_t epoch=0;unsigned mask=0;};
    inline static std::array<Row,512> rows{};
    inline static std::uint64_t epoch=1,frame=0,last_epoch=0,last_generation=0;inline static unsigned last_mask=0;
    static unsigned Mask()noexcept{
        if(!draw_cache_enabled)return Everyone;
        if(ForeignTarget())return Always;  // depth pass, shadow map: no feature that knows its programs draws there
        if(draw_state.shader_generation!=shader_generation||FAILED(draw_state.shader_hr))return Everyone;
        if(last_epoch==epoch&&last_generation==shader_generation)return last_mask;
        auto* const vs=draw_state.vs;auto* const ps=draw_state.ps;
        auto& row=rows[((reinterpret_cast<std::uintptr_t>(vs)>>4)*31^(reinterpret_cast<std::uintptr_t>(ps)>>4))%rows.size()];
        if(row.epoch!=epoch||row.vs!=vs||row.ps!=ps)row={vs,ps,epoch,((FeaturePrograms<Feature>::Foreign(vs,ps)?0u:1u<<Bit)|...)};
        last_epoch=epoch;last_generation=shader_generation;return last_mask=row.mask;
    }
    // A switch, a new frame or released objects: every pair is asked anew.
    static void Command()noexcept{Restore();All::Command();++epoch;}
    static void Rebind()noexcept{Restore();All::Rebind();if(frame!=presents){frame=presents;++epoch;}}
    static void Release(IDirect3DDevice9* device)noexcept{Restore();All::Release(device);++epoch;}
    static void Stop(IDirect3DDevice9* device)noexcept{Restore();All::Stop(device);++epoch;}
    template<size_t N,class T> struct When{std::optional<typename T::Draw> draw;When(unsigned mask,IDirect3DDevice9* d)noexcept{if(mask&(1u<<N))draw.emplace(d);}
        bool Replaced()const noexcept{if constexpr(FeaturePrograms<T>::known)return draw&&draw->replaced;else return false;}
        void Drop()noexcept{if constexpr(FeaturePrograms<T>::known)if(draw)draw->replaced=false;}
        void Count()const noexcept{if(Replaced())FeatureHold<T>::Count();}};
    // Bases are built in list order and undone in reverse, as in HookFeatures::Draw.
    struct Exchange:When<Bit,Feature>...{Exchange(unsigned mask,IDirect3DDevice9* d)noexcept:When<Bit,Feature>(mask,d)...{}Exchange(const Exchange&)=delete;Exchange& operator=(const Exchange&)=delete;
        bool Holdable()const noexcept{return ((FeaturePrograms<Feature>::known||FeatureHold<Feature>::idle)&&...)&&(When<Bit,Feature>::Replaced()||...)&&((!When<Bit,Feature>::Replaced()||FeatureHold<Feature>::possible)&&...);}
        bool Any()const noexcept{return (When<Bit,Feature>::Replaced()||...);}
        void Drop()noexcept{(When<Bit,Feature>::Drop(),...);}void Count()const noexcept{(When<Bit,Feature>::Count(),...);}};
    // The exchange of the last draw. It stays bound while the game draws on with the same programs to the
    // same target, and is taken back (Restore) before anything else can see it: another program, state
    // blocks, the draws from memory, Present, Reset and every switch.
    inline static std::optional<Exchange>& held=*new std::optional<Exchange>;  // never destroyed, as the features
    inline static std::uint64_t held_generation=0,held_target=0,held_epoch=0,reused=0;
    static void Restore()noexcept{if((held||DissolveFeature::range)&&GetCurrentThreadId()==owner){DissolveFeature::End();held.reset();}}
    // The game binds another pixel program itself: nothing to put back.
    static void Overwritten()noexcept{if((held||DissolveFeature::range)&&GetCurrentThreadId()==owner){DissolveFeature::Drop();if(held){held->Drop();held.reset();}}}
    // The test for a draw that keeps only a part of its pixels (docs/REMASTER-LOD.md) lies on top of the exchange and is
    // taken off first. It stays under the same rules, and also where no feature exchanges anything: in the depth
    // pass and the shadow maps. A range that changes there costs one call.
    struct Draw{
        explicit Draw(IDirect3DDevice9* d)noexcept{
            const DWORD part=DissolveFeature::Wanted(d);
            if(held||DissolveFeature::range){
                const bool same=draw_cache_enabled&&held_generation==shader_generation&&held_target==target_generation&&held_epoch==epoch&&!SunMaskDue();
                if(same&&held&&SceneGeometryDraw(d)){++reused;held->Count();DissolveFeature::Set(part);return;}
                if(same&&!held&&part&&ForeignTarget()){DissolveFeature::Set(part);return;}
                Restore();}
            held.emplace(Mask(),d);held_generation=shader_generation;held_target=target_generation;held_epoch=epoch;DissolveFeature::Set(part);}
        ~Draw(){
            if(held&&draw_cache_enabled&&!CoverDrawing()&&held->Holdable())return;
            if(!draw_cache_enabled||!ForeignTarget()||(held&&held->Any()))DissolveFeature::End();
            held.reset();}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;};
    static void Report(std::ostringstream& text){All::Report(text);text<<",\"feature_draws_held\":"<<reused;}
};
// The sun mask comes first: it reads what the game has bound, before another feature changes it.
// The cover comes after water and effects, which tell it what they draw.
using Features=DispatchedFeatures<On12Graphics::HookFeatures<SunMaskFeature,MaterialFeature,RemasterFeature,WaterFeature,FoliageFeature,EffectsFeature,CoverFeature,RoadFeature,ClothFeature,UnitsFeature,FarGroundFeature,GeometryFeature,CardsFeature,ShadowFeature,UiFeature,DissolveFeature>>;
}

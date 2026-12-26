#include "remaster_effects.h"
#include "remaster_shaders.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
namespace On12Graphics::Remaster {
EffectSettings Preset(Look look){
    EffectSettings s;if(look==Look::Default)return s;const bool strong=look==Look::Strong;
    s.occlusion_strength=strong?1.1f:.6f;s.occlusion_power=strong?2.4f:1.4f;s.contact_strength=strong?.85f:.45f;s.bounce_strength=strong?5.f:1.6f;
    s.haze_strength=strong?.55f:.22f;s.haze_reach_metres=strong?950.f:1500.f;s.shaft_strength=strong?.6f:.15f;s.bloom_strength=strong?.5f:.14f;
    s.local_contrast=strong?.24f:.05f;s.grade_contrast=strong?.18f:.04f;s.grade_vibrance=strong?.16f:.06f;s.grade_split=strong?.6f:.25f;
    s.shade_strength=strong?1.5f:.5f;s.relief=strong?.22f:.06f;s.relief_crowns=strong?.35f:.1f;s.relief_lit=strong?1.9f:.6f;s.key_warmth=strong?1.5f:.5f;s.crown_light=strong?.45f:.14f;
    s.cloud_strength=strong?.25f:.15f;s.fog_limit=strong?.36f:.15f;s.sun_contact_large=strong?1.f:.55f;s.sun_contact_small=strong?.9f:.4f;s.foot_strength=strong?.85f:.4f;s.indirect_strength=strong?16.f:6.f;s.indirect_occlusion=strong?1.25f:.7f;s.indirect_power=strong?3.2f:2.f;return s;
}
float CloudLight(const Frame& f)noexcept {
    // Brightness of the sun: 1.07 on sunny maps, .72 on the map of fogs, .23 for the moon. Weak against the sky counts as covered too.
    const auto grey=[](const std::array<float,3>& c){return c[0]*.2126f+c[1]*.7152f+c[2]*.0722f;};const auto step=[](float a,float b,float v){v=(std::min)((std::max)((v-a)/(b-a),0.f),1.f);return v*v*(3-2*v);};
    const float sun=grey(f.sun.colour),height=f.sun.direction[2];return f.sun.valid&&height>.1f?step(.75f,1,sun)*step(.3f,.65f,sun*height/(std::max)(grey(f.ambient[4]),.05f)):0;
}
std::array<float,3> CloudTaken(const Frame& f)noexcept {
    std::array<float,3> r{};for(unsigned n=0;n<3;++n){const float sun=(std::max)(f.sun.colour[n],0.f)*(std::max)(f.sun.direction[2],0.f);r[n]=sun/((std::max)(f.ambient[4][n],.1f)+sun);}return r;
}
HRESULT AddEffects(Graph& graph,const EffectSettings* settings,SurfaceResources* out){
    if(!settings)return E_POINTER;
    constexpr DXGI_FORMAT Distance=DXGI_FORMAT_R32_FLOAT,Share=DXGI_FORMAT_R8_UNORM,Light=DXGI_FORMAT_R11G11B10_FLOAT,Scalar=DXGI_FORMAT_R16_FLOAT;
    const auto texture=[&](const wchar_t* name,DXGI_FORMAT format,std::uint32_t divisor=1){return graph.Texture({name,format,divisor});};
    const auto ran=[&graph](const char* name){const auto& r=graph.Ran();return std::uint32_t(std::find(r.begin(),r.end(),name)!=r.end());};
    const Id distance=texture(L"remaster distance",Distance),half=texture(L"remaster distance 1/2",Distance,2),quarter=texture(L"remaster distance 1/4",Distance,4),eighth=texture(L"remaster distance 1/8",Distance,8),
        normal=texture(L"remaster normal",DXGI_FORMAT_R10G10B10A2_UNORM),jumps=texture(L"remaster jumps",Share,2),broken=texture(L"remaster broken",Share,4),crowns=texture(L"remaster crowns",Share,4),
        raw=texture(L"remaster occlusion raw",Share),occlusion=texture(L"remaster occlusion",Share),contact_raw=texture(L"remaster contact raw",Share),contact=texture(L"remaster contact",Share);
    if(out)*out={distance,normal};
    // Composites follow what runs, which the graph only knows per frame.
    const auto ambient=[settings,ran,&graph](const Frame& f,void* data,size_t){
        struct {float values[12];std::uint32_t occlusion,contact,bounce,view;} c{};const float unit=1/f.units_to_meters;const auto& s=*settings;
        const float values[]{s.occlusion_metres*unit,s.occlusion_pixels,s.occlusion_strength,s.fade_start_metres*unit,s.fade_end_metres*unit,s.contact_metres*unit,s.contact_thickness_metres*unit,s.contact_strength,s.occlusion_power,s.bounce_strength,s.foliage,s.clearance_metres*unit};
        std::memcpy(c.values,values,sizeof(values));c.occlusion=ran("ambient_occlusion")&&!graph.Enabled("indirect_light");c.contact=ran("contact_shadow")&&!graph.Enabled("sun_contact");c.bounce=ran("bounce_light")&&!graph.Enabled("indirect_light");c.view=s.view;std::memcpy(data,&c,sizeof(c));
    };
    const auto look=[settings,ran](const Frame& f,void* data,size_t){
        struct {float values[24];std::uint32_t bloom,contrast,grade,view;} c{};const float unit=1/f.units_to_meters;const auto& s=*settings;
        // Viewing distance: from the eye along the view axis to the ground level. It
        // depends only on the camera, so haze never pumps while the picture changes.
        float focus=100*unit;Reconstruction::CameraBasis basis;const float ground=s.haze_ground_metres*unit;
        if(Reconstruction::DeriveCameraBasis(f.camera,basis))focus=(std::max)(basis.position[2]-ground,20*unit)/(std::max)(-basis.forward[2],.35f);
        const float zoom=std::sqrt((std::max)(focus/(120*unit),1.f));
        const float values[]{f.haze[0],f.haze[1],f.haze[2],s.haze_strength,focus*s.haze_start,s.haze_reach_metres*unit*zoom,ground,s.haze_height_metres*unit*zoom,
            s.shaft_strength,s.shaft_length,s.haze_sun_tint,focus*4,s.bounce_metres*unit,s.bounce_strength,s.fade_start_metres*.5f*unit,s.fade_end_metres*.5f*unit,
            s.bloom_strength,s.bloom_threshold,s.local_contrast,s.dither,s.grade_contrast,s.grade_vibrance,s.grade_split,f.sun_mask?1.f:0.f};
        std::memcpy(c.values,values,sizeof(values));c.bloom=ran("bloom");c.contrast=ran("local_contrast");c.grade=ran("grading");c.view=s.view;std::memcpy(data,&c,sizeof(c));
    };
    HRESULT hr=S_OK;const auto add=[&](PassDesc pass){if(SUCCEEDED(hr))hr=graph.Add(std::move(pass));};
#define STAGE(entry) #entry,g_##entry,sizeof(g_##entry)
    PassDesc p;p.name="surface";p.helper=true;p.inputs=Need(Depth)|NeedCamera;p.constants=ambient;
    p.stages={{STAGE(Linearize),{Depth},{distance}},{STAGE(Halve),{distance},{half},2},{STAGE(Halve),{half},{quarter},4},{STAGE(Halve),{quarter},{eighth},8},{STAGE(Normals),{distance},{normal}}};add(p);
    p={};p.name="crowns";p.helper=true;p.needs={"surface"};p.constants=ambient;p.stages={{STAGE(Jumps),{distance,distance,distance,distance,distance,Color},{jumps},2},{STAGE(Broken),{distance,jumps},{broken},4},{STAGE(Crowns),{broken},{crowns},4}};add(p);
    p={};p.name="ambient_occlusion";p.needs={"surface"};p.constants=ambient;
    p.stages={{STAGE(Occlusion),{distance,half,quarter,eighth,normal},{raw}},{STAGE(DenoiseNear),{distance,raw},{occlusion}},{STAGE(DenoiseFar),{distance,occlusion},{raw}}};add(p);
    p={};p.name="contact_shadow";p.inputs=NeedSun;p.needs={"surface","crowns"};p.constants=ambient;
    p.stages={{STAGE(Contact),{distance,half,quarter,eighth,normal,crowns},{contact_raw}},{STAGE(DenoiseNear),{distance,contact_raw},{contact}}};add(p);
    const Id light2=texture(L"remaster light 1/2",Light,2),light4=texture(L"remaster light 1/4",Light,4),light8=texture(L"remaster light 1/8",Light,8),bounce=texture(L"remaster bounce",Light,2),bounce2=texture(L"remaster bounce smooth",Light,2);
    p={};p.name="bounce_light";p.needs={"surface"};p.constants=look;
    p.stages={{STAGE(Light),{Color},{light2},2},{STAGE(Shrink),{light2},{light4},4},{STAGE(Shrink),{light4},{light8},8},{STAGE(Bounce),{half,light8,normal,quarter},{bounce},2},
        {STAGE(SmoothA),{half,bounce},{bounce2},2},{STAGE(SmoothB),{half,bounce2},{bounce},2},{STAGE(SmoothC),{half,bounce},{bounce2},2}};add(p);
    p={};p.name="shade";p.helper=true;p.needs={"surface","crowns"};p.follows={"ambient_occlusion","contact_shadow","bounce_light"};p.constants=ambient;
    p.stages={{STAGE(Apply),{distance,raw,contact,Reactive,normal,Color,bounce2,half,crowns},{ColorOut}}};add(p);
    // Indirect light replaces ambient_occlusion and bounce_light: with it on, "shade" leaves them out.
    const Id emit2=texture(L"remaster emitted 1/2",Light,2),emit4=texture(L"remaster emitted 1/4",Light,4),emit8=texture(L"remaster emitted 1/8",Light,8),indirect=texture(L"remaster indirect",DXGI_FORMAT_R16G16B16A16_FLOAT,2),indirect2=texture(L"remaster indirect 2",DXGI_FORMAT_R16G16B16A16_FLOAT,2);
    const auto near_light=[settings](const Frame& f,void* data,size_t){
        struct {float ambient[6][4],unused[3][4];std::uint32_t mask,view,none[2];float values[24];} c{};const auto& s=*settings;const float unit=1/f.units_to_meters;
        for(unsigned n=0;n<6;++n)for(unsigned k=0;k<3;++k)c.ambient[n][k]=f.ambient[n][k];
        const float values[]{s.indirect_metres*unit,s.indirect_occlusion_metres*unit,s.indirect_thickness_metres*unit,s.indirect_pixels*f.height/954,s.indirect_strength,s.indirect_occlusion,s.indirect_power,s.clearance_metres*unit,
            s.fade_start_metres*unit,s.fade_end_metres*unit,s.indirect_shaded,s.indirect_crowns,s.indirect_lit,s.indirect_saturation,s.indirect_moon,s.sun_contact_shaded,
            s.sun_contact_metres*unit,s.sun_contact_thickness_metres*unit,s.clearance_metres*unit,s.sun_contact_disc,s.sun_contact_large,s.sun_contact_small,s.sun_contact_pixels*f.height/954,s.sun_contact_colour};
        static_assert(sizeof(c)==Graph::MaxConstants,"RelightConstants of remaster_ao.hlsl");
        std::memcpy(c.values,values,sizeof(values));c.mask=f.sun_mask;c.view=s.view;std::memcpy(data,&c,sizeof(c));};
    // Contact shadows of large and small things; replaces contact_shadow.
    const Id sun_raw=texture(L"remaster sun contact raw",Share),foot_raw=texture(L"remaster foot raw",Share),far_raw=texture(L"remaster far shadow raw",Share),ground=texture(L"remaster ground shares",DXGI_FORMAT_R8G8B8A8_UNORM);
    p={};p.name="sun_contact";p.inputs=NeedSun;p.needs={"surface","crowns"};p.constants=near_light;
    p.stages={{STAGE(SunRay),{distance,distance,distance,distance,normal,Color,distance,distance,crowns},{sun_raw}}};add(p);
    // The foot of low things: takes some of the sky from the ground around them.
    p={};p.name="foot_shade";p.needs={"surface","crowns"};
    const auto foot_light=[near_light,settings](const Frame& f,void* data,size_t size){
        near_light(f,data,size);const auto& s=*settings;const float unit=1/f.units_to_meters;const float foot[]{s.foot_metres*unit,s.foot_least_metres*unit,s.foot_most_metres*unit,s.foot_strength};
        std::memcpy(reinterpret_cast<float(*)[4]>(data)[6],foot,16);};
    p.constants=foot_light;p.stages={{STAGE(FootRay),{distance,distance,distance,distance,normal,Color,distance,distance,crowns},{foot_raw}}};add(p);
    p={};p.name="far_shadows";p.inputs=NeedSun;p.needs={"surface","crowns"};
    p.constants=[near_light,settings](const Frame& f,void* data,size_t size){
        near_light(f,data,size);const auto& s=*settings;const float unit=1/f.units_to_meters;auto* row=reinterpret_cast<float(*)[4]>(data);  // rows of RelightConstants
        const float share[]{s.far_shadow_fade_metres*unit,s.far_shadow_end_metres*unit,1,0},reach[]{s.far_shadow_metres*unit,s.far_shadow_thickness_metres*unit,s.far_shadow_height_metres*unit,s.far_shadow_strength},in[]{s.far_shadow_near_metres*unit,s.far_shadow_full_metres*unit,0,0};
        std::memcpy(row[12],share,16);std::memcpy(row[14],reach,16);std::memcpy(row[15],in,16);};
    p.stages={{STAGE(FarRay),{distance,distance,distance,distance,normal,distance,distance,distance,crowns},{far_raw}}};add(p);
    // One filter and one composite for the three.
    p={};p.name="ground_shade";p.helper=true;p.needs={"surface"};p.follows={"sun_contact","foot_shade","far_shadows"};p.constants=foot_light;
    p.stages={{STAGE(GroundSoft),{distance,sun_raw,far_raw,foot_raw},{ground}},{STAGE(GroundShade),{distance,distance,distance,Reactive,normal,Color,ground},{ColorOut}}};add(p);
    p={};p.name="indirect_light";p.needs={"surface","crowns"};p.constants=near_light;
    p.stages={{STAGE(Emit),{distance,distance,distance,distance,normal,Color},{emit2},2},{STAGE(EmitHalf),{distance,distance,distance,distance,normal,emit2},{emit4},4},{STAGE(EmitHalf),{distance,distance,distance,distance,normal,emit4},{emit8},8},
        {STAGE(Trace),{distance,half,quarter,eighth,normal,emit2,emit4,distance,distance,emit8},{indirect},2},{STAGE(Untile),{half,distance,distance,distance,normal,indirect},{indirect2},2},
        {STAGE(SpreadA),{half,distance,distance,distance,normal,indirect2},{indirect},2},{STAGE(SpreadB),{half,distance,distance,distance,normal,indirect},{indirect2},2},
        {STAGE(Indirect),{distance,half,distance,Reactive,normal,Color,indirect2,distance,crowns},{ColorOut}}};add(p);
    // Sun and shade: the light of the game computed again and made clearer.
    const Id form_a=texture(L"remaster form distance",Distance,4),form_b=texture(L"remaster form distance 2",Distance,4),form=graph.Texture({L"remaster form",DXGI_FORMAT_R16G16B16A16_FLOAT,4,true}),form_raw=texture(L"remaster form raw",DXGI_FORMAT_R16G16B16A16_FLOAT,4),
        form_c=texture(L"remaster wide distance",Distance,4),wide=texture(L"remaster wide form",DXGI_FORMAT_R16G16B16A16_FLOAT,4),form_far=graph.Texture({L"remaster kept distance",Distance,4,true});
    p={};p.name="sun_and_shade";p.inputs=NeedSun;p.needs={"surface","crowns"};
    p.constants=[settings,ran,last=FrameConstants{}](const Frame& f,void* data,size_t)mutable{
        struct {float ambient[6][4],shade[4],relief[4],far_[4];std::uint32_t mask,view,unused[2];float before[5][4];} c{};const auto& s=*settings;const float unit=1/f.units_to_meters;
        for(unsigned n=0;n<6;++n)for(unsigned k=0;k<3;++k)c.ambient[n][k]=f.ambient[n][k];
        const float shade[]{s.shade_tint[0],s.shade_tint[1],s.shade_tint[2],s.shade_strength},relief[]{s.relief,s.relief_crowns,s.key_warmth,s.relief_lit},far_[]{s.fade_start_metres*unit,s.fade_end_metres*3*unit,.6f,s.crown_light};
        std::memcpy(c.shade,shade,16);std::memcpy(c.relief,relief,16);std::memcpy(c.far_,far_,16);c.mask=f.sun_mask;c.view=s.view;
        // The camera of the frame before, for what is kept from it.
        std::memcpy(c.before[0],last.ray,16);std::memcpy(c.before[1],last.right,16);std::memcpy(c.before[2],last.up,16);std::memcpy(c.before[3],last.forward,16);std::memcpy(c.before[4],last.eye,12);c.before[4][3]=last.size[0]==static_cast<float>(f.width)&&last.size[1]==static_cast<float>(f.height)?1.f:0.f;
        static_assert(sizeof(c)<=Graph::MaxConstants,"KeptConstants of remaster_ao.hlsl");
        if(!BuildFrameConstants(f,last))last={};std::memcpy(data,&c,sizeof(c));};
    p.stages={{STAGE(FormStart),{distance},{form_b},4},{STAGE(FormA),{form_b},{form_a},4},{STAGE(FormB),{form_a},{form_b},4},{STAGE(FormC),{form_b},{form_c},4},{STAGE(FormD),{form_c},{form_a},4},{STAGE(Wide),{form_a},{wide},4},
        {STAGE(Form),{form_b,form_b,form_b,form_b,normal,wide},{form_raw},4},{STAGE(FormSmooth),{form_b,form_b,form_b,form_b,form_raw},{wide},4},{STAGE(FormKeep),{form_b,form_far|Previous,form_b,form_b,wide,form|Previous},{form,form_far},4},
        {STAGE(Relight),{distance,form_b,distance,Reactive,normal,Color,form,half,crowns},{ColorOut}}};add(p);
    p={};p.name="aerial_perspective";p.needs={"surface"};p.constants=look;p.stages={{STAGE(Aerial),{distance,Color},{ColorOut}}};add(p);
    const auto air=[settings](const Frame& f,void* data,size_t){
        const float unit=1/f.units_to_meters;const auto& s=*settings;struct {float values[9];std::uint32_t view,unused[2];} c{{f.haze[0],f.haze[1],f.haze[2],s.fog_strength,
            s.fog_cell_metres*unit,s.fog_reach_metres*unit,s.fog_height_metres*unit,s.fog_limit,6*unit},s.view,{}};std::memcpy(data,&c,sizeof(c));};
    constexpr UINT Grid=512;const auto grid=[&](const wchar_t* name,DXGI_FORMAT format,bool history){return graph.Texture({name,format,1,history,Grid});};
    const Id land=texture(L"remaster land",Distance,8),marks=grid(L"remaster land marks",DXGI_FORMAT_R32_UINT,false),wet_marks=grid(L"remaster water marks",DXGI_FORMAT_R32_UINT,false),kept=grid(L"remaster land kept",DXGI_FORMAT_R32G32B32A32_FLOAT,true),
        wet=grid(L"remaster wet land",Scalar,false),mist_a=grid(L"remaster mist",DXGI_FORMAT_R32G32_FLOAT,false),mist_b=grid(L"remaster mist 2",DXGI_FORMAT_R32G32_FLOAT,false);
    p={};p.name="valley_fog";p.needs={"surface"};p.constants=air;
    p.stages={{STAGE(Land),{eighth},{land},8},{STAGE(ClearMarks),{},{marks,wet_marks},1,Grid},{STAGE(MarkLand),{eighth,land,Color,normal},{marks,wet_marks},8},{STAGE(KeepLand),{marks,wet_marks,kept|Previous},{kept},1,Grid},
        {STAGE(WetLand),{kept},{wet},1,Grid},{STAGE(Mist),{kept,wet},{mist_a},1,Grid},{STAGE(SoftMist),{mist_a},{mist_b},1,Grid},{STAGE(ValleyFog),{mist_b,distance,Color},{ColorOut}}};add(p);
    const Id open=texture(L"remaster open air",Share,4),beam=texture(L"remaster shafts",Share,4);
    p={};p.name="light_shafts";p.inputs=NeedSun;p.needs={"surface"};p.constants=look;
    // The usual view has the sun behind the camera. Glow() of the ray nearest to the sun: below this the pass adds
    // less than a fifth of a display step.
    p.idle=[settings](const Frame& f){
        FrameConstants c;if(settings->view||!BuildFrameConstants(f,c))return false;double along=0;for(unsigned k=0;k<3;++k)along+=static_cast<double>(c.sun[k])*c.forward[k];
        const double x=(std::max)(std::fabs(c.ray[2]),std::fabs(c.ray[0]*c.size[0]+c.ray[2])),y=(std::max)(std::fabs(c.ray[3]),std::fabs(c.ray[1]*c.size[1]+c.ray[3]));
        const double apart=std::acos((std::min)((std::max)(along,-1.),1.))-std::atan(std::sqrt(x*x+y*y)),glow=apart>0?std::pow(.5+.5*std::cos(apart),6):1;return glow*settings->shaft_strength<.0008;};
    p.stages={{STAGE(Open),{quarter},{open},4},{STAGE(ShaftNear),{open},{beam},4},{STAGE(ShaftFar),{beam},{open},4},{STAGE(Shafts),{distance,open,Color},{ColorOut}}};add(p);
    const Id tone=texture(L"remaster tone",Scalar,4),base=texture(L"remaster base tone",Scalar,4),part=texture(L"remaster base part",Scalar,4);
    p={};p.name="tone";p.helper=true;p.constants=look;p.stages={{STAGE(ToneMap),{Color},{tone},4},{STAGE(BaseA),{tone},{base},4},{STAGE(BaseB),{base},{part},4},{STAGE(BaseC),{part},{base},4}};add(p);
    Id down[5],up[4];for(unsigned n=0;n<5;++n)down[n]=texture(L"remaster bloom down",Light,2u<<n);for(unsigned n=0;n<4;++n)up[n]=texture(L"remaster bloom up",Light,2u<<n);
    p={};p.name="bloom";p.needs={"tone"};p.constants=look;p.stages={{STAGE(Highlights),{Color},{down[0]},2}};
    for(unsigned n=1;n<5;++n)p.stages.push_back({STAGE(BloomDown),{down[n-1]},{down[n]},2u<<n});
    for(unsigned n=4;n--;)p.stages.push_back({STAGE(BloomUp),{n==3?down[4]:up[n+1],down[n]},{up[n]},2u<<n});
    add(p);
    for(const char* name:{"local_contrast","grading"}){p={};p.name=name;p.needs={"tone"};add(p);}  // branches of "finish"
    p={};p.name="finish";p.helper=true;p.follows={"bloom","local_contrast","grading"};p.constants=look;p.stages={{STAGE(Finish),{Color,up[0],base,tone},{ColorOut}}};add(p);
    // Shadows of clouds, last so that they are a plain factor on the finished picture (CloudShadow). The game
    // sends no time that stands still with a pause (its own water runs on as well), so this is real time; a gap
    // in the pictures moves no cloud.
    struct Air {std::chrono::steady_clock::time_point last{};double seconds=0;};const auto wind=std::make_shared<Air>();
    const Id clouds=graph.Texture({L"remaster clouds",DXGI_FORMAT_R16G16_FLOAT,1,false,512});
    p={};p.name="cloud_shadows";p.inputs=NeedSun;p.needs={"surface"};p.idle=[settings](const Frame& f){return !settings->view&&CloudLight(f)<=0;};
    p.constants=[settings,wind](const Frame& f,void* data,size_t){
        struct {float taken[6][4],cloud[4],way[4],map[4];std::uint32_t mask,view,none[2];} c{};const auto& s=*settings;const float unit=1/f.units_to_meters,light=CloudLight(f);
        const auto taken=CloudTaken(f);for(unsigned k=0;k<3;++k)c.taken[0][k]=taken[k];
        const auto now=std::chrono::steady_clock::now();wind->seconds+=(std::min)(std::chrono::duration<double>(now-wind->last).count(),.1);wind->last=now;
        const double way=(f.air_seconds>=0?f.air_seconds:wind->seconds)*s.cloud_wind/s.cloud_metres;
        const float cloud[]{s.cloud_strength,1/(s.cloud_metres*unit),s.cloud_cover,s.cloud_soft},blown[]{static_cast<float>(way*.8),static_cast<float>(way*.6),light,0};
        // The pattern lies around the point looked at, where the sun through it meets height 0.
        Reconstruction::CameraBasis basis;if(light>0&&Reconstruction::DeriveCameraBasis(f.camera,basis)){const float ground=s.haze_ground_metres*unit,far_=(std::max)(basis.position[2]-ground,0.f)/(std::max)(-basis.forward[2],.35f);
            for(unsigned k=0;k<2;++k)c.map[k]=basis.position[k]+basis.forward[k]*far_-f.sun.direction[k]/f.sun.direction[2]*ground;}
        c.map[2]=s.cloud_metres*unit/40;
        std::memcpy(c.cloud,cloud,16);std::memcpy(c.way,blown,16);c.mask=f.sun_mask;c.view=s.view;std::memcpy(data,&c,sizeof(c));};
    p.stages={{STAGE(CloudMap),{},{clouds},1,512},{STAGE(CloudShadow),{distance,distance,distance,distance,normal,Color,clouds},{ColorOut}}};add(p);
#undef STAGE
    return hr;
}
}

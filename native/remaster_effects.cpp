#include "remaster_effects.h"
#include "remaster_shaders.h"
#include <algorithm>
#include <cstring>
namespace On12Graphics::Remaster {
HRESULT AddAmbient(Graph& graph,const AmbientSettings* settings,SurfaceResources* surface){
    if(!settings)return E_POINTER;
    const Id distance=graph.Texture({L"remaster distance",DXGI_FORMAT_R32_FLOAT}),half=graph.Texture({L"remaster distance 1/2",DXGI_FORMAT_R32_FLOAT,2}),
        quarter=graph.Texture({L"remaster distance 1/4",DXGI_FORMAT_R32_FLOAT,4}),eighth=graph.Texture({L"remaster distance 1/8",DXGI_FORMAT_R32_FLOAT,8}),
        normal=graph.Texture({L"remaster normal",DXGI_FORMAT_R10G10B10A2_UNORM}),
        raw=graph.Texture({L"remaster occlusion raw",DXGI_FORMAT_R8_UNORM}),occlusion=graph.Texture({L"remaster occlusion",DXGI_FORMAT_R8_UNORM}),
        contact_raw=graph.Texture({L"remaster contact raw",DXGI_FORMAT_R8_UNORM}),contact=graph.Texture({L"remaster contact",DXGI_FORMAT_R8_UNORM});
    if(surface)*surface={distance,normal};
    // The composite's flags follow what runs, which the graph only knows per frame.
    const auto fill=[settings,&graph](const Frame& f,void* data,size_t){
        struct {float values[8];std::uint32_t occlusion,contact,view,pad;} c{};const float unit=1/f.units_to_meters;const auto& s=*settings;
        const float values[]{s.radius_metres*unit,s.max_pixels,s.strength,s.fade_start_metres*unit,s.fade_end_metres*unit,s.contact_metres*unit,s.contact_thickness_metres*unit,s.contact_strength};
        std::memcpy(c.values,values,sizeof(values));const auto& ran=graph.Ran();
        c.occlusion=std::find(ran.begin(),ran.end(),"ambient_occlusion")!=ran.end();c.contact=std::find(ran.begin(),ran.end(),"contact_shadow")!=ran.end();c.view=s.view;
        std::memcpy(data,&c,sizeof(c));
    };
#define STAGE(entry) #entry,g_##entry,sizeof(g_##entry)
    PassDesc prepare;prepare.name="surface";prepare.helper=true;prepare.inputs=Need(Depth)|NeedCamera;prepare.constants=fill;
    prepare.stages={{STAGE(Linearize),{Depth},{distance}},{STAGE(Halve),{distance},{half},2},{STAGE(Halve),{half},{quarter},4},{STAGE(Halve),{quarter},{eighth},8},{STAGE(Normals),{distance},{normal}}};
    HRESULT hr=graph.Add(std::move(prepare));if(FAILED(hr))return hr;
    PassDesc ao;ao.name="ambient_occlusion";ao.needs={"surface"};ao.constants=fill;
    ao.stages={{STAGE(Occlusion),{distance,half,quarter,eighth,normal},{raw}},{STAGE(DenoiseNear),{distance,raw},{occlusion}},{STAGE(DenoiseFar),{distance,occlusion},{raw}}};
    hr=graph.Add(std::move(ao));if(FAILED(hr))return hr;
    PassDesc shadow;shadow.name="contact_shadow";shadow.inputs=NeedSun;shadow.needs={"surface"};shadow.constants=fill;
    shadow.stages={{STAGE(Contact),{distance,half,quarter,eighth,normal},{contact_raw}},{STAGE(DenoiseNear),{distance,contact_raw},{contact}}};
    hr=graph.Add(std::move(shadow));if(FAILED(hr))return hr;
    PassDesc shade;shade.name="shade";shade.helper=true;shade.needs={"surface"};shade.follows={"ambient_occlusion","contact_shadow"};shade.constants=fill;
    shade.stages={{STAGE(Apply),{distance,raw,contact,Reactive,normal,Color},{ColorOut}}};
#undef STAGE
    return graph.Add(std::move(shade));
}
}

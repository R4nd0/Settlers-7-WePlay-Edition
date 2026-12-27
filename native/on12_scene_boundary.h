#pragma once
#include "water_on12_identity.h"
#include "on12_scene_projection.h"
#include "on12_projection_binding.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace On12Graphics {
// Exact original programs, not blend-state or draw-count guesses.
class SceneBoundary {
public:
    enum class Role { Other, Ui, Composite, NativeAntialiasing, GroundFog, CloudLayer };
    void Vertex(IDirect3DVertexShader9* value){vertex_=Classify(value,true,&geometry_,&projection_);}
    void Pixel(IDirect3DPixelShader9* value){pixel_=Classify(value,false);}
    bool CachedVertex(IDirect3DVertexShader9* value){return Cached(value,true,vertex_,&geometry_,&projection_);}
    bool CachedPixel(IDirect3DPixelShader9* value){return Cached(value,false,pixel_);}
    void Refresh(IDirect3DDevice9* device){Microsoft::WRL::ComPtr<IDirect3DVertexShader9> v;Microsoft::WRL::ComPtr<IDirect3DPixelShader9> p;
        if(SUCCEEDED(device->GetVertexShader(&v)))Vertex(v.Get());else{vertex_=Role::Other;geometry_=false;projection_=0;}
        if(SUCCEEDED(device->GetPixelShader(&p)))Pixel(p.Get());else pixel_=Role::Other;}
    Role Current()const{return vertex_==pixel_?vertex_:Role::Other;}
    // The pass that lays the mist of the map and the air over the finished ground (PSScatteringMain; the same program in
    // every edition and quality): one opaque draw over the whole picture, into another target than the ground.
    bool GroundFog()const{return pixel_==Role::GroundFog;}
    // The pass that lays the drifting banks of mist and clouds over that (PSCloudBlendMain, likewise the same everywhere):
    // one blended draw over the whole picture, drawn small before. Its alpha is the share it hides.
    bool CloudLayer()const{return pixel_==Role::CloudLayer;}
    bool Geometry()const{return geometry_;}
    UINT ProjectionRegister()const{return projection_;}
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
    void FixtureUi(IDirect3DVertexShader9* v,IDirect3DPixelShader9* p){fixture_vertex_=v;fixture_pixel_=p;}
#endif
    size_t Programs()const{return count_;}
    void Reset(){for(auto& x:cache_)x={};count_=0;place_={};vertex_=pixel_=Role::Other;geometry_=false;projection_=0;}
    bool NativeUi(IDirect3DDevice9* device,UINT width,UINT height)const{
        if(Current()!=Role::Ui)return false;
        std::array<float,16> m{};if(FAILED(device->GetVertexShaderConstantF(64,m.data(),4)))return false;
        const float x=2.0f/width,y=-2.0f/height;
        return std::isfinite(m[0])&&std::isfinite(m[5])&&std::fabs(m[0]-x)<1e-7f&&std::fabs(m[5]-y)<1e-7f;
    }
private:
    struct Entry{Microsoft::WRL::ComPtr<IUnknown> object;Role role=Role::Other;bool vertex=false,geometry=false;UINT projection=0;};
    // Entry of a program: the row its address falls on, checked, else a walk over all of them. A program
    // without an entry is read anew at every bind, so there is room for more than a game has.
    std::array<Entry,4096> cache_{};size_t count_=0;std::array<std::uint16_t,1024> place_{};Role vertex_=Role::Other,pixel_=Role::Other;
    bool geometry_=false;
    UINT projection_=0;
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
    Microsoft::WRL::ComPtr<IDirect3DVertexShader9> fixture_vertex_;
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> fixture_pixel_;
#endif
    bool Cached(IUnknown* object,bool vertex,Role& role,bool* geometry=nullptr,UINT* projection=nullptr){if(!object){role=Role::Other;if(geometry)*geometry=false;if(projection)*projection=0;return true;}
        const auto* found=Find(object,vertex);if(!found)return false;role=found->role;if(geometry)*geometry=found->geometry;if(projection)*projection=found->projection;return true;}
    const Entry* Find(IUnknown* object,bool vertex){
        const auto at=reinterpret_cast<std::uintptr_t>(object);auto& place=place_[(at>>4^at>>14)%place_.size()];
        if(place<count_&&cache_[place].object.Get()==object&&cache_[place].vertex==vertex)return &cache_[place];
        for(size_t i=0;i<count_;++i)if(cache_[i].object.Get()==object&&cache_[i].vertex==vertex){place=static_cast<std::uint16_t>(i);return &cache_[i];}
        return nullptr;}
    template<class T> Role Classify(T* shader,bool vertex,bool* geometry=nullptr,UINT* projection=nullptr){
        if(geometry)*geometry=false;
        if(projection)*projection=0;
        if(!shader)return Role::Other;
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
        if((vertex&&static_cast<IUnknown*>(shader)==fixture_vertex_.Get())||(!vertex&&static_cast<IUnknown*>(shader)==fixture_pixel_.Get()))return Role::Ui;
#endif
        if(const auto* found=Find(shader,vertex)){if(geometry)*geometry=found->geometry;if(projection)*projection=found->projection;return found->role;}
        UINT bytes=0;Role role=Role::Other;bool geometry_candidate=false;UINT projection_register=0;
        if(SUCCEEDED(shader->GetFunction(nullptr,&bytes))&&bytes&&bytes<=65536&&(vertex||bytes==1108||bytes==2872||bytes==1740||bytes==1424||bytes==776)){
            std::vector<unsigned char> code(bytes);std::string hash;
            if(SUCCEEDED(shader->GetFunction(code.data(),&bytes))&&bytes==code.size()){
                if(vertex){projection_register=ProjectionRegisterForShader(code.data(),bytes);geometry_candidate=projection_register!=0;}
                if(((vertex&&(bytes==484||bytes==824||bytes==560))||(!vertex&&(bytes==1108||bytes==2872||bytes==1740||bytes==1424||bytes==776)))&&WaterOn12Identity::Hash(code.data(),bytes,hash)){
                if(hash==(vertex?"0fafd8564b812ef5d8609329052df4be741f015c3c3b51b0946420e0fe6880f3":"69b5a31786c16faf4c06b1592c6925f745230ac27d7729db78d330fdf084aae6"))role=Role::Ui;
                if(hash==(vertex?"8b74b5b4a2057fc68df5d35f0a9599a18907ad81990f1ee9ac509010086df51e":"9907ad7dca3ced9b1e3e331bee8065ed6c7b606e5275a7aab52fe30ca96bb58b"))role=Role::Composite;
                if(hash==(vertex?"841d6d3c131d39653dc92814be69f0348c577e54948d6c18b4b47a9b2fc73276":"c5664a81c87f7eb4da5cee1a223f02a50138f803e6da0ece29dfdee36093af4b"))role=Role::NativeAntialiasing;
                if(!vertex&&hash=="ee7e0d4ee3767f4ee3ea3e368ad215e257f1f9c4bccfd0572ec33b7d2f08186c")role=Role::GroundFog;
                if(!vertex&&hash=="336506bf4bdb9d0cd7f20b5539eea4a26c3a9ea515601fbe20ae2383c3698f4a")role=Role::CloudLayer;
                }
            }
        }
        if(role!=Role::Other){geometry_candidate=false;projection_register=0;}if(geometry)*geometry=geometry_candidate;if(projection)*projection=projection_register;
        if(count_<cache_.size()){auto& e=cache_[count_++];e.object=shader;e.vertex=vertex;e.role=role;e.geometry=geometry_candidate;e.projection=projection_register;}return role;
    }
};
}

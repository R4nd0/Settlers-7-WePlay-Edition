#include "on12_reactive_sources.h"
#include <cstdio>
namespace {unsigned checks=0;bool Check(bool value,UINT line){++checks;if(!value)std::fprintf(stderr,"reactive sources check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 1;FILE* file=nullptr;REQUIRE(!_wfopen_s(&file,argv[1],L"rb")&&file);std::fseek(file,0,SEEK_END);const auto bytes=std::ftell(file);std::rewind(file);
    REQUIRE(bytes>=52&&bytes<=52+1024*68);std::vector<unsigned char> raw(bytes);const auto read=std::fread(raw.data(),1,raw.size(),file);std::fclose(file);REQUIRE(read==raw.size());
    On12Graphics::ReactiveSources sources;REQUIRE(sources.Load(raw.data(),raw.size())&&sources.Has(sources.Water)&&sources.Has(sources.MainColourAnchor));
    const auto pairs=sources.Size();for(size_t n=0;n<raw.size();++n)REQUIRE(!sources.Load(raw.data(),n)&&!sources.Size());
    REQUIRE(sources.Load(raw.data(),raw.size()));auto corrupt=raw;corrupt.back()^=1;REQUIRE(!sources.Load(corrupt.data(),corrupt.size())&&!sources.Size());
    using Selection=On12Graphics::ReactiveSelection;Selection selection;Selection::Camera camera{};camera[0]=camera[5]=camera[10]=camera[15]=1;
    Selection::Draw anchor;anchor.resource=19;anchor.full=true;anchor.geometry=true;anchor.camera_known=true;anchor.camera=camera;anchor.role=sources.MainColourAnchor;
    Selection::Draw blend=anchor;blend.role=0;blend.blend=true;blend.geometry=false;blend.camera_known=false;
    selection.Begin(1);REQUIRE(!selection.Observe(anchor)&&!selection.Selected());REQUIRE(selection.Depth(camera));
    REQUIRE(!selection.Observe(anchor)&&selection.Selected()&&selection.Colour()==19&&selection.Observe(blend));
    // A static-blend role stays an ordinary blended candidate for selection;
    // only the host's reactive-mask write is skipped for it.
    auto decal=blend;decal.role=sources.StaticBlend;REQUIRE(selection.Observe(decal)&&selection.Selected());
    auto other=blend;other.resource=8;REQUIRE(!selection.Observe(other)&&selection.Selected());
    auto water=anchor;water.role=sources.Water;water.blend=false;REQUIRE(selection.Observe(water));water.role=0;REQUIRE(!selection.Observe(water));
    auto reflection=anchor;reflection.resource=23;reflection.camera[12]=1;REQUIRE(!selection.Observe(reflection)&&selection.Selected());
    reflection.camera=camera;REQUIRE(!selection.Observe(reflection)&&!selection.Selected()&&!selection.Observe(blend));
    selection.Begin(2);REQUIRE(selection.Depth(camera));REQUIRE(!selection.Observe(blend)&&!selection.Observe(anchor)&&!selection.Selected());
    selection.Begin(3);REQUIRE(selection.Depth(camera));for(UINT n=0;n<100;++n)REQUIRE(!selection.Observe(other));
    REQUIRE(!selection.Observe(anchor)&&selection.Selected()&&selection.Observe(blend));
    auto changed=camera;changed[12]=1;REQUIRE(!selection.Depth(changed)&&!selection.Selected());
    selection.Begin(4);camera[0]=NAN;REQUIRE(!selection.Depth(camera)&&!selection.Selected());
    selection.Begin(0);REQUIRE(!selection.Selected());
    std::printf("{\"passed\":true,\"checks\":%u,\"pairs\":%zu,\"cpu_only\":true,\"reactive_qualified\":false}\n",checks,pairs);return 0;
}

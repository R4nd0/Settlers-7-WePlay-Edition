#include "on12_reactive_probe.h"
#include <thread>
#include <sstream>
#include <cstdio>
#include <memory>
namespace {unsigned checks=0;bool Check(bool value,UINT line){++checks;if(!value)std::fprintf(stderr,"reactive probe check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
struct Identity: IUnknown {
    ULONG refs=1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** output)override{if(!output)return E_POINTER;*output=nullptr;if(iid!=__uuidof(IUnknown))return E_NOINTERFACE;*output=this;AddRef();return S_OK;}
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}ULONG STDMETHODCALLTYPE Release()override{return --refs;}
};
struct Alias: IUnknown {
    Identity& identity;explicit Alias(Identity& value):identity(value){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** output)override{return identity.QueryInterface(iid,output);}
    ULONG STDMETHODCALLTYPE AddRef()override{return identity.AddRef();}ULONG STDMETHODCALLTYPE Release()override{return identity.Release();}
};
}
int main(){using On12Graphics::ReactiveProbe;ReactiveProbe probe;REQUIRE(probe.Arm(1,2));
    ReactiveProbe::Entry entry;entry.vertex=std::string(64,'a');entry.pixel=std::string(64,'b');entry.state[0]=1;entry.state[8]=1;
    entry.textures[7]={1,D3DRTYPE_TEXTURE,64,64,1,D3DFMT_L8,D3DUSAGE_RENDERTARGET,D3DPOOL_DEFAULT,1};
    unsigned reads=0;auto read=[&](ReactiveProbe::Entry& value){++reads;value=entry;return true;};
    probe.Observe(read);REQUIRE(reads==0);probe.Begin(10);probe.Observe(read);probe.Observe(read);
    std::thread foreign([&]{probe.Observe(read);});foreign.join();REQUIRE(reads==2&&!probe.End());
    probe.Begin(11);probe.Observe(read);entry.state[8]=0;probe.Observe(read);REQUIRE(probe.End()&&!probe.Active());
    std::ostringstream report;probe.Json(report);const auto text=report.str();REQUIRE(text.find("\"count\":3")!=std::string::npos&&text.find("\"count\":1")!=std::string::npos);
    REQUIRE(text.find("\"captured\":2")!=std::string::npos&&text.find("\"failures\":0")!=std::string::npos&&text.find("\"dropped\":0")!=std::string::npos);
    REQUIRE(text.find("\"texture7_bound\":1")!=std::string::npos&&text.find("\"texture7_width\":64")!=std::string::npos&&text.find("\"texture7_usage\":1")!=std::string::npos);
    REQUIRE(!probe.Arm(1,2)&&!probe.Arm(2,5)&&probe.Arm(2,2));probe.Begin(12);
    probe.Observe([](ReactiveProbe::Entry&){return false;});probe.Observe([](ReactiveProbe::Entry&)->bool{throw 1;});
    probe.Observe([](ReactiveProbe::Entry& value){value.vertex="untrusted\"text";return true;});
    std::ostringstream failed;probe.Json(failed);REQUIRE(failed.str().find("\"failures\":3")!=std::string::npos);
    probe.Stop();REQUIRE(!probe.Active());
    REQUIRE(probe.Arm(3,2));probe.Begin(13);
    for(UINT n=0;n<1025;++n){entry.state[1]=n+1;probe.Observe([&](ReactiveProbe::Entry& value){value=entry;return true;});}
    std::ostringstream bounded;probe.Json(bounded);REQUIRE(bounded.str().find("\"dropped\":1")!=std::string::npos);probe.Stop();
    REQUIRE(probe.Arm(4,2));probe.Begin(14);reads=0;
    for(UINT n=0;n<32769;++n)probe.Observe(read);
    std::ostringstream draw_bound;probe.Json(draw_bound);REQUIRE(reads==32768&&draw_bound.str().find("\"dropped\":1")!=std::string::npos);probe.Stop();
    REQUIRE(probe.Arm(5,2));probe.Begin(15);
    entry.textures[0]={1,D3DRTYPE_TEXTURE,256,128,1,D3DFMT_A8R8G8B8,D3DUSAGE_RENDERTARGET,D3DPOOL_DEFAULT,1};
    entry.textures[2]={1,D3DRTYPE_VOLUMETEXTURE,64,32,16,D3DFMT_L8,0,D3DPOOL_MANAGED,1};
    probe.Observe(read);probe.Observe(read);entry.textures[0][6]=0;probe.Observe(read);
    entry.textures[2][4]=32;probe.Observe(read);entry.textures[15]={1,D3DRTYPE_CUBETEXTURE,16,16,1,D3DFMT_A8R8G8B8,0,D3DPOOL_MANAGED,1};probe.Observe(read);
    REQUIRE(!probe.End());probe.Begin(16);entry.textures[15]={};probe.Observe(read);REQUIRE(probe.End());
    std::ostringstream textures;probe.Json(textures);const auto captured=textures.str();
    REQUIRE(captured.find("\"count\":2")!=std::string::npos&&captured.find("\"count\":1")!=std::string::npos);
    REQUIRE(captured.find("\"slot\":0,\"bound\":1,\"type\":3,\"width\":256,\"height\":128,\"depth\":1,\"format\":21,\"usage\":1")!=std::string::npos);
    REQUIRE(captured.find("\"slot\":2,\"bound\":1,\"type\":4,\"width\":64,\"height\":32,\"depth\":16")!=std::string::npos&&captured.find("\"depth\":32")!=std::string::npos);
    REQUIRE(captured.find("\"slot\":15,\"bound\":1,\"type\":5")!=std::string::npos&&captured.find("\"slot\":15,\"bound\":0")!=std::string::npos);
    {
        Identity a,b;Alias alias(a);ReactiveProbe identities;
        REQUIRE(!identities.TextureIdentity(&a)&&a.refs==1&&identities.Arm(1,2));identities.Begin(1);
        REQUIRE(identities.TextureIdentity(&a)==1&&identities.TextureIdentity(&alias)==1&&a.refs==2);
        REQUIRE(identities.TextureIdentity(&b)==2&&b.refs==2);
        DWORD foreign_id=99;std::thread foreign_identity([&]{foreign_id=identities.TextureIdentity(&a);});foreign_identity.join();REQUIRE(!foreign_id&&a.refs==2);
        REQUIRE(!identities.End()&&a.refs==2);identities.Begin(2);REQUIRE(identities.TextureIdentity(&alias)==1&&identities.End()&&a.refs==1&&b.refs==1);
        REQUIRE(!identities.TextureIdentity(&a));
        REQUIRE(identities.Arm(2,2));identities.Begin(3);REQUIRE(identities.TextureIdentity(&a)==1&&a.refs==2);identities.Stop();REQUIRE(a.refs==1);
    }
    {
        std::vector<std::unique_ptr<Identity>> values;for(DWORD n=0;n<=ReactiveProbe::MaxTextureIdentities;++n)values.push_back(std::make_unique<Identity>());
        ReactiveProbe identities;REQUIRE(identities.Arm(1,2));identities.Begin(1);
        for(DWORD n=0;n<ReactiveProbe::MaxTextureIdentities;++n)REQUIRE(identities.TextureIdentity(values[n].get())==n+1);
        REQUIRE(!identities.TextureIdentity(values.back().get())&&values.back()->refs==1);
        std::ostringstream limit;identities.Json(limit);REQUIRE(limit.str().find("\"texture_identity_overflow\":1")!=std::string::npos);
        identities.Stop();for(const auto& value:values)REQUIRE(value->refs==1);
    }
    {
        ReactiveProbe maximal;REQUIRE(maximal.Arm(1,2));maximal.Begin(UINT64_MAX);
        ReactiveProbe::Entry full;full.vertex=std::string(64,'f');full.pixel=std::string(64,'e');full.state.fill(UINT32_MAX);
        full.target_texture=UINT32_MAX;full.target_texture_result=E_FAIL;for(auto& texture:full.textures)texture.fill(UINT32_MAX);
        for(DWORD n=0;n<1024;++n){full.state[0]=n;maximal.Observe([&](ReactiveProbe::Entry& value){value=full;return true;});}
        std::ostringstream report_maximal;maximal.Json(report_maximal);const auto bytes=report_maximal.str();
        REQUIRE(bytes.size()>1024*1024&&bytes.size()<=ReactiveProbe::MaxReportBytes);
        REQUIRE(bytes.find("\"dropped\":0")!=std::string::npos&&bytes.find("\"slot\":15")!=std::string::npos);maximal.Stop();
    }
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"rendering_changed\":false,\"reactive_qualified\":false}\n",checks);return 0;
}

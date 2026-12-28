// CPU check of the hook's extension point: order, nesting and defaults; and of the edit in on12_fog_finite.h.
#include "on12_fog_finite.h"
#include "on12_hook_feature.h"
#include <cstdio>
#include <sstream>
#include <string>
static std::string calls;
template<char Name> struct Probe:On12Graphics::HookFeature {
    static void Note(const char* what){calls+=Name;calls+=what;calls+=' ';}
    static void Command()noexcept{Note("c");}
    static void Rebind()noexcept{Note("b");}
    static void Report(std::ostringstream& text){text<<",\""<<Name<<"\":1";}
    static void Release(IDirect3DDevice9*)noexcept{Note("r");}
    static void Stop(IDirect3DDevice9*)noexcept{Note("s");}
    struct Draw{explicit Draw(IDirect3DDevice9*)noexcept{Note("<");}~Draw(){Note(">");}};
};
struct Silent:On12Graphics::HookFeature {};
struct Switch:On12Graphics::HookFeature {static void Command()noexcept{calls+="switch ";}};
int main(){
    using All=On12Graphics::HookFeatures<Probe<'A'>,Silent,Switch,Probe<'B'>>;unsigned checks=0,failed=0;
    const auto expect=[&](const char* wanted){++checks;if(calls!=wanted){++failed;std::fprintf(stderr,"wanted %s, got %s\n",wanted,calls.c_str());}calls.clear();};
    All::Command();expect("Ac switch Bc ");All::Rebind();expect("Ab Bb ");All::Release(nullptr);expect("Ar Br ");All::Stop(nullptr);expect("As Bs ");
    {const All::Draw draw(nullptr);calls+="draw ";}expect("A< B< draw B> A> ");
    std::ostringstream text;All::Report(text);calls=text.str();expect(",\"A\":1,\"B\":1");
    On12Graphics::HookFeatures<>::Command();{const On12Graphics::HookFeatures<Silent,Switch>::Draw none(nullptr);}expect("");
    {   // Not the game's program: only the words the edit looks at.
        using Fog=On12Graphics::FogFinite;std::vector<std::uint32_t> source(Fog::Words),made;source.front()=0xffff0300;source.back()=0xffff;source[Fog::Definitions]=0x05000051;
        const std::uint32_t one[]{0x03000020,0x80010002,0x80ff0000,0xa0aa0001},two[]{0x03000020,0x80020002,0x80550000,0xa0aa0001};
        for(size_t n=0;n<4;++n){source[Fog::FirstPow+n]=one[n];source[Fog::SecondPow+n]=two[n];}
        const bool good=Fog::Generate(source,made)&&made.size()==Fog::Words+10&&made[Fog::Definitions]==0x05000051&&made[Fog::Definitions+2]==Fog::Limit&&made[Fog::Definitions+6]==0x05000051
            &&made[Fog::FirstPow+6]==one[0]&&made[Fog::FirstPow+8]==0x8bff0000&&made[Fog::SecondPow+8]==0x8b550000&&made[Fog::SecondPow+10]==0x0300000a&&made.back()==0xffff;
        source[Fog::SecondPow+2]^=1;calls=good&&!Fog::Generate(source,made)?"fog ":"fog edit";expect("fog ");}
    std::printf("{\"passed\":%s,\"checks\":%u,\"cpu_only\":true}\n",failed?"false":"true",checks);return failed?1:0;
}

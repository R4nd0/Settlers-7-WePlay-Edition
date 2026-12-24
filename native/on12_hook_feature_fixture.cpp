// CPU check of the hook's extension point: order, nesting and defaults.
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
    std::printf("{\"passed\":%s,\"checks\":%u,\"cpu_only\":true}\n",failed?"false":"true",checks);return failed?1:0;
}

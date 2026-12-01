#include "on12_motion_assets.h"
#include "on12_pose_bindings.h"
#include <cstdio>
namespace {
unsigned checks=0;bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"motion assets check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
std::vector<unsigned char> Read(const wchar_t* path){FILE* file=nullptr;if(_wfopen_s(&file,path,L"rb")||!file)return {};
    std::fseek(file,0,SEEK_END);const long bytes=std::ftell(file);std::rewind(file);std::vector<unsigned char> data;
    if(bytes>0&&bytes<=16*1024*1024){data.resize(bytes);if(std::fread(data.data(),1,data.size(),file)!=data.size())data.clear();}std::fclose(file);return data;}
void Set(std::vector<unsigned char>& data,size_t at,DWORD value){std::memcpy(data.data()+at,&value,4);}
bool Sign(std::vector<unsigned char>& data){std::string hash;if(!WaterOn12Identity::Hash(data.data()+52,static_cast<ULONG>(data.size()-52),hash))return false;
    auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};for(size_t n=0;n<32;++n)data[20+n]=static_cast<unsigned char>((digit(hash[n*2])<<4)|digit(hash[n*2+1]));return true;}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=4&&argc!=5&&argc!=6)return 1;const auto expected_count=argc>=5?wcstoul(argv[4],nullptr,10):1ul;if(!expected_count||expected_count>256)return 1;
    const bool native=argc==6&&!wcscmp(argv[5],L"native");if(argc==6&&!native)return 1;
    const auto data=Read(argv[1]),vertex=Read(argv[2]),pixel=Read(argv[3]);REQUIRE(!data.empty()&&!vertex.empty()&&!pixel.empty());
    std::string vs,ps;REQUIRE(native?(On12Graphics::ExecutableShaderKey(vertex.data(),vertex.size(),vs)&&On12Graphics::ExecutableShaderKey(pixel.data(),pixel.size(),ps))
        :(WaterOn12Identity::Hash(vertex.data(),static_cast<ULONG>(vertex.size()),vs)&&WaterOn12Identity::Hash(pixel.data(),static_cast<ULONG>(pixel.size()),ps)));
    On12Graphics::MotionShaderAssets assets;REQUIRE(assets.Load(data.data(),data.size())&&assets.Size()==expected_count);
    const auto identity=assets.Fingerprint();REQUIRE(identity.size()==64);
    const auto* found=assets.Find(vs,ps,native);REQUIRE(found&&found->target==1&&found->previous_sampler==3&&found->raster!=found->confidence);
    const bool alpha_enabled=found->alpha_history;
    if(expected_count==1){On12Graphics::PoseBindings pixel_bindings;REQUIRE(pixel_bindings.Load(found->pixel.data(),found->pixel.size()*4));
        On12Graphics::PoseBindings bindings;REQUIRE(bindings.Load(found->vertex.data(),found->vertex.size()*4)&&bindings.floats[12]&&bindings.floats[68]&&bindings.floats[80]);
        On12Graphics::ShaderPose logical,physical;logical.floats[12*4+3]=1;physical=logical;
        REQUIRE(bindings.Matches(logical,physical,0,0,0,64,64));physical.floats[12*4]+=.25f;
        REQUIRE(!bindings.Matches(logical,physical,0,0,0,64,64));physical=logical;
        physical.floats[12*4]+=2*.25f/64;physical.floats[12*4+1]-=2*-.375f/64;
        REQUIRE(bindings.Matches(logical,physical,12,.25f,-.375f,64,64));physical.floats[68*4]=1;
        REQUIRE(!bindings.Matches(logical,physical,12,.25f,-.375f,64,64));}
    REQUIRE(!assets.Find(ps,vs,native)&&!assets.Find(vs,std::string(64,'0'),native)&&!assets.Find(vs,ps,!native));
    for(size_t size=0;size<data.size();size+=7)REQUIRE(!assets.Load(data.data(),size)&&assets.Size()==0);
    auto corrupt=data;corrupt.back()^=1;REQUIRE(!assets.Load(corrupt.data(),corrupt.size())&&assets.Size()==0&&assets.Fingerprint().empty());
    corrupt=data;Set(corrupt,52+72,0);REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));
    corrupt=data;Set(corrupt,52+64,0xffffffff);REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));
    DWORD format=0;std::memcpy(&format,data.data()+8,4);
    corrupt=data;Set(corrupt,8,2);Set(corrupt,52+92,0);REQUIRE(Sign(corrupt));
    if(format<3)REQUIRE(assets.Load(corrupt.data(),corrupt.size())&&!assets.Find(vs,ps,native)->alpha_history);
    else REQUIRE(!assets.Load(corrupt.data(),corrupt.size()));
    Set(corrupt,52+92,1);Set(corrupt,8,1);REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));
    Set(corrupt,8,2);Set(corrupt,52+92,2);REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));
    if(!alpha_enabled){corrupt=data;Set(corrupt,8,2);Set(corrupt,52+92,1);REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));}
    corrupt=data;Set(corrupt,52+96,0xffff0300);REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));
    corrupt=data;corrupt.insert(corrupt.end(),data.begin()+52,data.end());Set(corrupt,12,2);Set(corrupt,16,static_cast<DWORD>(corrupt.size()-52));
    REQUIRE(Sign(corrupt)&&!assets.Load(corrupt.data(),corrupt.size()));
    REQUIRE(assets.Load(data.data(),data.size())&&assets.Find(vs,ps,native)&&assets.Size()==expected_count&&assets.Fingerprint()==identity);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"exact_shader_pair\":true,\"corrupt_assets_rejected\":true,\"duplicate_pairs_rejected\":true,\"game_taa_enabled\":false}\n",checks);
}

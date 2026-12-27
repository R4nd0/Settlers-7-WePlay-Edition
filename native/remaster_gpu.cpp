// GPU fixture of the remaster pass graph: synthetic geometry with known answers,
// recorded real frames and timings.
//   remaster_gpu check [warp]
// "debug_layer":false in the result means that the Windows feature Graphics
// Tools is missing: then API misuse was NOT checked, only results.
//   remaster_gpu batch|batch-warp|batch-keep|batch-keep-warp <label:look:passes:view,...> <list>
//   remaster_gpu time|time-stages|time-dred <frame.txt> <colour> <depth> <reactive|-> <width> <height> <frames>
#include "remaster_effects.h"
#include "on12_remaster_relief.h"
#include "on12_reconstruction_transport_gpu.h"
#include "remaster_test_shaders.h"
#include <d3d12sdklayers.h>
#include <memory>
#include <fstream>
#include <sstream>
using namespace ReconstructionTransportGpu;namespace R=On12Graphics::Remaster;
namespace {
using Bytes=std::vector<unsigned char>;
std::uint16_t HalfOf(float v){std::uint32_t b;std::memcpy(&b,&v,4);const auto s=(b>>16)&0x8000;const int e=static_cast<int>((b>>23)&255)-112;if(e<=0){return static_cast<std::uint16_t>(s|static_cast<std::uint32_t>(std::lround(std::fabs(v)*16777216.f)));}
    return static_cast<std::uint16_t>(s|((e>=31?31:e)<<10)|(e>=31?0:(b>>13)&1023));}
float FromHalf(std::uint16_t h){const int e=(h>>10)&31,m=h&1023;const float v=e?std::ldexp(1.f+m/1024.f,e-15):std::ldexp(static_cast<float>(m),-24);return h&0x8000?-v:v;}
struct Scene {UINT width=0,height=0;std::array<float,16> camera{};float scale=1e6f,jitter[2]{};R::Sun sun;bool sun_mask=false;std::array<std::array<float,3>,6> ambient=R::Frame{}.ambient;std::vector<float> distance,colour,reactive;};  // colour rgba 0..1
ComPtr<ID3D12InfoQueue> messages;const char* Layer(){return messages?"true":"false";}
unsigned Errors(){if(!messages)return 0;unsigned count=0;for(UINT64 n=0;n<messages->GetNumStoredMessages();++n){SIZE_T size=0;messages->GetMessage(n,nullptr,&size);std::vector<char> data(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());messages->GetMessage(n,m,&size);
    if(m->Severity<=D3D12_MESSAGE_SEVERITY_WARNING){++count;std::fprintf(stderr,"D3D12: %s\n",m->pDescription);}}messages->ClearStoredMessages();return count;}
// Scene inputs in exactly the formats and states of the worker.
struct Inputs {
    std::array<ComPtr<ID3D12Resource>,4> textures;std::array<Transfer,4> uploads;R::Frame frame;Bytes colour;
    Inputs(ID3D12Device* device,Queue& gpu,const Scene& s,bool plain_colour=false){
        const size_t count=static_cast<size_t>(s.width)*s.height;DepthProjection projection;Need(BuildDepth(s.camera,s.scale,s.width,s.height,projection),"scene projection");
        const DXGI_FORMAT formats[]{DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM};const unsigned bytes[]{8,4,4,1};std::array<Bytes,4> data;
        for(unsigned n=0;n<4;++n)data[n].resize(count*bytes[n]);
        for(size_t i=0;i<count;++i){for(unsigned c=0;c<4;++c){const auto h=HalfOf(plain_colour?.5f:s.colour[i*4+c]);std::memcpy(&data[0][i*8+c*2],&h,2);}
            float z;DeviceDepth(s.distance[i]/s.scale,projection.parameters,z);std::memcpy(&data[1][i*4],&z,4);data[3][i]=static_cast<unsigned char>(std::lround((s.reactive.empty()?0:s.reactive[i])*255));}
        colour=data[0];gpu.Begin();
        for(unsigned n=0;n<4;++n){auto d=Texture(0,s.width,s.height);d.Format=formats[n];d.Flags=D3D12_RESOURCE_FLAG_NONE;const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);
            HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&textures[n])),"scene texture");uploads[n].Create(device,d,true,bytes[n]);uploads[n].Upload(data[n]);
            uploads[n].Copy(gpu.list.Get(),textures[n].Get(),true);Barrier(gpu.list.Get(),textures[n].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);frame.inputs[n]=textures[n].Get();}
        gpu.Execute();gpu.Drain();frame.width=s.width;frame.height=s.height;frame.depth=projection.parameters;frame.camera=s.camera;frame.jitter_x=s.jitter[0];frame.jitter_y=s.jitter[1];frame.sun=s.sun;frame.sun_mask=s.sun_mask;frame.ambient=s.ambient;frame.sequence=1;frame.air_seconds=0;}
};
Bytes ReadBack(ID3D12Device* device,Queue& gpu,ID3D12Resource* texture){Transfer t;t.Create(device,texture->GetDesc(),false,8);
    Barrier(gpu.list.Get(),texture,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);t.Copy(gpu.list.Get(),texture,false);Barrier(gpu.list.Get(),texture,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    gpu.Execute();gpu.Drain();return t.Read();}
Bytes Render(ID3D12Device* device,Queue& gpu,R::Graph& graph,R::Frame& frame){ID3D12Resource* out=nullptr;gpu.Begin();HR(graph.Record(gpu.list.Get(),frame,&out),"graph record");HR(graph.Error(),"graph error");++frame.sequence;return ReadBack(device,gpu,out);}
float Channel(const Bytes& image,const R::Frame& f,UINT x,UINT y,unsigned c){std::uint16_t h;std::memcpy(&h,&image[(static_cast<size_t>(y)*f.width+x)*8+c*2],2);return FromHalf(h);}

// Floor z=0 and a wall y=wall_y facing the camera; camera above, looking down +y.
Scene Corner(UINT width,UINT height,float jx=0,float jy=0){
    Scene s;s.width=width;s.height=height;s.jitter[0]=jx;s.jitter[1]=jy;const double angle=.6,eye[3]{0,0,1200},f[3]{0,std::cos(angle),-std::sin(angle)},r[3]{1,0,0},u[3]{0,std::sin(angle),std::cos(angle)};
    const double sy=1.5,sx=sy*height/width,near_z=100,far_z=1e6,A=far_z/(far_z-near_z),B=-near_z*A;double fe=0,re=0,ue=0;for(int c=0;c<3;++c){fe+=f[c]*eye[c];re+=r[c]*eye[c];ue+=u[c]*eye[c];}
    for(int c=0;c<3;++c){s.camera[c*4]=static_cast<float>(sx*r[c]);s.camera[c*4+1]=static_cast<float>(sy*u[c]);s.camera[c*4+2]=static_cast<float>(A*f[c]);s.camera[c*4+3]=static_cast<float>(f[c]);}
    s.camera[12]=static_cast<float>(-sx*re);s.camera[13]=static_cast<float>(-sy*ue);s.camera[14]=static_cast<float>(-A*fe+B);s.camera[15]=static_cast<float>(-fe);
    const double wall=1800,top=700;s.distance.resize(static_cast<size_t>(width)*height);s.colour.assign(s.distance.size()*4,0);
    for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){const double a=(2*(x-static_cast<double>(jx))/width-1)/sx,b=(1-2*(y-static_cast<double>(jy))/height)/sy;double d[3];for(int c=0;c<3;++c)d[c]=f[c]+a*r[c]+b*u[c];
        double t=far_z;if(d[2]<0)t=-eye[2]/d[2];if(d[1]>0){const double w=(wall-eye[1])/d[1],z=eye[2]+w*d[2];if(w<t&&z<=top)t=w;}
        const size_t i=static_cast<size_t>(y)*width+x;s.distance[i]=static_cast<float>(t);for(unsigned c=0;c<4;++c)s.colour[i*4+c]=static_cast<float>((i*(37+c*14))&255)/255;}
    s.sun.valid=true;s.sun.direction={0,.6f,.8f};s.sun.colour={1.168f,1.050f,.883f};return s;
}
// The same camera over a valley along the view: floor z=0, banks 700 high beside it.
Scene Valley(UINT width,UINT height){
    Scene s=Corner(width,height);const auto& m=s.camera;const double sx=m[0],sy=1.5,c=std::cos(.6),q=std::sin(.6);
    for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){const double a=(2.*x/width-1)/sx,b=(1-2.*y/height)/sy,d[3]{a,c+b*q,-q+b*c};double t=1e6;
        for(double v=100;v<9000;v+=5){const double px=d[0]*v,z=1200+d[2]*v;if(z<=(std::fabs(px)>450?700:0)){t=v;break;}}s.distance[static_cast<size_t>(y)*width+x]=static_cast<float>(t);}
    return s;
}
UINT RowOf(const Scene& s,double world_y){const auto& m=s.camera;const double y=world_y*m[5]+m[13],w=world_y*m[7]+m[15];return static_cast<UINT>(std::lround((1-y/w)*s.height/2+s.jitter[1]));}

// Everywhere: the DrainGuard comes after the graph, so the last list ends first.
void Check(ID3D12Device* device,const std::string& adapter){
    Queue gpu(device);R::EffectSettings settings;settings.occlusion_metres=2;settings.occlusion_power=1;settings.contact_metres=1.5f;settings.contact_thickness_metres=.6f;settings.foliage=0;settings.clearance_metres=.2f;
    R::Graph graph;DrainGuard drain{gpu};HR(graph.Initialize(device),"graph");R::SurfaceResources surface;HR(R::AddEffects(graph,&settings,&surface),"effects");
    // A history pass and a chained colour pass, as later subprojects will add.
    const auto counter=graph.Texture({L"test history",DXGI_FORMAT_R32_FLOAT,1,true});
    R::PassDesc accumulate;accumulate.name="test_history";accumulate.stages={{"Accumulate",g_Accumulate,sizeof(g_Accumulate),{counter|R::Previous},{counter}},{"Show",g_Show,sizeof(g_Show),{counter,R::Color},{R::ColorOut}}};HR(graph.Add(accumulate),"history pass");
    R::PassDesc invert;invert.name="test_invert";invert.stages={{"Invert",g_Invert,sizeof(g_Invert),{R::Color},{R::ColorOut}}};HR(graph.Add(invert),"colour pass");
    {auto bad=invert;Need(FAILED(graph.Add(bad)),"duplicate name accepted");bad.name="bad";bad.stages[0].reads={R::ColorOut};Need(FAILED(graph.Add(bad)),"unknown resource accepted");
        bad.stages[0].reads={surface.normal|R::Previous};Need(FAILED(graph.Add(bad)),"history read of a plain texture accepted");bad.stages[0].reads={R::Color};bad.needs={"missing"};Need(FAILED(graph.Add(bad)),"missing dependency accepted");}
    Need(!graph.Enable("surface",true)&&!graph.Enable("missing",true)&&graph.Enable("ambient_occlusion",false),"switch names");
    Scene scene=Corner(480,270,.25f,-.125f);std::fill_n(scene.distance.begin(),scene.width*4u,1e6f);  // a strip of sky
    Inputs in(device,gpu,scene);auto& f=in.frame;
    // Everything off: the same resource, nothing allocated, identical bytes.
    {ID3D12Resource* out=nullptr;gpu.Begin();HR(graph.Record(gpu.list.Get(),f,&out),"empty record");Need(out==in.textures[0].Get()&&graph.Ran().empty()&&!graph.TextureBytes(),"all-off touched the frame");Need(ReadBack(device,gpu,out)==in.colour,"all-off is not bit-identical");}
    graph.Enable("ambient_occlusion",true);
    settings.view=3;auto image=Render(device,gpu,graph,f);
    const UINT floor_row=RowOf(scene,1000),middle=scene.width/2;double normal_error=0;
    for(UINT x=20;x<scene.width-20;x+=11)normal_error=(std::max)(normal_error,std::fabs(Channel(image,f,x,floor_row,2)-1.)+std::fabs(Channel(image,f,x,floor_row,0)-.5)+std::fabs(Channel(image,f,x,floor_row,1)-.5));
    const UINT wall_row=RowOf(scene,1800)-20;const double wall_error=std::fabs(Channel(image,f,middle,wall_row,1)-0.)+std::fabs(Channel(image,f,middle,wall_row,2)-.5);
    Need(normal_error<.02&&wall_error<.02,"rebuilt normals");
    settings.view=1;image=Render(device,gpu,graph,f);const auto row=[&](double world){double sum=0;const UINT y=RowOf(scene,world);for(UINT x=60;x<scene.width-60;++x)sum+=Channel(image,f,x,y,0);return sum/(scene.width-120);};
    const double open=row(900),near_wall=row(1785),mid=row(1720);
    Need(open>.985&&open<=1.001,"an open floor must not darken");Need(near_wall>.4&&near_wall<.72,"a right-angled corner must see about half the sky");Need(mid>near_wall+.05&&mid<open,"occlusion must fall with distance");
    settings.view=7;{Inputs grey(device,gpu,scene,true);image=Render(device,gpu,graph,grey.frame);}Need(row(900)<.02&&row(1785)<.05,"smooth surfaces taken for tree crowns");
    settings.view=0;const auto occluded=Render(device,gpu,graph,f);Need(graph.Ran()==std::vector<std::string>({"surface","crowns","ambient_occlusion","shade"}),"pass selection");
    unsigned changed=0,alpha=0,brighter=0;for(size_t i=0;i<occluded.size();i+=8){changed+=std::memcmp(&occluded[i],&in.colour[i],6)!=0;alpha+=std::memcmp(&occluded[i+6],&in.colour[i+6],2)!=0;
        for(unsigned c=0;c<3;++c){std::uint16_t a,b;std::memcpy(&a,&occluded[i+c*2],2);std::memcpy(&b,&in.colour[i+c*2],2);brighter+=FromHalf(a)>FromHalf(b)+.002f;}}
    Need(changed>1000&&!alpha&&!brighter,"occlusion must darken only and keep alpha");
    // Sun contact: the wall shades its foot, open ground stays, a low step of the ground's own colour does not count.
    {graph.EnableAll(false);graph.Enable("sun_contact",true);settings.view=13;image=Render(device,gpu,graph,f);const double foot=row(1760),field=row(1000);Need(foot<.75&&field>.99,"sun contact in front of the wall");
    // Shadows from afar: none where the game still draws its own, the same foot of the wall once they may come near.
    const auto kept=settings;graph.EnableAll(false);graph.Enable("far_shadows",true);settings.view=15;image=Render(device,gpu,graph,f);Need(row(1760)>.999&&row(1000)>.999,"far shadows stay away from the near ground");
    settings.far_shadow_near_metres=0;settings.far_shadow_full_metres=.01f;image=Render(device,gpu,graph,f);Need(row(1760)<.75&&row(1000)>.99,"far shadow in front of the wall");
    settings.view=0;settings.far_shadow_strength=0;Need(Render(device,gpu,graph,f)==in.colour,"far shadows without strength");settings=kept;graph.EnableAll(false);graph.Enable("sun_contact",true);
        settings.view=0;const auto alone=Render(device,gpu,graph,f);graph.Enable("contact_shadow",true);image=Render(device,gpu,graph,f);float twice=0;for(UINT y=0;y<scene.height;++y)for(UINT x=0;x<scene.width;++x)twice=(std::max)(twice,std::fabs(Channel(image,f,x,y,1)-Channel(alone,f,x,y,1)));Need(twice<.004f,"both contact shadows at once");
        auto night=f;night.sun.valid=false;graph.Enable("contact_shadow",false);ID3D12Resource* out=nullptr;gpu.Begin();HR(graph.Record(gpu.list.Get(),night,&out),"no sun");Need(out==f.inputs[0],"sun contact without a sun");gpu.Execute();gpu.Drain();}
    // Foot of things: dark next to the wall, open ground stays, also without a sun; strength 0 changes nothing.
    {const auto kept=settings;graph.EnableAll(false);graph.Enable("foot_shade",true);settings.view=16;image=Render(device,gpu,graph,f);const double foot=row(1760),field=row(1000);Need(foot<.9&&field>.99,("foot shade "+std::to_string(foot)+" "+std::to_string(field)).c_str());
        settings.view=0;auto night=f;night.sun.valid=false;Need(Render(device,gpu,graph,night)!=in.colour,"foot shade without a sun");settings.foot_strength=0;Need(Render(device,gpu,graph,f)==in.colour,"foot shade without strength");settings=kept;}
    // Indirect light: open ground stays, the corner is shaded and gets the colour of the wall.
    graph.EnableAll(false);graph.Enable("indirect_light",true);settings.view=12;image=Render(device,gpu,graph,f);const double indirect_open=row(900),indirect_wall=row(1785);Need(indirect_open>.985&&indirect_wall<.9&&indirect_wall>.2,"indirect occlusion");
    double wall_light[3]{},open_light=0;{Scene red=scene;for(size_t i=0;i<red.distance.size();++i)for(unsigned c=0;c<3;++c)red.colour[i*4+c]=i/red.width<RowOf(scene,1800)&&c?.1f:.6f;Inputs r(device,gpu,red);settings.view=11;image=Render(device,gpu,graph,r.frame);const auto part=[&](double world,unsigned c){return static_cast<double>(Channel(image,r.frame,middle,RowOf(scene,world),c));};
        for(unsigned c=0;c<3;++c)for(double y=1500;y<=1700;y+=20)wall_light[c]+=part(y,c)/11;open_light=part(500,0);}
    Need(wall_light[0]>.05&&wall_light[0]>wall_light[1]*2&&open_light<.01,("light of a red wall "+std::to_string(wall_light[0])+" "+std::to_string(wall_light[1])+" "+std::to_string(open_light)).c_str());
    settings.view=0;const auto indirect_alone=Render(device,gpu,graph,f);graph.Enable("ambient_occlusion",true);graph.Enable("bounce_light",true);image=Render(device,gpu,graph,f);float twice=0;
    for(UINT y=0;y<scene.height;++y)for(UINT x=0;x<scene.width;++x)twice=(std::max)(twice,std::fabs(Channel(image,f,x,y,1)-Channel(indirect_alone,f,x,y,1)));Need(twice<.004f,"indirect light and the older passes shade twice");
    graph.EnableAll(false);settings.view=0;
    graph.Enable("ambient_occlusion",false);graph.Enable("contact_shadow",true);settings.view=2;image=Render(device,gpu,graph,f);
    const double shadowed=row(1760),lit=row(1000);Need(shadowed<.45&&lit>.99,"contact shadow in front of the wall");
    {auto night=f;night.sun.valid=false;ID3D12Resource* out=nullptr;gpu.Begin();HR(graph.Record(gpu.list.Get(),night,&out),"no sun");Need(out==f.inputs[0]&&graph.Ran().empty(),"contact shadow without a sun");gpu.Execute();gpu.Drain();}
    graph.EnableAll(true);{auto blind=f;blind.camera={};ID3D12Resource* out=nullptr;gpu.Begin();HR(graph.Record(gpu.list.Get(),blind,&out),"no camera");Need(graph.Ran()==std::vector<std::string>({"tone","bloom","local_contrast","grading","finish","test_history","test_invert"}),"camera passes without a camera");gpu.Execute();gpu.Drain();}
    // Air: nothing near, more with distance, no change of the sky; shafts end behind the camera.
    graph.EnableAll(false);graph.Enable("aerial_perspective",true);settings.view=4;settings.haze_start=.3f;image=Render(device,gpu,graph,f);
    const double haze_near=row(500),haze_far=row(1700),haze_sky=Channel(image,f,middle,1,0);Need(haze_near<haze_far&&haze_far>.001&&haze_far<.2&&haze_sky==0,"haze by distance");
    graph.EnableAll(false);graph.Enable("light_shafts",true);settings.view=5;auto away=f;away.sun.direction={0,-1,.2f};const double toward=Channel(Render(device,gpu,graph,f),f,middle,2,0);image=Render(device,gpu,graph,away);const double behind=Channel(image,f,middle,2,0);
    Need(toward>.02&&behind<toward*.1,"shafts towards and away from the sun");
    settings.view=0;away.sun.direction={0,-.825f,.565f};Render(device,gpu,graph,f);Need(!graph.Ran().empty(),"shafts toward the sun left out");Need(Render(device,gpu,graph,away)==in.colour&&graph.Ran().empty(),"shafts away from the sun cost time");
    // Fog lies over and beside water: not in a dry valley, over snow, over a small blue thing or up on the bank.
    graph.EnableAll(false);graph.Enable("valley_fog",true);settings.view=10;settings.fog_cell_metres=.5f;settings.fog_reach_metres=2;settings.fog_height_metres=3;
    enum Ground {Dry,River,Snow,Roof};struct Fog {double middle,beside,bank,most;};
    const auto paint=[](Scene v,Ground kind){for(UINT y=0;y<v.height;++y)for(UINT x=0;x<v.width;++x){const size_t i=static_cast<size_t>(y)*v.width+x;const double px=(2.*x/v.width-1)/v.camera[0]*v.distance[i];
            const bool in=std::fabs(px)<(kind==Roof?12:200);const float sand[]{.62f,.5f,.33f},water[]{.2f,.33f,.42f},snow[]{.6f,.75f,.95f};const float* c=!in||kind==Dry?sand:kind==Snow?snow:water;for(unsigned k=0;k<3;++k)v.colour[i*4+k]=c[k];}return v;};
    const auto measure=[&](const Bytes& picture,const R::Frame& frame,const Scene& v){Fog r{};const UINT y=RowOf(v,1700);for(UINT x=0;x<v.width;++x){const size_t i=static_cast<size_t>(y)*v.width+x;const double px=(2.*x/v.width-1)/v.camera[0]*v.distance[i],share=Channel(picture,frame,x,y,0);
            r.most=(std::max)(r.most,share);if(v.distance[i]<900)r.bank=(std::max)(r.bank,share);else if(std::fabs(px)<100)r.middle=(std::max)(r.middle,share);else if(std::fabs(px)>380&&std::fabs(px)<440)r.beside=(std::max)(r.beside,share);}return r;};
    Fog fog[4];for(const Ground kind:{Dry,River,Snow,Roof}){const Scene v=paint(Valley(480,270),kind);Inputs r(device,gpu,v);r.frame.reset=true;fog[kind]=measure(Render(device,gpu,graph,r.frame),r.frame,v);}
    // What was seen once stays: with half of the picture gone, the rest keeps its fog.
    Fog fog_kept;{const Scene v=paint(Valley(480,270),River);Inputs r(device,gpu,v);r.frame.reset=true;Render(device,gpu,graph,r.frame);Scene half=v;for(UINT y=0;y<270;++y)for(UINT x=290;x<480;++x)half.distance[static_cast<size_t>(y)*480+x]=1e6f;
        Inputs h(device,gpu,half);h.frame.sequence=r.frame.sequence;fog_kept=measure(Render(device,gpu,graph,h.frame),h.frame,half);}
    Need(std::fabs(fog_kept.middle-fog[River].middle)<.02,"fog depends on the picture");
    Need(fog[River].middle>.05&&fog[River].middle<=settings.fog_limit*1.25+.001&&fog[River].beside<fog[River].middle*.6&&fog[River].bank<.005&&fog[Dry].most<=0&&fog[Snow].most<=0&&fog[Roof].most<=0,"fog over water only");
    settings=R::EffectSettings{};{settings.fog_strength=0;Need(Render(device,gpu,graph,f)==in.colour,"fog without strength");settings.fog_strength=1;}
    // Clouds: at most a quarter of the sun, only in sunlight, none by night, all moving with the time.
    {graph.EnableAll(false);graph.Enable("cloud_shadows",true);Scene plain=scene;for(size_t i=0;i<plain.colour.size();++i)plain.colour[i]=i%4==3?((i/4)%plain.width<plain.width/2?0.f:1.f):.5f;plain.sun_mask=true;Inputs r(device,gpu,plain);
        settings.cloud_metres=4;settings.cloud_wind=1;float shade=0,least=1,most=0;std::array<Bytes,3> at;for(unsigned n=0;n<3;++n){r.frame.air_seconds=n*3.;at[n]=Render(device,gpu,graph,r.frame);}r.frame.air_seconds=0;const bool steady=Render(device,gpu,graph,r.frame)==at[0];
        for(UINT y=4;y<plain.height;++y)for(UINT x=0;x<plain.width;++x){const float v=Channel(at[0],r.frame,x,y,1);if(x<plain.width/2-2)shade=(std::max)(shade,std::fabs(v-.5f));else if(x>plain.width/2+2){least=(std::min)(least,v);most=(std::max)(most,v);}}
        Need(shade<.001f&&least>.5f*.85f&&least<.5f*.93f&&most>.499f&&most<.501f,"clouds in sunlight only");Need(steady&&at[1]!=at[0]&&at[2]!=at[1],"clouds follow the time");
        const auto clear=[&]{const auto seen=Render(device,gpu,graph,r.frame);for(UINT y=0;y<plain.height;++y)for(UINT x=0;x<plain.width;++x){for(UINT k=0;k<3;++k)if(Channel(seen,r.frame,x,y,k)!=Channel(r.colour,r.frame,x,y,k))return false;}return graph.Ran().empty();};  // left out: Drift() is 0 then, so nobody reads alpha
        // What was taken can be put back from alpha alone (on12_fsr_still.hlsl).
        const auto taken=R::CloudTaken(r.frame);float wrong=0;for(UINT y=0;y<plain.height;++y)for(UINT x=0;x<plain.width;++x)for(UINT k=0;k<3;++k)wrong=(std::max)(wrong,std::fabs(Channel(at[0],r.frame,x,y,k)-.5f*(1-Channel(at[0],r.frame,x,y,3)*taken[k])));Need(wrong<.0006f,"clouds are a plain factor");
        r.frame.sun.colour={.07f,.25f,.51f};Need(clear(),"clouds by night");r.frame.sun.colour={.60f,.73f,1.02f};r.frame.ambient[4]={.489f,.628f,.862f};Need(clear(),"clouds on the map of fogs");settings=R::EffectSettings{};}
    // White water in shade has neither the depth nor the shade of the ground behind it: marked by the mask, or by being brighter than the shade allows.
    {Scene fall=scene;for(size_t i=0;i<fall.colour.size();++i)fall.colour[i]=i%4==3?0.f:(i/4)%fall.width<fall.width/3?.45f:.88f;fall.sun_mask=true;fall.reactive.assign(fall.distance.size(),0);
        for(size_t i=0;i<fall.reactive.size();++i)if(i%fall.width>=2*fall.width/3){fall.reactive[i]=.502f;for(unsigned c=0;c<3;++c)fall.colour[i*4+c]=.45f;}Inputs r(device,gpu,fall);
        graph.EnableAll(false);for(const char* name:{"indirect_light","sun_contact","sun_and_shade"})graph.Enable(name,true);image=Render(device,gpu,graph,r.frame);float ground=0,water=0;
        for(UINT y=RowOf(fall,1795);y<fall.height;++y)for(UINT x=4;x<fall.width;++x)for(unsigned c=0;c<3;++c){const size_t i=static_cast<size_t>(y)*fall.width+x;const float d=std::fabs(Channel(image,r.frame,x,y,c)-fall.colour[i*4+c]);if(x<fall.width/3-4)ground=(std::max)(ground,d);else if(x>fall.width/3+4&&std::abs(static_cast<int>(x)-static_cast<int>(2*fall.width/3))>4)water=(std::max)(water,d);}
        Need(ground>.05f&&water<.004f,"light of the ground on white water");
        // Smoke and fog say themselves how much they hide, whatever the mask says: none, half and all, over the same shade.
        fall.reactive.assign(fall.distance.size(),0);const unsigned cover[3]{0,32,63};for(size_t i=0;i<fall.colour.size();++i)fall.colour[i]=i%4==3?2.f*cover[(i/4)%fall.width*3/fall.width]:.45f;
        Inputs smoke(device,gpu,fall);image=Render(device,gpu,graph,smoke.frame);double change[3]{};
        for(UINT y=RowOf(fall,1795);y<fall.height;++y)for(UINT x=4;x<fall.width-4;++x){const UINT part=x*3/fall.width;if((x+4)*3/fall.width==part&&(x-4)*3/fall.width==part)for(unsigned c=0;c<3;++c)change[part]+=std::fabs(Channel(image,smoke.frame,x,y,c)-.45f);}
        std::printf("behind smoke: %.1f open, %.1f half, %.1f full\n",change[0],change[1],change[2]);Need(change[0]>0&&change[1]>.1*change[0]&&change[1]<.45*change[0]&&change[2]<.02*change[0],"light on what smoke hides");}
    // The form of leaves stays calm while the samples meet others of them, and nothing of another place is kept.
    {const auto leaves=[&](unsigned seed){Scene s=scene;for(size_t i=0;i<s.distance.size();++i)if(s.distance[i]<1e5f){unsigned h=(static_cast<unsigned>(i)+seed*7919u)*2654435761u;h^=h>>15;h*=2246822519u;h^=h>>13;s.distance[i]-=600*static_cast<float>(h&255)/255;}return s;};
        std::vector<std::unique_ptr<Inputs>> frames;for(unsigned n=0;n<6;++n)frames.push_back(std::make_unique<Inputs>(device,gpu,leaves(n)));graph.EnableAll(false);graph.Enable("sun_and_shade",true);settings=R::EffectSettings{};settings.view=9;
        std::uint64_t at=f.sequence;const auto run=[&](unsigned n,bool fresh,const std::array<float,16>* camera=nullptr){auto r=frames[n]->frame;r.sequence=at++;r.reset=fresh;if(camera)r.camera=*camera;return Render(device,gpu,graph,r);};
        const auto change=[&](const Bytes& p,const Bytes& q){double sum=0;for(UINT y=RowOf(scene,1700);y<scene.height;y+=3)for(UINT x=8;x<scene.width-8;x+=3)for(unsigned k=0;k<3;++k)sum+=std::fabs(Channel(p,f,x,y,k)-Channel(q,f,x,y,k));return sum;};
        Bytes alone[6],kept_form[6];for(unsigned n=0;n<6;++n)alone[n]=run(n,true);for(unsigned n=0;n<6;++n)kept_form[n]=run(n,n==0);Need(kept_form[0]==alone[0],"form after a reset");
        Need(change(kept_form[4],kept_form[5])<.4*change(alone[4],alone[5]),"form of leaves flickers");
        auto moved=f.camera;moved[12]-=moved[0]*50000;const auto cut=run(5,true,&moved);run(4,true);Need(change(run(5,false,&moved),cut)==0,"form kept over a camera cut");settings=R::EffectSettings{};}
    // Finishing keeps grey levels ordered and finite, black black and white white.
    settings=R::Preset(R::Look::Strong);graph.EnableAll(false);graph.Enable("grading",true);settings.dither=0;{Scene ramp=scene;for(size_t i=0;i<ramp.colour.size();++i)ramp.colour[i]=i%4==3?1:static_cast<float>((i/4)%ramp.width)/(ramp.width-1);
        Inputs r(device,gpu,ramp);image=Render(device,gpu,graph,r.frame);float last=-1;for(UINT x=0;x<ramp.width;++x){const float v=Channel(image,r.frame,x,9,1);Need(std::isfinite(v)&&v>=last-.001f,"grading order");last=v;}Need(Channel(image,r.frame,0,9,1)<.005f&&last>.97f,"grading ends");}
    for(const auto look:{R::Look::Subtle,R::Look::Default,R::Look::Strong}){settings=R::Preset(look);graph.EnableAll(true);graph.Enable("test_history",false);graph.Enable("test_invert",false);image=Render(device,gpu,graph,f);for(UINT y=0;y<scene.height;y+=3)for(UINT x=0;x<scene.width;x+=3)for(unsigned c=0;c<3;++c){const float v=Channel(image,f,x,y,c);Need(std::isfinite(v)&&v>=0&&v<=1,"finite image");}}
    // History: valid only when written in the frame before, cleared by reset.
    graph.EnableAll(false);graph.Enable("test_history",true);f.reset=true;double seen[5];seen[0]=Channel(Render(device,gpu,graph,f),f,3,3,0);f.reset=false;for(int n=1;n<3;++n)seen[n]=Channel(Render(device,gpu,graph,f),f,3,3,0);
    graph.EnableAll(false);Render(device,gpu,graph,f);graph.Enable("test_history",true);seen[3]=Channel(Render(device,gpu,graph,f),f,3,3,0);f.reset=true;seen[4]=Channel(Render(device,gpu,graph,f),f,3,3,0);f.reset=false;
    Need(seen[0]==1&&seen[1]==2&&seen[2]==3&&seen[3]==1&&seen[4]==1,"history lifetime");
    // Two chained colour passes, then a resize with everything on.
    graph.EnableAll(false);graph.Enable("test_invert",true);const auto once=Render(device,gpu,graph,f);Need(std::fabs(Channel(once,f,5,5,1)+Channel(in.colour,f,5,5,1)-1)<.002,"colour chain");
    graph.EnableAll(true);settings.view=0;const auto before=Render(device,gpu,graph,f);const auto bytes=graph.TextureBytes();
    {const Scene odd=Corner(333,187);Inputs other(device,gpu,odd);other.frame.sequence=f.sequence;Render(device,gpu,graph,other.frame);Need(graph.TextureBytes()&&graph.TextureBytes()<bytes,"resize keeps old textures");}
    f.sequence=2;f.reset=true;graph.Enable("test_history",false);const auto a=Render(device,gpu,graph,f);f.sequence=2;const auto b=Render(device,gpu,graph,f);f.reset=false;Need(a==b&&before.size()==a.size(),"same frame, same image");
    graph.EnableAll(false);Need(Render(device,gpu,graph,f)==in.colour,"all-off after use is not bit-identical");
    // Two lists in flight share nothing.
    {Queue second(device);R::Graph two;DrainGuard keep{second},first{gpu};HR(two.Initialize(device,2),"two slots");HR(R::AddEffects(two,&settings),"two slot effects");two.EnableAll(true);two.Profile(gpu.queue.Get());Queue* queues[]{&gpu,&second};auto size=f;
        for(int n=0;n<6;++n){auto& q=*queues[n&1];q.Begin();if(n){HR(q.queue->Wait(queues[(n+1)&1]->local.Get(),queues[(n+1)&1]->serial),"order");}ID3D12Resource* out=nullptr;HR(two.Record(q.list.Get(),size,&out),"overlapped record");HR(two.Error(),"overlapped error");Need(out!=size.inputs[0],"overlapped output");q.Execute();}
        gpu.Drain();second.Drain();gpu.Begin();ID3D12Resource* out=nullptr;HR(two.Record(gpu.list.Get(),size,&out),"timing record");gpu.Execute();gpu.Drain();const auto& t=two.Timings();Need(t.size()==22&&t[0].name=="total"&&t[0].milliseconds>0&&t[3].name=="ambient_occlusion"&&t[3].milliseconds<=t[0].milliseconds,"timestamps");}
    const unsigned errors=Errors();
    std::printf("{\"format\":\"s7-remaster-gpu-check-v1\",\"adapter\":\"%s\",\"debug_layer\":%s,\"checks\":%u,\"debug_messages\":%u,\"open_floor\":%.4f,\"corner\":%.4f,\"corner_80cm\":%.4f,\"contact_wall\":%.4f,\"contact_open\":%.4f,\"fog_water\":%.4f,\"fog_beside\":%.4f,\"fog_dry\":%.4f,\"normal_error\":%.4f,\"texture_bytes_480x270\":%llu}\n",
        adapter.c_str(),Layer(),checks,errors,open,near_wall,mid,shadowed,lit,fog[River].middle,fog[River].beside,fog[Dry].most,normal_error,static_cast<unsigned long long>(bytes));
    Need(!errors,"debug layer messages");
}
Bytes Capture(const char* path,UINT& w,UINT& h,DWORD& format){std::ifstream file(path,std::ios::binary);Need(!!file,"capture file");std::array<DWORD,8> header{};file.read(reinterpret_cast<char*>(header.data()),32);Need(!!file&&header[0]==32&&header[1]==1&&header[2]&&header[3]&&header[2]<=16384&&header[3]<=16384,"capture header");w=header[2];h=header[3];format=header[7];
    Bytes data(static_cast<size_t>(w)*h*4);file.read(reinterpret_cast<char*>(data.data()),static_cast<std::streamsize>(data.size()));Need(!!file,"capture size");return data;}
// Point-samples a recorded frame to another render size for timings only.
Scene Load(char** a,UINT width,UINT height){
    Scene s;std::ifstream text(a[0]);text>>s.scale>>s.jitter[0]>>s.jitter[1];for(float& v:s.camera)text>>v;int sun=0;text>>sun;s.sun.valid=sun!=0;if(sun)for(float& v:s.sun.direction)text>>v;Need(!!text,"frame description");int mask=0;if(text>>mask)s.sun_mask=mask!=0;s.sun.colour={1.168f,1.050f,.883f};
    if(float first=0;text>>first){s.sun.colour[0]=first;text>>s.sun.colour[1]>>s.sun.colour[2];for(auto& side:s.ambient)for(float& v:side)text>>v;Need(!!text,"light of the map");}
    UINT w,h,dw,dh,rw=0,rh=0;DWORD cf,df,rf;const auto colour=Capture(a[1],w,h,cf),depth=Capture(a[2],dw,dh,df);Bytes reactive;if(std::strcmp(a[3],"-"))reactive=Capture(a[3],rw,rh,rf);
    Need((cf==21||cf==22)&&df==114&&dw==w&&dh==h&&(reactive.empty()||(rw==w&&rh==h)),"capture planes");s.width=width?width:w;s.height=height?height:h;const size_t count=static_cast<size_t>(s.width)*s.height;s.distance.resize(count);s.colour.resize(count*4);s.reactive.resize(count);
    for(UINT y=0;y<s.height;++y)for(UINT x=0;x<s.width;++x){const size_t i=static_cast<size_t>(y)*s.width+x,j=static_cast<size_t>(y)*h/s.height*w+static_cast<size_t>(x)*w/s.width;
        float d;std::memcpy(&d,&depth[j*4],4);s.distance[i]=d*s.scale;for(unsigned c=0;c<3;++c)s.colour[i*4+c]=colour[j*4+2-c]/255.f;s.colour[i*4+3]=colour[j*4+3]/255.f;
        if(!reactive.empty()){float r;std::memcpy(&r,&reactive[j*4],4);s.reactive[i]=r>=0&&r<=1?r:1.f;}}
    return s;
}
// Configurations "label:look:passes:view", comma separated; a look may change
// settings for a comparison, "default;haze_strength=.3"; passes "all" or
// names joined by "+". Each list line: frame, colour, depth, reactive, output
// prefix, sequence number. Output is RGB8 as the display would round it.
// With `keep` every configuration has a graph of its own that sees all frames in a row,
// so what a pass remembers counts; otherwise every image stands alone.
void Batch(ID3D12Device* device,char** a,bool keep){
    struct Config {std::string label;R::EffectSettings settings;std::vector<std::string> passes;};std::vector<Config> configs;
    const auto split=[](const std::string& text,char by){std::vector<std::string> parts;std::stringstream in(text);for(std::string part;std::getline(in,part,by);)parts.push_back(part);return parts;};
    for(const auto& text:split(a[0],',')){const auto p=split(text,':');Need(p.size()==4,"configuration");const auto looks=split(p[1],';');const auto& look=looks[0];Need(look=="subtle"||look=="default"||look=="strong","look");
        configs.push_back({p[0],R::Preset(look=="subtle"?R::Look::Subtle:look=="strong"?R::Look::Strong:R::Look::Default),split(p[2],'+')});configs.back().settings.view=static_cast<std::uint32_t>(std::stoul(p[3]));
        for(size_t n=1;n<looks.size();++n){auto& s=configs.back().settings;const auto one=split(looks[n],'=');Need(one.size()==2,"setting");
            const std::pair<const char*,float*> known[]{{"haze_strength",&s.haze_strength},{"haze_reach_metres",&s.haze_reach_metres},{"shaft_strength",&s.shaft_strength},{"local_contrast",&s.local_contrast},
                {"grade_contrast",&s.grade_contrast},{"occlusion_strength",&s.occlusion_strength},{"shade_strength",&s.shade_strength},{"relief_lit",&s.relief_lit},{"crown_light",&s.crown_light},{"fog_strength",&s.fog_strength},{"fog_limit",&s.fog_limit},{"fog_cell_metres",&s.fog_cell_metres},{"fog_reach_metres",&s.fog_reach_metres},{"fog_height_metres",&s.fog_height_metres},
                {"bloom_strength",&s.bloom_strength},{"bloom_threshold",&s.bloom_threshold},{"dither",&s.dither},{"cloud_strength",&s.cloud_strength},{"cloud_metres",&s.cloud_metres},{"cloud_cover",&s.cloud_cover},{"cloud_soft",&s.cloud_soft},{"cloud_wind",&s.cloud_wind},{"foot_metres",&s.foot_metres},{"foot_least_metres",&s.foot_least_metres},{"foot_most_metres",&s.foot_most_metres},{"foot_strength",&s.foot_strength},{"sun_contact_small",&s.sun_contact_small},{"sun_contact_large",&s.sun_contact_large},{"sun_contact_colour",&s.sun_contact_colour},{"sun_contact_shaded",&s.sun_contact_shaded},{"sun_contact_disc",&s.sun_contact_disc},{"indirect_metres",&s.indirect_metres},{"indirect_occlusion_metres",&s.indirect_occlusion_metres},{"indirect_thickness_metres",&s.indirect_thickness_metres},{"indirect_strength",&s.indirect_strength},{"indirect_occlusion",&s.indirect_occlusion},{"indirect_power",&s.indirect_power},{"indirect_lit",&s.indirect_lit},{"indirect_saturation",&s.indirect_saturation}};
            const auto it=std::find_if(std::begin(known),std::end(known),[&](const auto& k){return one[0]==k.first;});Need(it!=std::end(known),"setting name");*it->second=std::stof(one[1]);}}
    Queue gpu(device);R::EffectSettings settings;R::Graph graph;DrainGuard drain{gpu};HR(graph.Initialize(device),"graph");HR(R::AddEffects(graph,&settings),"effects");
    std::vector<std::unique_ptr<R::Graph>> own;if(keep)for(auto& c:configs){own.push_back(std::make_unique<R::Graph>());HR(own.back()->Initialize(device),"graph");HR(R::AddEffects(*own.back(),&c.settings),"effects");}
    std::ifstream list(a[1]);unsigned frames=0;for(std::string line;std::getline(list,line);++frames){auto part=split(line,'\t');Need(part.size()==6,"list line");char* files[4]{part[0].data(),part[1].data(),part[2].data(),part[3].data()};
        const Scene scene=Load(files,0,0);Inputs in(device,gpu,scene);graph.EnableAll(false);Need(Render(device,gpu,graph,in.frame)==in.colour,"all-off real frame is not bit-identical");
        for(size_t at=0;at<configs.size();++at){const auto& c=configs[at];settings=c.settings;auto& use=keep?*own[at]:graph;use.EnableAll(c.passes[0]=="all");if(c.passes[0]!="all")for(const auto& name:c.passes)Need(use.Enable(name,true),"pass name");in.frame.sequence=std::stoull(part[5]);in.frame.air_seconds=in.frame.sequence/60.;
            const auto image=Render(device,gpu,use,in.frame);Bytes rgb(8+static_cast<size_t>(scene.width)*scene.height*3);const DWORD size[]{scene.width,scene.height};std::memcpy(rgb.data(),size,8);
            for(size_t i=0;i<image.size()/8;++i)for(unsigned k=0;k<3;++k){std::uint16_t h;std::memcpy(&h,&image[i*8+k*2],2);rgb[8+i*3+k]=static_cast<unsigned char>(std::lround((std::min)((std::max)(FromHalf(h),0.f),1.f)*255));}
            std::ofstream out(part[4]+"-"+c.label+".rgb8",std::ios::binary);out.write(reinterpret_cast<const char*>(rgb.data()),static_cast<std::streamsize>(rgb.size()));Need(!!out,"image output");}}
    Need(frames>0,"empty list");const unsigned errors=Errors();std::printf("{\"format\":\"s7-remaster-batch-v1\",\"frames\":%u,\"all_off_identical\":true,\"debug_layer\":%s,\"debug_messages\":%u}\n",frames,Layer(),errors);Need(!errors,"debug layer messages");
}
void Time(ID3D12Device* device,char** a,const char* mode){
    const UINT width=static_cast<UINT>(std::atoi(a[4])),height=static_cast<UINT>(std::atoi(a[5])),frames=static_cast<UINT>(std::atoi(a[6]));Need(width&&height&&frames>=50&&frames<=20000,"timing arguments");
    const Scene scene=Load(a,width,height);Queue gpu(device);Inputs in(device,gpu,scene);R::EffectSettings settings;R::Graph graph;DrainGuard drain{gpu};HR(graph.Initialize(device),"graph");HR(R::AddEffects(graph,&settings),"effects");graph.Profile(gpu.queue.Get(),std::strstr(mode,"stages")!=nullptr);
    std::printf("{\"format\":\"s7-remaster-time-v1\",\"width\":%u,\"height\":%u,\"frames\":%u,\"cases\":{",width,height,frames);
    // Each switch alone, then the two levels of the launcher (REMASTER_PASSES in tools/installer/on12_pipeline.py).
    std::vector<std::pair<std::string,std::uint32_t>> cases;for(std::uint32_t n=0;n<R::Switches;++n)cases.push_back({R::SwitchNames[n],1u<<n});cases.push_back({"subtle",511});cases.push_back({"full",32248});
    for(unsigned step=1;step<=R::Relief::Steps;++step)cases.push_back({"full-relief-"+std::to_string(step),R::Relief::Mask(32248,step)});for(unsigned step=1;step<=2;++step)cases.push_back({"subtle-relief-"+std::to_string(step),R::Relief::Mask(511,step)});
    for(size_t n=0;n<cases.size();++n){settings=R::Preset(cases[n].first.rfind("subtle",0)==0?R::Look::Subtle:R::Look::Default);for(std::uint32_t b=0;b<R::Switches;++b)graph.Enable(R::SwitchNames[b],((cases[n].second>>b)&1)!=0);std::vector<std::pair<std::string,std::vector<double>>> rows;
        for(UINT k=0;k<frames+31;++k){ID3D12Resource* out=nullptr;gpu.Begin();HR(graph.Record(gpu.list.Get(),in.frame,&out),"timed record");gpu.Execute();++in.frame.sequence;
            if(k>30)for(size_t t=0;t<graph.Timings().size();++t){if(rows.size()<=t)rows.push_back({graph.Timings()[t].name,{}});rows[t].second.push_back(graph.Timings()[t].milliseconds);}}
        std::printf("%s\"%s\":{",n?",":"",cases[n].first.c_str());for(size_t t=0;t<rows.size();++t){auto& v=rows[t].second;std::sort(v.begin(),v.end());std::printf("%s\"%s\":{\"median\":%.4f,\"p95\":%.4f}",t?",":"",rows[t].first.c_str(),v[v.size()/2],v[v.size()*95/100]);}std::printf("}");}
    std::printf("},\"texture_bytes\":%llu}\n",static_cast<unsigned long long>(graph.TextureBytes()));
}
// Reason and last GPU operations of a lost device; works without the debug layer.
void Removed(ID3D12Device* device){
    if(!device)return;const HRESULT reason=device->GetDeviceRemovedReason();if(SUCCEEDED(reason))return;
    std::fprintf(stderr,"device removed reason 0x%08lx\n",static_cast<unsigned long>(reason));ComPtr<ID3D12DeviceRemovedExtendedData> data;if(FAILED(device->QueryInterface(IID_PPV_ARGS(&data))))return;
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT crumbs{};if(SUCCEEDED(data->GetAutoBreadcrumbsOutput(&crumbs)))for(auto* n=crumbs.pHeadAutoBreadcrumbNode;n;n=n->pNext){
        const UINT done=n->pLastBreadcrumbValue?*n->pLastBreadcrumbValue:0;if(done==n->BreadcrumbCount)continue;std::fprintf(stderr,"list stopped after %u of %u:",done,n->BreadcrumbCount);
        for(UINT k=0;k<n->BreadcrumbCount;++k)std::fprintf(stderr,"%s%d",k==done?" >":" ",static_cast<int>(n->pCommandHistory[k]));std::fprintf(stderr,"\n");}
    D3D12_DRED_PAGE_FAULT_OUTPUT fault{};if(SUCCEEDED(data->GetPageFaultAllocationOutput(&fault))){std::fprintf(stderr,"page fault address 0x%llx\n",static_cast<unsigned long long>(fault.PageFaultVA));
        for(auto* n=fault.pHeadExistingAllocationNode;n;n=n->pNext)std::fprintf(stderr,"existing %ls type %d\n",n->ObjectNameW?n->ObjectNameW:L"?",static_cast<int>(n->AllocationType));
        for(auto* n=fault.pHeadRecentFreedAllocationNode;n;n=n->pNext)std::fprintf(stderr,"freed %ls type %d\n",n->ObjectNameW?n->ObjectNameW:L"?",static_cast<int>(n->AllocationType));}
}
}
int main(int count,char** a){
    ComPtr<ID3D12Device> device;
    try{
        const std::string mode=count>1?a[1]:"";const bool timing=mode.rfind("time",0)==0,warp=mode=="batch-warp"||mode=="batch-keep-warp"||(mode=="check"&&count==3&&!std::strcmp(a[2],"warp"));Need((mode=="check"&&(count==2||warp))||(mode.rfind("batch",0)==0&&count==4)||(timing&&count==9),"arguments");
        ComPtr<ID3D12Debug> debug;if(!timing&&SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))){debug->EnableDebugLayer();ComPtr<ID3D12Debug1> deep;if(SUCCEEDED(debug.As(&deep)))deep->SetEnableGPUBasedValidation(TRUE);}
        // A layer older than the Windows D3D12 makes every device creation fail. It is
        // then switched off again; the result says "debug_layer":false and why.
        if(debug){ComPtr<ID3D12Device> probe;const HRESULT usable=D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&probe));ComPtr<ID3D12Debug4> off;
            if(FAILED(usable)&&SUCCEEDED(debug.As(&off))){std::fprintf(stderr,"debug layer unusable, device creation 0x%08lx: running without it\n",static_cast<unsigned long>(usable));off->DisableDebugLayer();debug.Reset();}}
        ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred;if(mode!="time"&&mode!="time-stages"&&SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dred)))){dred->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);dred->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);}
        ComPtr<IDXGIFactory4> factory;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI factory");
        if(warp){ComPtr<IDXGIAdapter> software;HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&software)),"WARP adapter");HR(D3D12CreateDevice(software.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"WARP device");}else device=Device();
        ComPtr<IDXGIAdapter1> used;DXGI_ADAPTER_DESC1 desc{};HR(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&used)),"adapter");HR(used->GetDesc1(&desc),"adapter name");std::string adapter;for(const wchar_t* c=desc.Description;*c;++c)adapter+=static_cast<char>(*c<128?*c:'?');
        if(debug)HR(device.As(&messages),"info queue");
        if(mode=="check")Check(device.Get(),adapter);else if(timing)Time(device.Get(),a+2,a[1]);else Batch(device.Get(),a+2,mode.rfind("batch-keep",0)==0);
        HR(device->GetDeviceRemovedReason(),"device removed");return 0;
    }catch(const std::exception& e){Errors();std::fprintf(stderr,"remaster fixture: %s\n",e.what());Removed(device.Get());return 1;}
}

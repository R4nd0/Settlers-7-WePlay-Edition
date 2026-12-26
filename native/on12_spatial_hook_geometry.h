// Part of on12_spatial_hook.cpp: denser rock meshes (docs/REMASTER-MATERIALS.md, "Rock geometry").
// Owns: the meshes, their switch and the thread pool work that makes them.
#pragma once
#include "on12_spatial_hook_geometry_mesh.h"
#include "on12_spatial_hook_materials.h"
#include <memory>

namespace {
// Rocks and cliffs (on12-geometry.private.command: 0 off, 1 fewer triangles, 2 all). The first draws of a
// mesh stay original. A pool thread makes the denser one; between two frames it takes the place of the
// original for every pass that draws the same buffers: depth, shadow map and colour stay one shape.
// The game's buffers are only read, collision and placement never see the new ones.
struct GeometryWork {  // what the pool thread touches; it holds its own reference
    std::vector<char> vertices,indices;float edge=0;unsigned split=0;size_t room=0;  // in: the game's bytes, wanted edge, split so far, bytes left
    RemasterGeometry::Mesh result;long long ticks=0;std::atomic_int state{0};  // out: 1 done, 2 no rock mesh or a pebble, 3 dense enough already, 4 no room, -1 failed
};
struct GeometryMesh {
    ComPtr<IDirect3DVertexBuffer9> source_vertices,vertices;ComPtr<IDirect3DIndexBuffer9> source_indices,indices;  // the references keep the addresses unique
    std::shared_ptr<GeometryWork> work;RemasterMaterial::Key content{};
    int level=9,wanted=9;  // nearest distance step seen, and the one last asked for
    unsigned split=0,copies=0,copy_vertices=0,original_vertices=0,original_indices=0;bool refused=false;size_t bytes=0;std::uint64_t used=0,again=0;  // again: frame of the next try after there was no room
};
using GeometryKey=std::pair<const void*,const void*>;
struct GeometryAddress{size_t operator()(const GeometryKey& p)const noexcept{return std::hash<const void*>()(p.first)*31^std::hash<const void*>()(p.second);}};
auto& geometry_meshes=*new std::unordered_map<GeometryKey,GeometryMesh,GeometryAddress>;
struct GeometryProgram{ComPtr<IDirect3DVertexShader9> shader;int role=0;};  // 0 no rock, 1 to 4 colour by distance, 5 depth or shadow
auto& geometry_programs=*new std::unordered_map<const void*,GeometryProgram>;
bool geometry_active=false;DWORD geometry_sequence=0,geometry_mode=0;std::uint64_t geometry_frame=0;auto geometry_generation=shader_generation;int geometry_role=-1;  // -1: not known yet
size_t geometry_bytes=0;std::uint64_t geometry_draws=0,geometry_built=0,geometry_failed=0,geometry_dropped=0,geometry_full=0;long long geometry_ticks=0,geometry_longest=0;unsigned geometry_waiting=0;
struct GeometryReach{float edge[3];size_t most;};  // wanted edge in cm for the three nearer distance steps of the game, bytes
constexpr GeometryReach geometry_reach[]{{},{{110,170,300},24u<<20},{{70,110,200},48u<<20}};
constexpr float geometry_smallest=60;       // pebbles: nothing to gain
constexpr std::uint64_t geometry_idle=1800; // frames without a draw before a mesh goes
// The first frames of a world: reads and uploads until this time is used, and meshes in work at the same time.
RemasterGeometry::Opening geometry_opening;std::uint64_t geometry_composites=0;unsigned geometry_start_frames=0;constexpr double geometry_opening_ms=8;constexpr unsigned geometry_opening_work=16;
constexpr std::uint64_t geometry_unseen=120,geometry_retry=300;  // the same when memory is full, and frames until a refused mesh is tried again

// The vertex programs of the Cliff library, the same in all three vendor variants (SHA-256 of the words without comments).
int GeometryRole(IDirect3DVertexShader9* shader){
    static constexpr struct{std::uint64_t start;int role;} known[]{
        {0xbf18a48a3ba9b5ad,1},{0xe0dcb451f532caeb,1},{0x26ded9e97e2e3b79,5},{0x65cadc2476d25490,2},
        {0x7d22fc4b551117b1,3},{0x9ff04a77718e42ce,5},{0x352cffe472e8822e,4},{0x92da5c8c0ed95c38,2},
        {0x6b36edec8d487341,3},{0x77d6020df36b2821,4},{0xca455ecafe221741,1},{0x0e72da5187e2f4f0,2},
        {0x01cb3769204c0998,3},{0xacfbadb943da52fe,4},{0x5e898f97208bc1bb,1},{0xced74fbc81c4f0f5,2},
        {0x9024b879b10fb9bb,3},{0x2adca39ce3a1f3a6,4},{0xb2c2790a926ea0f0,5},{0x1307731a13eacaac,5}};
    RemasterMaterial::Key key{};if(!RemasterMaterial::Identity(shader,key))return 0;
    std::uint64_t start=0;for(int n=0;n<8;++n)start=start<<8|key[n];
    for(const auto& k:known)if(k.start==start)return k.role;
    return 0;
}
void GeometryClear()noexcept{geometry_meshes.clear();geometry_programs.clear();geometry_bytes=0;geometry_waiting=0;geometry_role=-1;}
void CALLBACK GeometryRun(PTP_CALLBACK_INSTANCE,void* argument)noexcept{
    const std::unique_ptr<std::shared_ptr<GeometryWork>> held(static_cast<std::shared_ptr<GeometryWork>*>(argument));auto& w=**held;
    LARGE_INTEGER a{},b{};QueryPerformanceCounter(&a);int state=-1;
    try{
        RemasterGeometry::Source source;
        if(!RemasterGeometry::Read(reinterpret_cast<const RemasterGeometry::Vertex*>(w.vertices.data()),w.vertices.size()/sizeof(RemasterGeometry::Vertex),reinterpret_cast<const std::uint16_t*>(w.indices.data()),w.indices.size()/2,source)||source.edge<geometry_smallest)state=2;
        else{const unsigned split=(std::max)(2u,RemasterGeometry::Split(source.edge,w.edge));
            if(split<=w.split)state=3;else if(RemasterGeometry::Estimate(source,split)>w.room)state=4;else if(RemasterGeometry::Refine(source,split,{},w.result))state=1;}
    }catch(...){}
    QueryPerformanceCounter(&b);w.ticks=b.QuadPart-a.QuadPart;w.state.store(state,std::memory_order_release);
}
template<class Buffer> bool GeometryBytes(Buffer* buffer,UINT size,std::vector<char>& out){
    out.resize(size);void* data=nullptr;if(FAILED(buffer->Lock(0,0,&data,D3DLOCK_READONLY))||!data)return false;
    std::memcpy(out.data(),data,size);return SUCCEEDED(buffer->Unlock());}
bool GeometryContent(GeometryMesh& m,std::vector<char>& vertices,std::vector<char>& indices,RemasterMaterial::Key& key){
    D3DVERTEXBUFFER_DESC v{};D3DINDEXBUFFER_DESC i{};
    // Only buffers the game fills once: managed, not dynamic. Reading them copies system memory and waits for nothing.
    if(FAILED(m.source_vertices->GetDesc(&v))||FAILED(m.source_indices->GetDesc(&i))||v.Pool!=D3DPOOL_MANAGED||i.Pool!=D3DPOOL_MANAGED||((v.Usage|i.Usage)&D3DUSAGE_DYNAMIC)||i.Format!=D3DFMT_INDEX16||v.Size>1u<<20||i.Size>1u<<20
        ||!GeometryBytes(m.source_vertices.Get(),v.Size,vertices)||!GeometryBytes(m.source_indices.Get(),i.Size,indices))return false;
    RemasterMaterial::Key parts[2]{};
    return RemasterMaterial::Hash(vertices.data(),vertices.size(),parts[0])&&RemasterMaterial::Hash(indices.data(),indices.size(),parts[1])&&RemasterMaterial::Hash(parts,sizeof parts,key);}
void GeometryOriginal(GeometryMesh& m)noexcept{geometry_bytes-=m.bytes;m.bytes=0;m.split=0;m.vertices.Reset();m.indices.Reset();}
// The finished mesh goes to video memory. False: nothing changed.
bool GeometryUpload(IDirect3DDevice9* device,GeometryMesh& m,const RemasterGeometry::Mesh& r){
    const bool wide=r.vertices.size()>65535;const UINT vb=static_cast<UINT>(r.vertices.size()*sizeof(RemasterGeometry::Vertex)),ib=static_cast<UINT>(r.indices.size()*(wide?4:2));void* data=nullptr;
    ComPtr<IDirect3DVertexBuffer9> v;ComPtr<IDirect3DIndexBuffer9> i;
    if(FAILED(device->CreateVertexBuffer(vb,D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&v,nullptr))||FAILED(device->CreateIndexBuffer(ib,D3DUSAGE_WRITEONLY,wide?D3DFMT_INDEX32:D3DFMT_INDEX16,D3DPOOL_DEFAULT,&i,nullptr))
        ||FAILED(v->Lock(0,0,&data,0))||!data)return false;
    std::memcpy(data,r.vertices.data(),vb);data=nullptr;if(FAILED(v->Unlock())||FAILED(i->Lock(0,0,&data,0))||!data)return false;
    if(wide)std::memcpy(data,r.indices.data(),ib);else{auto* to=static_cast<std::uint16_t*>(data);for(size_t n=0;n<r.indices.size();++n)to[n]=static_cast<std::uint16_t>(r.indices[n]);}
    if(FAILED(i->Unlock()))return false;
    GeometryOriginal(m);m.vertices=v;m.indices=i;m.bytes=size_t(vb)+ib;geometry_bytes+=m.bytes;
    m.split=r.split;m.copies=r.copies;m.copy_vertices=r.copy_vertices;m.original_vertices=r.source_vertices;m.original_indices=r.source_indices;return true;
}
// Between two frames: at most one mesh read or checked and one uploaded; in the first frames of a world as many as fit into the time.
void GeometryFrame(IDirect3DDevice9* device){
    ++geometry_frame;const auto& reach=geometry_reach[geometry_mode];bool read=false,sent=false,full=false;geometry_waiting=0;
    const bool opening=geometry_opening.Next(composite_draw_calls!=geometry_composites);geometry_composites=composite_draw_calls;
    LARGE_INTEGER start{},frequency{};if(opening){QueryPerformanceCounter(&start);QueryPerformanceFrequency(&frequency);}
    const auto more=[&]{if(!opening)return false;LARGE_INTEGER now{};QueryPerformanceCounter(&now);return static_cast<double>(now.QuadPart-start.QuadPart)*1000<geometry_opening_ms*static_cast<double>(frequency.QuadPart);};
    unsigned working=0;if(opening)for(const auto& m:geometry_meshes)working+=m.second.work!=nullptr;
    const std::uint64_t turn=geometry_meshes.empty()?0:geometry_frame/16%geometry_meshes.size();std::uint64_t at=0;
    for(auto next=geometry_meshes.begin();next!=geometry_meshes.end();){
        const auto here=next++;auto& m=here->second;const bool check=!(geometry_frame%16)&&at++==turn;
        if(geometry_frame-m.used>geometry_idle){GeometryOriginal(m);geometry_meshes.erase(here);++geometry_dropped;continue;}  // work still running keeps itself alive
        if(m.refused)continue;
        if(m.work){
            const int state=m.work->state.load(std::memory_order_acquire);if(!state||(sent&&!more())){++geometry_waiting;continue;}
            sent=true;geometry_longest=(std::max)(geometry_longest,m.work->ticks);
            const bool room=state!=4&&(state!=1||geometry_bytes-m.bytes+m.work->result.Bytes()<=reach.most);
            // Full: what is out of sight makes room, and this one keeps its shape until the next try.
            if(!room){full=true;++geometry_full;m.wanted=9;m.again=geometry_frame+geometry_retry;}
            else if(state==1&&GeometryUpload(device,m,m.work->result))++geometry_built;
            else if(state!=3){m.refused=true;GeometryOriginal(m);geometry_failed+=state!=2;}
            m.work.reset();if(working)--working;continue;}
        const bool nearer=m.level<3&&m.level<m.wanted&&geometry_frame>=m.again;if(!nearer&&!(check&&m.split))continue;
        if(read&&!(working<geometry_opening_work&&more())){geometry_waiting+=nearer;continue;}
        read=true;auto work=std::make_shared<GeometryWork>();RemasterMaterial::Key content{};
        if(!GeometryContent(m,work->vertices,work->indices,content)){m.refused=true;GeometryOriginal(m);++geometry_failed;continue;}
        if(!nearer){if(content!=m.content){GeometryOriginal(m);geometry_meshes.erase(here);++geometry_dropped;}continue;}  // the game filled them anew
        m.content=content;m.wanted=m.level;work->edge=reach.edge[m.level];work->split=m.split;work->room=reach.most-(std::min)(reach.most,geometry_bytes-m.bytes);
        auto held=std::make_unique<std::shared_ptr<GeometryWork>>(work);
        if(!TrySubmitThreadpoolCallback(GeometryRun,held.get(),nullptr)){++geometry_failed;continue;}
        held.release();m.work=std::move(work);++working;++geometry_waiting;
    }
    if(opening&&geometry_waiting)geometry_start_frames=geometry_opening.age+1;
    if(full)for(auto next=geometry_meshes.begin();next!=geometry_meshes.end();){const auto here=next++;auto& m=here->second;
        if(m.split&&!m.work&&geometry_frame-m.used>geometry_unseen){GeometryOriginal(m);geometry_meshes.erase(here);++geometry_dropped;}}
}
// Around one indexed draw of any pass: the numbers to draw with and, for a rock, its denser mesh bound.
struct GeometryDraw {
    UINT vertices,first,count;
    GeometryDraw(IDirect3DDevice9* d,D3DPRIMITIVETYPE type,INT base,UINT minimum,UINT v,UINT f,UINT c)noexcept:vertices(v),first(f),count(c){if(geometry_active&&type==D3DPT_TRIANGLELIST)Begin(d,base,minimum);}
    ~GeometryDraw(){if(replaced){Guard guard;Scope scope;auto* raw=context->NativeDevice();raw->SetStreamSource(0,old_vertices,0,sizeof(RemasterGeometry::Vertex));raw->SetIndices(old_indices);}}
    GeometryDraw(const GeometryDraw&)=delete;GeometryDraw& operator=(const GeometryDraw&)=delete;
private:
    bool replaced=false;IDirect3DVertexBuffer9* old_vertices=nullptr;IDirect3DIndexBuffer9* old_indices=nullptr;  // held by the mesh
    void Begin(IDirect3DDevice9* d,INT base,UINT minimum)noexcept{
        // Nearly every draw leaves here: its vertex program is known and draws no rock.
        const bool same=draw_cache_enabled&&geometry_generation==shader_generation;if(same&&!geometry_role)return;
        if(!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
        try{Guard guard;Scope scope;
            if(!same||geometry_role<0){
                Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!CachedShaders(d,vs,ps))return;
                geometry_role=0;geometry_generation=shader_generation;if(!vs)return;
                auto& p=geometry_programs[vs.Get()];if(!p.shader){p.shader=vs.Get();p.role=GeometryRole(vs.Get());}
                geometry_role=p.role;if(!geometry_role)return;}
            auto* raw=context->NativeDevice();ComPtr<IDirect3DVertexBuffer9> v;ComPtr<IDirect3DIndexBuffer9> i;UINT stride=0,offset=0;
            if(FAILED(raw->GetStreamSource(0,&v,&offset,&stride))||FAILED(raw->GetIndices(&i))||!v||!i||offset||stride!=sizeof(RemasterGeometry::Vertex))return;
            const GeometryKey key{v.Get(),i.Get()};auto found=geometry_meshes.find(key);
            if(found==geometry_meshes.end()){if(geometry_role==5||geometry_meshes.size()>=1024)return;found=geometry_meshes.try_emplace(key).first;found->second.source_vertices=v;found->second.source_indices=i;}
            auto& m=found->second;m.used=geometry_frame;
            if(geometry_role<5&&m.level>=geometry_role){
                // With S7_ROCK_SHADING every level draws with the nearest program and names itself in c33.w; 0 without it.
                int level=geometry_role-1;float blend[4]{};
                if(!level&&SUCCEEDED(raw->GetPixelShaderConstantF(33,blend,1))&&blend[3]>0&&blend[3]<4)level=static_cast<int>(blend[3]);
                m.level=(std::min)(m.level,level);}
            RemasterGeometry::Range range;if(!m.split||!RemasterGeometry::Map(m.copies,m.split,m.copy_vertices,m.original_vertices,m.original_indices,base,vertices,minimum,first,count,range))return;
            if(FAILED(raw->SetStreamSource(0,m.vertices.Get(),0,stride)))return;
            if(FAILED(raw->SetIndices(m.indices.Get()))){raw->SetStreamSource(0,v.Get(),0,stride);return;}
            replaced=true;old_vertices=v.Get();old_indices=i.Get();vertices=range.vertices;first=range.first;count=range.triangles;++geometry_draws;
        }catch(...){geometry_active=false;}
    }
};
struct GeometryFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-geometry.private.command",packet)||packet.enabled>2||packet.sequence<=geometry_sequence)return;
        geometry_sequence=packet.sequence;if(packet.enabled!=geometry_mode)GeometryClear();
        geometry_mode=packet.enabled;geometry_active=geometry_mode!=0;
    }
    // Each Present and each applied state block; meshes change only at the first, between two frames.
    static void Rebind()noexcept{
        static std::uint64_t seen=0;geometry_role=-1;if(!geometry_active||seen==presents||!context)return;seen=presents;
        LARGE_INTEGER a{},b{};QueryPerformanceCounter(&a);try{GeometryFrame(context->NativeDevice());}catch(...){geometry_active=false;}QueryPerformanceCounter(&b);geometry_ticks+=b.QuadPart-a.QuadPart;}
    static void Release(IDirect3DDevice9*)noexcept{GeometryClear();}
    static void Stop(IDirect3DDevice9*)noexcept{geometry_active=false;GeometryClear();}
    static void Report(std::ostringstream& text){
        LARGE_INTEGER f{};QueryPerformanceFrequency(&f);unsigned ready=0;for(const auto& m:geometry_meshes)ready+=m.second.split!=0;
        text<<",\"geometry_sequence\":"<<geometry_sequence<<",\"geometry_mode\":"<<geometry_mode<<",\"geometry_active\":"<<geometry_active<<",\"geometry_draws\":"<<geometry_draws<<",\"geometry_meshes\":"<<geometry_meshes.size()<<",\"geometry_ready\":"<<ready<<",\"geometry_waiting\":"<<geometry_waiting
            <<",\"geometry_start_frames\":"<<geometry_start_frames<<",\"geometry_built\":"<<geometry_built<<",\"geometry_dropped\":"<<geometry_dropped<<",\"geometry_full\":"<<geometry_full<<",\"geometry_failed\":"<<geometry_failed<<",\"geometry_kb\":"<<geometry_bytes/1024<<",\"geometry_ticks\":"<<geometry_ticks<<",\"geometry_longest_us\":"<<(f.QuadPart?geometry_longest*1000000/f.QuadPart:0);
    }
};
}

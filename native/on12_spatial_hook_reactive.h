// Part of on12_spatial_hook.cpp: reactive mask.
// Owns: the mask target, source roles and selection, particle snapshots, colour
// motion and static blend switches, attribution and the input probe.
#pragma once

namespace {
On12Graphics::ReactiveProbe* reactive_probe=nullptr;
On12Graphics::ReactiveSources reactive_sources;On12Graphics::ReactiveSelection reactive_selection;
bool colour_motion_enabled=true;DWORD colour_motion_sequence=0;std::uint64_t colour_motion_submitted=0;HRESULT colour_motion_hr=S_FALSE;
// Static-blend sources (terrain layers, ground/building decals) blend onto
// static geometry whose motion is already written by the opaque base pass.
// They do not write the reactive mask; otherwise later opaque occluders (trees,
// fences) stay marked reactive because nothing clears the mask.
bool static_blend_enabled=true;DWORD static_blend_sequence=0;std::uint64_t static_blend_skipped=0;
// 0 = binary reactive coverage; GradedReactive|water = alpha/additive-graded
// particles and a water value of water/255 (on12-reactive-grade.private.command).
DWORD reactive_grade=0,reactive_grade_sequence=0,reactive_selection_last_reason=0,reactive_selection_last_anchors=0,reactive_selection_last_mismatch=0,reactive_selection_last_selected=0,reactive_selection_last_missed=0;
// Diagnostic: omit one pixel shader (executable key) from the reactive mask
// (on12-reactive-exclude.private.command) to attribute mask regions.
std::array<unsigned char,32> reactive_excluded_pixel{};bool reactive_exclude_active=false;DWORD reactive_exclude_sequence=0;std::uint64_t reactive_excluded_draws=0;
struct ReactiveAttribution{std::uint64_t draws=0;bool blend=false;DWORD src=0,dst=0,op=0,alpha_test=0,role=0;};
struct ReactiveShaderKeys{ComPtr<IDirect3DVertexShader9> vs;ComPtr<IDirect3DPixelShader9> ps;std::string vk,pk;std::array<unsigned char,32> vertex{},pixel{};DWORD role=0;ReactiveAttribution* row=nullptr;};
struct ReactivePairHash{size_t operator()(const std::pair<void*,void*>& p)const noexcept{const auto a=reinterpret_cast<std::uintptr_t>(p.first),b=reinterpret_cast<std::uintptr_t>(p.second);return (a>>4)*31^(b>>4);}};
std::unordered_map<std::pair<void*,void*>,ReactiveShaderKeys,ReactivePairHash> reactive_key_cache;std::uint64_t reactive_key_inserts=0,reactive_key_clears=0;
// The entry of the last draw: it holds until the game binds another shader (shader_generation).
ReactiveShaderKeys* reactive_key_last=nullptr;std::uint64_t reactive_key_generation=0;
void ClearReactiveKeys()noexcept{reactive_key_last=nullptr;reactive_key_cache.clear();}
// The depth camera the selection has accepted last, and in which frame.
On12Graphics::ReactiveSelection::Camera reactive_depth_camera{};std::uint64_t reactive_depth_frame=0;
// Diagnostic attribution: which executable shader pairs write the reactive
// mask, with their blend/alpha-test state. Read-only; no rendering change.
std::unordered_map<std::string,ReactiveAttribution> reactive_attribution;
IDirect3DTexture9* reactive_texture=nullptr;IDirect3DSurface9* reactive_surface=nullptr;IDirect3DSurface9* reactive_colour=nullptr;
ComPtr<IDirect3DTexture9> particle_before_texture,particle_after_texture;ComPtr<IDirect3DSurface9> particle_before_surface,particle_after_surface;
volatile long long particle_diff_ticks=0;
ComPtr<IDirect3DPixelShader9> particle_diff_shader;std::uint64_t particle_snapshot_frame=0,particle_diff_frames=0,particle_diff_draws=0,particle_snapshot_discards=0;HRESULT particle_diff_hr=S_FALSE;
bool reactive_enabled=false,reactive_initialized=false;
std::uint64_t reactive_submitted=0,reactive_pixels=0,reactive_bad_pixels=0,reactive_ready_frame=0;
HRESULT reactive_hr=S_FALSE;

bool NativeFrameBalanced(){
    if(!automatic_continuous_desired)return automatic_stats.applied==automatic_stats.restored&&automatic_stats.applied==automatic_submitted+reactive_submitted&&!automatic_stats.rejected&&!automatic_stats.failures&&!automatic_delivery.dropped;
    const auto submitted=automatic_submitted+reactive_submitted;
    return submitted>=frame_submitted_start&&automatic_stats.applied>=frame_applied_start&&automatic_stats.restored>=frame_restored_start
        &&automatic_stats.applied-frame_applied_start==submitted-frame_submitted_start&&automatic_stats.restored-frame_restored_start==submitted-frame_submitted_start
        &&automatic_stats.rejected==frame_rejected_start&&automatic_stats.failures==frame_failures_start&&automatic_delivery.dropped==frame_dropped_start;
}

void ColourMotionCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-colour-motion.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=colour_motion_sequence)return;
    colour_motion_sequence=command.sequence;colour_motion_enabled=command.enabled!=0;
}
void StaticBlendCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-static-blend.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=static_blend_sequence)return;
    static_blend_sequence=command.sequence;static_blend_enabled=command.enabled!=0;
}
void ReactiveGradeCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,grade=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-reactive-grade.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1
        ||!On12NativeMotion::ValidGrade(command.grade)||command.sequence<=reactive_grade_sequence)return;
    reactive_grade_sequence=command.sequence;reactive_grade=command.grade;
}
void ReactiveExcludeCommand()noexcept {
    struct Command{DWORD size=48,version=1,sequence=0,enabled=0;std::array<unsigned char,32> pixel{};};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-reactive-exclude.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=reactive_exclude_sequence)return;
    reactive_exclude_sequence=command.sequence;reactive_exclude_active=command.enabled!=0;reactive_excluded_pixel=command.pixel;
}
// Particle difference mask (camera_motion_mode bit 4 = 16): instead of one
// coverage re-render per particle draw, copy the main colour target at the
// first particle draw and again at the composite boundary, then write
// saturate(max|after-before| * gain) * particle_scale into the reactive mask
// (MAX blend) with one full-screen pass on the raw On12 device.
// "First particle draw" is the first unclassified blended draw after the last
// opaque one: blended ground decals outside the role table (Entity decals with
// bump or parallax mapping) come before all objects, and a snapshot kept from
// there marked everything drawn later as particles (45-61 % of some views).
HRESULT ParticleTargets(){
    if(particle_before_surface&&particle_after_surface&&particle_diff_shader)return S_OK;auto* raw=context->NativeDevice();
    auto hr=raw->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&particle_before_texture,nullptr);
    if(SUCCEEDED(hr))hr=particle_before_texture->GetSurfaceLevel(0,&particle_before_surface);
    if(SUCCEEDED(hr))hr=raw->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&particle_after_texture,nullptr);
    if(SUCCEEDED(hr))hr=particle_after_texture->GetSurfaceLevel(0,&particle_after_surface);
    if(SUCCEEDED(hr)){static const char source[]="sampler2D Before:register(s0);sampler2D After:register(s1);float4 P:register(c0);"
            "float4 main(float2 uv:TEXCOORD0):COLOR0{float3 d=abs(tex2D(After,uv).rgb-tex2D(Before,uv).rgb);return saturate(max(d.r,max(d.g,d.b))*P.x)*P.y;}";
        ComPtr<ID3DBlob> code,messages;hr=D3DCompile(source,sizeof(source)-1,"on12-particle-diff",nullptr,nullptr,"main","ps_3_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&messages);
        if(SUCCEEDED(hr))hr=raw->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&particle_diff_shader);}
    if(FAILED(hr)){particle_before_surface.Reset();particle_after_surface.Reset();particle_before_texture.Reset();particle_after_texture.Reset();particle_diff_shader.Reset();}
    return hr;
}
// One full-screen quad on the raw device. Saves exactly the state it changes (a D3DSBT_ALL state
// block copies the whole device state every frame). maximum: MAX blend, else it overwrites `channels`.
HRESULT ScreenPass(IDirect3DSurface9* target,IDirect3DPixelShader9* shader,IDirect3DBaseTexture9* first,IDirect3DBaseTexture9* second,const float (&parameters)[4],DWORD channels,bool maximum){
    auto* raw=context->NativeDevice();
    ComPtr<IDirect3DVertexShader9> saved_vs;ComPtr<IDirect3DPixelShader9> saved_ps;ComPtr<IDirect3DVertexDeclaration9> saved_declaration;DWORD saved_fvf=0;
    std::array<ComPtr<IDirect3DBaseTexture9>,2> saved_textures;std::array<std::array<DWORD,7>,2> saved_samplers{};float saved_constant[4]{};
    static constexpr D3DSAMPLERSTATETYPE sampler_states[7]{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,D3DSAMP_MIPFILTER,D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV,D3DSAMP_SRGBTEXTURE,D3DSAMP_ADDRESSW};
    ComPtr<IDirect3DVertexBuffer9> saved_stream;UINT saved_offset=0,saved_stride=0,saved_frequency=1;raw->GetStreamSource(0,&saved_stream,&saved_offset,&saved_stride);raw->GetStreamSourceFreq(0,&saved_frequency);
    raw->GetVertexShader(&saved_vs);raw->GetPixelShader(&saved_ps);raw->GetVertexDeclaration(&saved_declaration);raw->GetFVF(&saved_fvf);raw->GetPixelShaderConstantF(0,saved_constant,1);
    for(DWORD n=0;n<2;++n){raw->GetTexture(n,&saved_textures[n]);for(size_t k=0;k<7;++k)raw->GetSamplerState(n,sampler_states[k],&saved_samplers[n][k]);}
    std::array<ComPtr<IDirect3DSurface9>,4> targets;for(DWORD n=0;n<4;++n)raw->GetRenderTarget(n,&targets[n]);ComPtr<IDirect3DSurface9> depth;raw->GetDepthStencilSurface(&depth);D3DVIEWPORT9 viewport{};raw->GetViewport(&viewport);RECT scissor{};raw->GetScissorRect(&scissor);
    raw->SetRenderTarget(0,target);for(DWORD n=1;n<4;++n)raw->SetRenderTarget(n,nullptr);raw->SetDepthStencilSurface(nullptr);
    D3DVIEWPORT9 full{0,0,render_width,render_height,0,1};raw->SetViewport(&full);
    raw->SetVertexShader(nullptr);raw->SetPixelShader(shader);raw->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);if(saved_frequency!=1)raw->SetStreamSourceFreq(0,1);
    raw->SetTexture(0,first);raw->SetTexture(1,second);
    for(DWORD n=0;n<2;++n){raw->SetSamplerState(n,D3DSAMP_MINFILTER,D3DTEXF_POINT);raw->SetSamplerState(n,D3DSAMP_MAGFILTER,D3DTEXF_POINT);raw->SetSamplerState(n,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
        raw->SetSamplerState(n,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);raw->SetSamplerState(n,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);raw->SetSamplerState(n,D3DSAMP_SRGBTEXTURE,FALSE);}
    raw->SetPixelShaderConstantF(0,parameters,1);
    const std::pair<D3DRENDERSTATETYPE,DWORD> states[]{{D3DRS_ZENABLE,FALSE},{D3DRS_ZWRITEENABLE,FALSE},{D3DRS_ALPHATESTENABLE,FALSE},{D3DRS_CULLMODE,D3DCULL_NONE},{D3DRS_STENCILENABLE,FALSE},
        {D3DRS_SCISSORTESTENABLE,FALSE},{D3DRS_COLORWRITEENABLE,channels},{D3DRS_ALPHABLENDENABLE,maximum},{D3DRS_BLENDOP,maximum?D3DBLENDOP_MAX:D3DBLENDOP_ADD},{D3DRS_SRCBLEND,D3DBLEND_ONE},{D3DRS_DESTBLEND,maximum?D3DBLEND_ONE:D3DBLEND_ZERO},
        {D3DRS_SEPARATEALPHABLENDENABLE,FALSE},{D3DRS_SRGBWRITEENABLE,FALSE},{D3DRS_FOGENABLE,FALSE},{D3DRS_CLIPPLANEENABLE,0}};
    std::array<DWORD,std::size(states)> saved_states{};for(size_t n=0;n<std::size(states);++n)raw->GetRenderState(states[n].first,&saved_states[n]);
    for(const auto& state:states)raw->SetRenderState(state.first,state.second);
    struct Vertex{float x,y,z,w,u,v;};const float w=static_cast<float>(render_width),h=static_cast<float>(render_height);
    const Vertex quad[4]{{-.5f,-.5f,0,1,0,0},{w-.5f,-.5f,0,1,1,0},{-.5f,h-.5f,0,1,0,1},{w-.5f,h-.5f,0,1,1,1}};
    const auto hr=raw->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
    for(size_t n=0;n<std::size(states);++n)raw->SetRenderState(states[n].first,saved_states[n]);
    for(DWORD n=0;n<2;++n){raw->SetTexture(n,saved_textures[n].Get());for(size_t k=0;k<7;++k)raw->SetSamplerState(n,sampler_states[k],saved_samplers[n][k]);}
    raw->SetPixelShaderConstantF(0,saved_constant,1);raw->SetVertexShader(saved_vs.Get());raw->SetPixelShader(saved_ps.Get());
    if(saved_declaration)raw->SetVertexDeclaration(saved_declaration.Get());else raw->SetFVF(saved_fvf);
    raw->SetStreamSource(0,saved_stream.Get(),saved_offset,saved_stride);if(saved_frequency!=1)raw->SetStreamSourceFreq(0,saved_frequency);   // DrawPrimitiveUP resets stream 0
    for(DWORD n=0;n<4;++n)raw->SetRenderTarget(n,targets[n].Get());raw->SetDepthStencilSurface(depth.Get());raw->SetViewport(&viewport);raw->SetScissorRect(&scissor);   // a new target resets both
    return hr;
}
void ParticleDiff()noexcept{
    if(particle_snapshot_frame!=presents+1||!reactive_colour||!reactive_surface)return;On12Graphics::On12Ticks particle_timer(particle_diff_ticks);
    try{particle_diff_hr=context->NativeDevice()->StretchRect(reactive_colour,nullptr,particle_after_surface.Get(),nullptr,D3DTEXF_NONE);if(FAILED(particle_diff_hr))return;
        const float parameters[4]{4.0f,On12NativeMotion::GradeParticleScale(reactive_grade),0,0};
        particle_diff_hr=ScreenPass(reactive_surface,particle_diff_shader.Get(),particle_before_texture.Get(),particle_after_texture.Get(),parameters,0xf,true);
        if(SUCCEEDED(particle_diff_hr))++particle_diff_frames;
    }catch(...){particle_diff_hr=E_OUTOFMEMORY;}
}
void ReactiveAttributionReport()noexcept{
    if(reactive_attribution.empty())return;
    try{std::ostringstream text;text<<"{\"format\":\"s7-on12-reactive-attribution-v1\",\"presents\":"<<presents<<",\"pairs\":[";bool comma=false;
        for(const auto& [key,stat]:reactive_attribution){if(comma)text<<',';comma=true;
            text<<"{\"key\":\""<<key<<"\",\"draws\":"<<stat.draws<<",\"blend\":"<<(stat.blend?"true":"false")<<",\"src\":"<<stat.src<<",\"dst\":"<<stat.dst
                <<",\"op\":"<<stat.op<<",\"alpha_test\":"<<stat.alpha_test<<",\"role\":"<<stat.role<<"}";}
        text<<"]}\n";const auto bytes=text.str();const auto path=directory+L"\\on12-reactive-attribution.private.json",temporary=path+L".tmp";
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return;
        DWORD written=0;const bool ok=WriteFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size();CloseHandle(file);
        if(ok)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);}catch(...){}
}
void ReactiveProbeEnd()noexcept {
    if(!reactive_probe||!reactive_probe->End())return;
    try{std::ostringstream report;reactive_probe->Json(report);const auto data=report.str();if(data.size()>On12Graphics::ReactiveProbe::MaxReportBytes)return;
        const auto path=directory+L"\\on12-reactive-inputs-"+std::to_wstring(reactive_probe->Sequence())+L".private.json",temporary=path+L".tmp";
        if(!Parents(temporary.c_str()))return;HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};DWORD bytes=0;
        const bool valid=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
            &&WriteFile(file,data.data(),static_cast<DWORD>(data.size()),&bytes,nullptr)&&bytes==data.size();CloseHandle(file);
        if(valid)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
    }catch(...){reactive_probe->Stop();}
}
void ReactiveProbeObserve(IDirect3DDevice9* d)noexcept {
    if(!reactive_probe||!reactive_probe->Active()||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
    Guard guard;Scope scope;reactive_probe->Observe(d,context->NativeDevice(),boundary->Geometry(),boundary->ProjectionRegister());
}
void ReactiveBeforeDraw(IDirect3DDevice9* d)noexcept {
    if(!reactive_enabled||!AutomaticActive()||!automatic_motion||!reactive_probe||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
    std::optional<Guard> guard;if(!draw_guarded)guard.emplace();Scope scope;
    try {
        IDirect3DSurface9* current_target=nullptr;D3DSURFACE_DESC desc{};D3DVIEWPORT9 viewport{};
        if(!CachedTarget(current_target,desc)||!CachedViewport(viewport)){reactive_selection.Invalidate();return;}
        if((desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8)||desc.Width!=render_width||desc.Height!=render_height
            ||desc.MultiSampleType!=D3DMULTISAMPLE_NONE||viewport.X||viewport.Y||viewport.Width!=render_width||viewport.Height!=render_height)return;
        // Per shader pair: executable keys, decoded key bytes and source role,
        // cached by the (referenced) shader objects instead of recomputed per draw.
        Bound<IDirect3DVertexShader9> current_vs;Bound<IDirect3DPixelShader9> current_ps;
        if(!CachedShaders(d,current_vs,current_ps)||!current_vs||!current_ps){reactive_selection.Invalidate();return;}
        const Bound<IDirect3DSurface9> target{current_target};
        if(!draw_cache_enabled||!reactive_key_last||reactive_key_generation!=shader_generation){
        const auto cache_key=std::make_pair(static_cast<void*>(current_vs.Get()),static_cast<void*>(current_ps.Get()));
        auto cached=reactive_key_cache.find(cache_key);
        if(cached==reactive_key_cache.end()){
            ReactiveShaderKeys entry;if(!reactive_probe->Keys(d,entry.vk,entry.pk)){reactive_selection.Invalidate();return;}
            const auto key=[](const std::string& text){std::array<unsigned char,32> out{};const auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
                for(size_t n=0;n<32;++n)out[n]=static_cast<unsigned char>(digit(text[n*2])*16+digit(text[n*2+1]));return out;};
            entry.vs=current_vs.Get();entry.ps=current_ps.Get();entry.vertex=key(entry.vk);entry.pixel=key(entry.pk);entry.role=reactive_sources.Find(entry.vertex,entry.pixel);
            if(reactive_key_cache.size()>=4096){ClearReactiveKeys();++reactive_key_clears;}
            cached=reactive_key_cache.emplace(cache_key,std::move(entry)).first;++reactive_key_inserts;}
        reactive_key_last=&cached->second;reactive_key_generation=shader_generation;}
        auto& keys=*reactive_key_last;const auto& vertex=keys.vertex;const auto& pixel=keys.pixel;
        DWORD blend=0;if(FAILED(d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend))){reactive_selection.Invalidate();return;}
        On12Graphics::ReactiveSelection::Draw draw;draw.resource=reinterpret_cast<std::uintptr_t>(target.Get());draw.role=keys.role;
        draw.full=true;draw.geometry=boundary->Geometry();draw.blend=blend!=0;
        // Only these two roles look at the camera, here and in ReactiveSelection::Observe.
        const bool camera_role=draw.role==On12Graphics::ReactiveSources::MainColourAnchor||draw.role==On12Graphics::ReactiveSources::ColourMotion;
        if(camera_role&&draw.geometry&&boundary->ProjectionRegister()==12&&projection_jitter){draw.camera_known=SUCCEEDED(projection_jitter->GetConstants(12,draw.camera.data(),4));}
        const bool candidate=reactive_selection.Observe(draw);
        // The first terrain base draw of the main view carries the game's light.
        // A few more draws may retry it; after that the frame goes without.
        if(draw.role==On12Graphics::ReactiveSources::MainColourAnchor&&scene_light_frame!=presents+1&&draw.camera_known&&context->ReconstructionReady()&&reactive_selection.MainCamera(draw.camera)){
            if(scene_light_attempt!=presents+1){scene_light_attempt=presents+1;scene_light_tries=0;}
            if(scene_light_tries<4){++scene_light_tries;On12Graphics::SceneLight::Block block{};
                if(SUCCEEDED(d->GetPixelShaderConstantF(0,block[0].data(),static_cast<UINT>(block.size())))){scene_light_result=On12Graphics::SceneLight::Read(block,draw.camera,scene_light);
                    if(scene_light_result==On12Graphics::SceneLight::Accepted){scene_light_frame=presents+1;++scene_light_frames;}else ++scene_light_rejects;}}}
        if(reactive_selection.TakeReset()&&reactive_surface&&FAILED(context->NativeDevice()->ColorFill(reactive_surface,nullptr,0))){reactive_selection.Invalidate();return;}
        if(reactive_selection.Engaged()&&!reactive_initialized&&reactive_selection.Target()==reinterpret_cast<std::uintptr_t>(target.Get())){
            reactive_hr=automatic_motion->InitializeReactive(reactive_surface,target.Get());
            if(FAILED(reactive_hr)){reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;return;}
            reactive_colour=target.Get();reactive_initialized=true;
        }
        if(reactive_selection.Engaged()&&reactive_initialized&&reactive_colour!=target.Get()&&reactive_selection.Target()==reinterpret_cast<std::uintptr_t>(target.Get())){
            if(!automatic_continuous){reactive_selection.Invalidate();return;}
            reactive_hr=automatic_motion->BindReactiveColour(target.Get());if(FAILED(reactive_hr)){reactive_selection.Invalidate();automatic_continuous=false;return;}reactive_colour=target.Get();temporal_previous_frame=0;}
        // An opaque scene draw makes an earlier particle snapshot worthless (see ParticleTargets).
        if(!draw.blend&&particle_snapshot_frame==presents+1&&reactive_colour==target.Get()){particle_snapshot_frame=0;++particle_snapshot_discards;}
        if(!candidate||!reactive_initialized)return;
        if((reactive_exclude_active&&pixel==reactive_excluded_pixel)||(camera_motion_mode&8)){++reactive_excluded_draws;return;}
        if(draw.role==On12Graphics::ReactiveSources::ColourMotion&&colour_motion_enabled&&!(camera_motion_mode&128)&&automatic_motion->SupportsColour()&&draw.geometry&&draw.camera_known&&reactive_selection.MainCamera(draw.camera)){
            On12Graphics::ShaderPose pose;
            if(!projection_jitter||FAILED(projection_jitter->GetConstants(0,pose.floats.data(),256))||FAILED(d->GetVertexShaderConstantI(0,pose.integers.data(),16))||FAILED(d->GetVertexShaderConstantB(0,pose.booleans.data(),16))){colour_motion_hr=E_FAIL;reactive_selection.Invalidate();automatic_continuous=false;return;}
            const auto jitter=projection_jitter->Enabled()?projection_jitter->Jitter():std::array<float,2>{0,0};
            colour_motion_hr=automatic_motion->ColourDraw(presents+1,automatic_epoch,pose,jitter[0],jitter[1],vertex,pixel);
            if(SUCCEEDED(colour_motion_hr)){++automatic_submitted;++colour_motion_submitted;automatic_queued=true;}
            else{reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;}
            return;
        }
        if(presents%60==0){   // One attribution row per shader pair and blend state (sampled frames).
            DWORD src=0,dst=0,op=0,test=0;d->GetRenderState(D3DRS_SRCBLEND,&src);d->GetRenderState(D3DRS_DESTBLEND,&dst);
            d->GetRenderState(D3DRS_BLENDOP,&op);d->GetRenderState(D3DRS_ALPHATESTENABLE,&test);
            if(auto* row=keys.row;row&&row->blend==draw.blend&&row->src==src&&row->dst==dst&&row->op==op){++row->draws;row->alpha_test=test;row->role=draw.role;}else{
            const auto attribution_key=keys.vk+":"+keys.pk+":"+std::to_string(draw.blend?1:0)+"-"+std::to_string(src)+"-"+std::to_string(dst)+"-"+std::to_string(op);
            if(reactive_attribution.size()<512||reactive_attribution.count(attribution_key)){
                auto& stat=reactive_attribution[attribution_key];++stat.draws;stat.blend=draw.blend;stat.src=src;stat.dst=dst;stat.op=op;stat.alpha_test=test;stat.role=draw.role;keys.row=&stat;}}}
        if(draw.role==On12Graphics::ReactiveSources::StaticBlend&&static_blend_enabled){++static_blend_skipped;return;}
        // Blended tree billboards outside the colour-motion path are opaque in
        // their interior; marking them reactive removed all history from trees.
        if(draw.role==On12Graphics::ReactiveSources::ColourMotion&&draw.blend&&(reactive_grade&On12NativeMotion::GradedReactive)){++static_blend_skipped;return;}
        // Bit 8 (256): no water coverage. FSR keeps water history; measured calmer
        // shores on Whitewater Falls and one re-rendered draw less per water tile.
        if((camera_motion_mode&256)&&draw.role==On12Graphics::ReactiveSources::Water){++reactive_excluded_draws;return;}
        if((camera_motion_mode&16)&&(reactive_grade&On12NativeMotion::GradedReactive)&&draw.role==On12Graphics::ReactiveSources::Unknown&&draw.blend){
            if(particle_snapshot_frame!=presents+1){particle_diff_hr=ParticleTargets();
                if(SUCCEEDED(particle_diff_hr))particle_diff_hr=context->NativeDevice()->StretchRect(target.Get(),nullptr,particle_before_surface.Get(),nullptr,D3DTEXF_NONE);
                if(SUCCEEDED(particle_diff_hr))particle_snapshot_frame=presents+1;}
            if(particle_snapshot_frame==presents+1){++particle_diff_draws;return;}}
        reactive_hr=automatic_motion->ReactiveDraw(presents+1,automatic_epoch,vertex,pixel,draw.role==On12Graphics::ReactiveSources::Water||(draw.role==On12Graphics::ReactiveSources::ColourMotion&&!draw.blend),reactive_grade);
        if(SUCCEEDED(reactive_hr))++reactive_submitted;else{reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;}
    }catch(...){reactive_hr=E_OUTOFMEMORY;reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;}
}
}

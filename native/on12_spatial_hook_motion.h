// Part of on12_spatial_hook.cpp: object motion.
// Owns: pose probe, lifetimes, shader bindings, native mailbox, the automatic
// motion client with its target and counters, and the camera motion mode.
#pragma once

namespace {
On12Graphics::MotionPoseProbe* motion_pose=nullptr;
On12Graphics::DoodadLifetimes* doodad_lifetimes=nullptr;
On12Graphics::MotionShaderBindings* motion_bindings=nullptr;
bool motion_binding_ready=false;DWORD motion_binding_sequence=0;HRESULT motion_binding_hr=S_FALSE;
std::string motion_assets_sha;
On12Graphics::NativeMailboxLink* native_mailbox=nullptr;
DWORD mailbox_sequence=0,mailbox_remaining=0,mailbox_frame_markers=0;HRESULT mailbox_hr=E_NOINTERFACE;
On12NativeMailbox::GeometryQuery mailbox_geometry;bool mailbox_geometry_observed=false;
On12Graphics::NativeMotionClient* automatic_motion=nullptr;
IDirect3DTexture9* automatic_texture=nullptr;IDirect3DSurface9* automatic_surface=nullptr;
DWORD automatic_sequence=0,automatic_remaining=0;bool automatic_queued=false;HRESULT automatic_hr=E_NOINTERFACE;
bool automatic_continuous=false,automatic_resume_pending=false,automatic_continuous_desired=false;
std::uint64_t automatic_epoch=0,automatic_ordered_frames=0,automatic_unpublished_frames=0,automatic_pixel_readbacks=0;
std::uint64_t frame_submitted_start=0,frame_applied_start=0,frame_restored_start=0,frame_rejected_start=0,frame_failures_start=0,frame_dropped_start=0;
bool AutomaticActive(){return automatic_remaining||automatic_continuous;}
HRESULT automatic_submission_hr=S_OK;
On12NativeMotion::Statistics automatic_stats;On12NativeMotion::HistoryStatistics automatic_history;
On12NativeMailbox::Query automatic_delivery;
// Camera motion: static draws skip the per-draw motion pass; the reconstruction
// prepare pass reprojects their depth with the camera instead. Moving (skinned)
// draws and the first draw of each frame keep per-draw motion.
bool camera_motion_enabled=false;DWORD camera_motion_mode=0,camera_motion_sequence=0;std::uint64_t camera_motion_skipped=0,camera_motion_opened_frame=0;
// Skinned draws whose world matrix and bone palette repeat a draw of the
// previous frame have no object motion: camera reprojection is exact for them
// (camera_motion_mode bit 5 = 32).
std::unordered_set<std::uint64_t> skinned_previous,skinned_current;std::uint64_t skinned_pose_frame=0,skinned_static_skipped=0;
// Machines (camera_motion_mode bit 12 = 4096, works with bit 2 = 4): skinned draws with
// at most 12 bones and a real mesh, in practice the turning parts of buildings (mill sails).
// They alone get per-draw motion, and only while their pose changes. People have 19 bones
// and more, flags and ribbons a few dozen vertices (docs/REMASTER-PARTICLES.md).
constexpr UINT machine_bone_constants=36,machine_vertices=100;UINT draw_vertices=0;std::uint64_t machine_checked=0,machine_moving=0;volatile long long machine_ticks=0;
std::uint64_t PoseHash(const float* floats,const void* shader,size_t bones=150)noexcept{std::uint64_t value=14695981039346656037ull^reinterpret_cast<std::uintptr_t>(shader);
    auto mix=[&](const float* p,size_t count){const auto* w=reinterpret_cast<const std::uint64_t*>(p);for(size_t i=0;i<count/2;++i){value^=w[i];value*=1099511628211ull;value^=value>>29;}};
    mix(floats+68*4,4*4);mix(floats+80*4,bones*4);return value;}
std::uint64_t automatic_submitted=0,automatic_confidence_pixels=0,automatic_moving_pixels=0,automatic_bad_pixels=0;
std::uint64_t automatic_skinned_draws=0,automatic_object_tags=0,automatic_finished_frames=0,automatic_wind_draws=0,automatic_dissolving_draws=0;
std::uint64_t automatic_motion_capture_frame=0;
std::uint64_t automatic_world_upload=0;
std::vector<std::uint64_t> motion_lifetimes;

struct MotionAssetCommand {DWORD size=0,version=0,sequence=0,reserved=0;std::array<unsigned char,32> sha{};};
static_assert(sizeof(MotionAssetCommand)==48,"Private shader asset command ABI");
HRESULT LoadMotionAssets(const MotionAssetCommand& command){
    const char* digits="0123456789abcdef";std::string expected;for(const auto c:command.sha){expected+=digits[c>>4];expected+=digits[c&15];}
    if(motion_binding_ready)return expected==motion_assets_sha?S_OK:E_ACCESSDENIED;
    const auto path=directory+L"\\on12-motion-assets.private.bin";if(!Parents(path))return E_ACCESSDENIED;
    MotionAssetFile file;file.value=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return HRESULT_FROM_WIN32(GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)
        ||size.QuadPart<52||size.QuadPart>16*1024*1024)return On12Graphics::On12Invalid(900489);
    std::vector<unsigned char> bytes(static_cast<size_t>(size.QuadPart));DWORD read=0;
    if(!ReadFile(file.value,bytes.data(),static_cast<DWORD>(bytes.size()),&read,nullptr)||read!=bytes.size())return E_FAIL;
    std::string actual;if(!Hash(bytes.data(),static_cast<ULONG>(bytes.size()),actual)||actual!=expected)return E_ACCESSDENIED;
    if(!context||!context->NativeDevice())return E_UNEXPECTED;
    if(!motion_bindings)motion_bindings=new On12Graphics::MotionShaderBindings;
    const HRESULT hr=motion_bindings->Initialize(context->NativeDevice(),bytes.data(),bytes.size());
    if(SUCCEEDED(hr)){motion_binding_ready=true;motion_assets_sha=actual;}return hr;
}
void MotionBindingCommand()noexcept {
    try {
        MotionAssetCommand command;MotionAssetFile file;
        file.value=CreateFileW((directory+L"\\on12-motion-assets.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
        const bool valid=GetFileInformationByHandle(file.value,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileSizeEx(file.value,&size)&&size.QuadPart==sizeof(command)
            &&ReadFile(file.value,&command,sizeof(command),&read,nullptr)&&read==sizeof(command)&&command.size==sizeof(command)&&command.version==1&&!command.reserved;
        if(valid&&command.sequence>motion_binding_sequence){motion_binding_sequence=command.sequence;motion_binding_hr=LoadMotionAssets(command);}
    }catch(...){motion_binding_hr=E_OUTOFMEMORY;}
}
void NativeMailboxCommand()noexcept {
    try{
        On12Graphics::MotionPoseCommand command;MotionAssetFile file;
        file.value=CreateFileW((directory+L"\\on12-native-mailbox.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
        const bool valid=GetFileInformationByHandle(file.value,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileSizeEx(file.value,&size)&&size.QuadPart==sizeof(command)
            &&ReadFile(file.value,&command,sizeof(command),&read,nullptr)&&read==sizeof(command)&&command.size==16&&command.version==1&&command.frames>=2&&command.frames<=4;
        if(valid&&command.sequence>mailbox_sequence){mailbox_sequence=command.sequence;
            if(!native_mailbox)native_mailbox=new On12Graphics::NativeMailboxLink;
            if(!native_mailbox->Ready()){mailbox_geometry={};mailbox_geometry_observed=false;mailbox_hr=native_mailbox->Shutdown();if(SUCCEEDED(mailbox_hr))mailbox_hr=native_mailbox->Initialize(context->NativeDevice(),GetModuleHandleW(L"d3d9on12.dll"));}
            if(native_mailbox->Ready()){mailbox_remaining=command.frames;mailbox_hr=S_OK;}
        }
    }catch(...){mailbox_hr=E_OUTOFMEMORY;mailbox_remaining=0;}
}
void CameraMotionCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-camera-motion.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>8191||command.sequence<=camera_motion_sequence)return;
    // Bit 0 (1): skip static per-draw motion; bit 1 (2): camera motion in the
    // prepare pass; bit 2 (4): skip skinned per-draw motion too; bit 3 (8):
    // skip reactive and colour-motion draws (diagnostic); bit 4 (16): particle
    // difference mask; bit 5 (32): skip skinned draws with a repeated pose;
    // bit 6 (64): per-draw state cache; bit 7 (128): skip colour-motion draws;
    // bit 8 (256): no water coverage; bit 9 (512): keep per-draw motion for
    // wind-animated SpeedTree draws (their leaves move with a static camera);
    // bit 10 (1024): limit that to leaf-card programs; bit 11 (2048): reproject
    // far-plane (sky) pixels as directions instead of marking them current-only.
    // bit 12 (4096): per-draw motion for turning machines although bit 2 is set.
    // Play default: 471 (1|2|4|16|64|128|256).
    camera_motion_sequence=command.sequence;camera_motion_mode=command.enabled;draw_cache_enabled=(command.enabled&64)!=0;InvalidateDrawState();camera_motion_enabled=command.enabled==3;
}
void MotionPoseEnd() noexcept {
    if(!motion_pose||!motion_pose->End())return;
    try{const auto header=motion_pose->Header();const auto path=directory+L"\\on12-motion-pose-"+std::to_wstring(header.sequence)+L".private.bin",temporary=path+L".tmp";
        if(!Parents(temporary.c_str()))return;
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(file==INVALID_HANDLE_VALUE)return;
        BY_HANDLE_FILE_INFORMATION info{};DWORD bytes=0;const auto& records=motion_pose->Records();const auto data_bytes=static_cast<DWORD>(records.size()*sizeof(On12Graphics::MotionPoseRecord));
        const bool good=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&WriteFile(file,&header,sizeof(header),&bytes,nullptr)&&bytes==sizeof(header)
            &&(!data_bytes||(WriteFile(file,records.data(),data_bytes,&bytes,nullptr)&&bytes==data_bytes));CloseHandle(file);
        if(good&&MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)&&motion_lifetimes.size()==records.size()){
            const auto identities=directory+L"\\on12-motion-lifetimes-"+std::to_wstring(header.sequence)+L".private.bin",pending=identities+L".tmp";
            HANDLE output=CreateFileW(pending.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(output==INVALID_HANDLE_VALUE)return;
            const DWORD metadata[]={16,1,header.sequence,header.records};const auto token_bytes=static_cast<DWORD>(motion_lifetimes.size()*sizeof(std::uint64_t));
            const bool written=GetFileInformationByHandle(output,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&WriteFile(output,metadata,sizeof(metadata),&bytes,nullptr)&&bytes==sizeof(metadata)
                &&(!token_bytes||(WriteFile(output,motion_lifetimes.data(),token_bytes,&bytes,nullptr)&&bytes==token_bytes));CloseHandle(output);
            if(written)MoveFileExW(pending.c_str(),identities.c_str(),MOVEFILE_REPLACE_EXISTING);
        }
    }catch(...){motion_pose->Stop();}
}
__declspec(noinline) void ObserveMotionPose(IDirect3DDevice9* d,const On12Graphics::MotionPoseKey& draw_key)noexcept{
    if(!motion_pose||!motion_pose->CanObserve()||!SceneOwn(d)||scene->Ui()||!boundary->Geometry())return;
    Guard guard;Scope scope;
    try{
        On12Graphics::MotionPoseRecord key;key.kind=draw_key.kind;key.primitive=draw_key.primitive;key.base_vertex=draw_key.base_vertex;
        key.minimum=draw_key.minimum;key.vertices=draw_key.vertices;key.start=draw_key.start;key.primitives=draw_key.primitives;
        auto* raw=context->NativeDevice();ComPtr<IDirect3DSurface9> target;D3DSURFACE_DESC desc{};
        if(!raw||FAILED(raw->GetRenderTarget(0,&target))||!target||FAILED(target->GetDesc(&desc))||desc.Format!=D3DFMT_R32F||desc.Width!=render_width||desc.Height!=render_height)return;
        ComPtr<IDirect3DVertexShader9> vs;ComPtr<IDirect3DPixelShader9> ps;
        if(FAILED(d->GetVertexShader(&vs))||!motion_pose->Skinning(vs.Get()))return;
        d->GetPixelShader(&ps);key.vertex_shader=reinterpret_cast<std::uintptr_t>(vs.Get());key.pixel_shader=reinterpret_cast<std::uintptr_t>(ps.Get());
        std::uint64_t lifetime=0;const bool observed=motion_pose->Observe(key,[&](On12Graphics::MotionPoseRecord& record){
            if(FAILED(projection_jitter->GetConstants(0,record.constants.data(),256))||FAILED(d->GetVertexShaderConstantI(0,record.integers.data(),16))
                ||FAILED(d->GetVertexShaderConstantB(0,record.booleans.data(),16)))return false;
            ComPtr<IDirect3DVertexBuffer9> vertices;ComPtr<IDirect3DIndexBuffer9> indices;UINT offset=0,stride=0,frequency=0;
            if(SUCCEEDED(d->GetStreamSource(0,&vertices,&offset,&stride))&&vertices){D3DVERTEXBUFFER_DESC info{};
                record.vertex_buffer=reinterpret_cast<std::uintptr_t>(vertices.Get());record.offset=offset;record.stride=stride;
                if(SUCCEEDED(vertices->GetDesc(&info))){record.vb_usage=info.Usage;record.vb_bytes=info.Size;}}
            if(SUCCEEDED(d->GetStreamSourceFreq(0,&frequency)))record.frequency=frequency;
            if(SUCCEEDED(d->GetIndices(&indices))&&indices){D3DINDEXBUFFER_DESC info{};record.index_buffer=reinterpret_cast<std::uintptr_t>(indices.Get());if(SUCCEEDED(indices->GetDesc(&info)))record.index_format=info.Format;}
            using Stack=void(WINAPI*)(PULONG_PTR,PULONG_PTR);const auto stack=reinterpret_cast<Stack>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"GetCurrentThreadStackLimits"));
            ULONG_PTR low=0,high=0;if(stack)stack(&low,&high);
            auto describe=[&](std::uint64_t source,std::uint32_t& type,std::uint32_t& local){if(!source)return;MEMORY_BASIC_INFORMATION info{};
                if(VirtualQuery(reinterpret_cast<void*>(static_cast<std::uintptr_t>(source)),&info,sizeof(info))==sizeof(info))type=info.Type;
                local=source>=low&&source<high?1u:0u;};
            describe(record.source,record.source_type,record.source_stack);describe(record.bone_source,record.bone_source_type,record.bone_source_stack);
            if(doodad_lifetimes)lifetime=doodad_lifetimes->Resolve(static_cast<std::uintptr_t>(record.source),record.constants.data()+68*4);
            if(motion_binding_ready&&motion_bindings){
                ComPtr<IDirect3DVertexShader9> physical_vertex;ComPtr<IDirect3DPixelShader9> physical_pixel;
                motion_binding_hr=raw->GetVertexShader(&physical_vertex);if(SUCCEEDED(motion_binding_hr))motion_binding_hr=raw->GetPixelShader(&physical_pixel);
                if(SUCCEEDED(motion_binding_hr)){const On12Graphics::MotionShaderBinding* candidate=nullptr;motion_binding_hr=motion_bindings->Resolve(physical_vertex.Get(),physical_pixel.Get(),candidate);}
            }
            return true;
        });
        if(observed)motion_lifetimes.push_back(lifetime);
    }catch(...){motion_pose->Stop();}
}
void NativeMailboxBeforeDraw(IDirect3DDevice9* d)noexcept {
    if(AutomaticActive()||!mailbox_remaining||!native_mailbox||!native_mailbox->Ready()||!motion_pose||!motion_pose->Enabled()||!motion_pose->CanObserve()
        ||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui()||!boundary->Geometry()||mailbox_frame_markers>=128)return;
    Guard guard;Scope scope;
    try{auto* raw=context->NativeDevice();ComPtr<IDirect3DSurface9> target;D3DSURFACE_DESC description{};ComPtr<IDirect3DVertexShader9> vertex;
        if(!raw||FAILED(raw->GetRenderTarget(0,&target))||!target||FAILED(target->GetDesc(&description))||description.Format!=D3DFMT_R32F||description.Width!=render_width||description.Height!=render_height
            ||FAILED(raw->GetVertexShader(&vertex))||!motion_pose->Skinning(vertex.Get()))return;
        mailbox_hr=native_mailbox->Mark(presents+1);++mailbox_frame_markers;
    }catch(...){mailbox_hr=E_OUTOFMEMORY;mailbox_remaining=0;}
}
}

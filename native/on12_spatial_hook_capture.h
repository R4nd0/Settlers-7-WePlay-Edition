// Part of on12_spatial_hook.cpp: diagnostic captures to files. Nothing here
// runs without its private command.
// Owns: the temporal input probe and the scene capture burst.
#pragma once

namespace {
On12Graphics::TemporalInputProbe temporal_inputs;
HRESULT scene_capture_hr=S_FALSE;
bool scene_sequence_capture=false;DWORD scene_captured_frames=0;
On12Graphics::SceneCaptureBurst scene_burst;
DWORD SceneCaptureSequence(){return scene_burst.Current(presents+1)?scene_burst.sequence:automatic_sequence;}

// Explicit, bounded, read-only observation. V1 is metadata only. V2 explicitly
// requests one synchronizing R32F readback; never use V2 for FPS measurements.
void TemporalInputCommand() noexcept {
    if(!scene_mode)return;
    try {
    Guard guard;
    HANDLE file=CreateFileW((directory+L"\\on12-temporal-inputs.private.command").c_str(),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return;
    std::array<DWORD,6> words{};LARGE_INTEGER size{};BY_HANDLE_FILE_INFORMATION info{};DWORD count=0;
    const bool valid=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
        &&GetFileSizeEx(file,&size)&&(size.QuadPart==16||size.QuadPart==24)&&ReadFile(file,words.data(),static_cast<DWORD>(size.QuadPart),&count,nullptr)&&count==size.QuadPart;
    CloseHandle(file);
    if(valid&&words[2]!=temporal_inputs.Sequence()){
        if(size.QuadPart==16){On12Graphics::TemporalInputCommand value;std::memcpy(&value,words.data(),sizeof(value));if(temporal_inputs.Arm(value))native_jitter_remaining=projection_jitter_remaining=0;}
        else{On12Graphics::TemporalInputDepthCommand value;std::memcpy(&value,words.data(),sizeof(value));
            if(value.version==3&&(!native_temporal||!native_temporal->Scope().Ready())){native_jitter_hr=E_NOINTERFACE;return;}
            if(value.version==4&&(!projection_jitter||!projection_jitter->Ready()))return;
            if(temporal_inputs.Arm(value)){native_jitter_remaining=value.version==3?value.frames:0;projection_jitter_remaining=value.version==4?value.frames:0;}
        }
    }
    }catch(...){temporal_inputs.Invalidate();}
}
void SceneCaptureCommand()noexcept {
    if(!automatic_continuous||!automatic_continuous_desired||!context||!context->ReconstructionReady())return;
    On12Graphics::SceneCaptureCommand command;MotionAssetFile file;
    file.value=CreateFileW((directory+L"\\on12-scene-capture.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.sequence<=automatic_sequence)return;
    if(scene_burst.Arm(command,reconstruction_device_generation)){scene_captured_frames=0;scene_capture_hr=S_FALSE;}
}
void TemporalDepthCapture(){
    auto result=temporal_inputs.Depth();
    ComPtr<IDirect3DBaseTexture9> base;ComPtr<IDirect3DTexture9> texture;
    auto* native=context->NativeDevice();result.result=native->GetTexture(0,&base);
    if(SUCCEEDED(result.result))result.result=base?base.As(&texture):D3DERR_NOTFOUND;
    On12Graphics::R32DepthCapture pixels;
    if(SUCCEEDED(result.result))result.result=On12Graphics::ReadR32Depth(native,texture.Get(),pixels);
    if(SUCCEEDED(result.result)){
        result.width=pixels.width;result.height=pixels.height;result.finite=pixels.finite;result.interior=pixels.interior;result.minimum=pixels.minimum;result.maximum=pixels.maximum;
        On12Graphics::TemporalDepthHeader header;header.width=pixels.width;header.height=pixels.height;header.frame=result.frame;header.normalized_depth_scale=result.scale;
        const auto path=directory+L"\\on12-temporal-depth-"+std::to_wstring(temporal_inputs.Sequence())+L".private.bin";
        const bool parents=Parents(path.c_str());
        HANDLE file=parents?CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr):INVALID_HANDLE_VALUE;
        if(file==INVALID_HANDLE_VALUE)result.result=parents?HRESULT_FROM_WIN32(GetLastError()):E_ACCESSDENIED;
        else{DWORD bytes=0;const DWORD count=static_cast<DWORD>(pixels.pixels.size()*sizeof(float));
            const bool written=WriteFile(file,&header,sizeof(header),&bytes,nullptr)&&bytes==sizeof(header)&&WriteFile(file,pixels.pixels.data(),count,&bytes,nullptr)&&bytes==count;
            const DWORD error=GetLastError();CloseHandle(file);result.written=written;if(!written)result.result=HRESULT_FROM_WIN32(error?error:ERROR_WRITE_FAULT);
        }
    }
    temporal_inputs.DepthResult(result);
}
void TemporalInputCapture(IDirect3DDevice9* d,bool ui) noexcept {
    if(!temporal_inputs.Active())return;
    Guard guard;
    try {
        auto read=[&]{On12Graphics::TemporalBoundaryInputs value;value.logical=On12Graphics::ReadTemporalDeviceInputs(d);
            value.physical=On12Graphics::ReadTemporalDeviceInputs(context->NativeDevice());
            if(native_temporal&&native_temporal->Scope().Ready()){
                const auto& scope=native_temporal->Scope();const auto jitter=scope.Jitter();value.jitter_for_frame=scope.Enabled();value.jitter_x=jitter[0];value.jitter_y=jitter[1];
                On12NativeTemporal::Query q;value.native_query=scope.Snapshot(q);if(SUCCEEDED(value.native_query))value.native_shifted_resolves=q.shifted_resolves;
            }
            if(projection_jitter&&projection_jitter->Ready()){
                const auto jitter=projection_jitter->Jitter();const auto stats=projection_jitter->Stats();
                value.jitter_for_frame=projection_jitter->Enabled();value.jitter_x=jitter[0];value.jitter_y=jitter[1];
                value.projection_applies=stats.applied;value.projection_restores=stats.restored;
                value.projection_verified_frame=stats.verified_frame;value.projection_verified_banks=stats.verified_banks;value.projection_readback=stats.readback_result;
            }return value;};
        if(!ui){if(temporal_inputs.Composite(presents+1,read)&&temporal_inputs.BeginDepth(presents+1))TemporalDepthCapture();return;}
        if(!temporal_inputs.Ui(presents+1,read))return;
        std::ostringstream out;temporal_inputs.Json(out);const auto bytes=out.str();
        const auto path=directory+L"\\on12-temporal-inputs.private.json",temporary=path+L".tmp";
        if(!Parents(temporary.c_str()))return;
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;
        BY_HANDLE_FILE_INFORMATION info{};DWORD count=0;
        const bool written=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
            &&bytes.size()<128*1024&&WriteFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)&&count==bytes.size();CloseHandle(file);
        if(written)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
    }catch(...){temporal_inputs.Invalidate();}
}
void ReactiveEnd()noexcept {
    reactive_ready_frame=reactive_pixels=reactive_bad_pixels=0;if(!reactive_enabled||!reactive_initialized||!reactive_texture)return;
    try {
        ++automatic_pixel_readbacks;On12Graphics::R32DepthCapture capture;reactive_hr=On12Graphics::ReadR32Depth(context->NativeDevice(),reactive_texture,capture);
        if(FAILED(reactive_hr))return;
        // Graded coverage legitimately writes values between 0 and 1.
        const bool graded=(reactive_grade&On12NativeMotion::GradedReactive)!=0;
        for(const auto value:capture.pixels){if(!std::isfinite(value)||value<0||value>1||(!graded&&value!=0&&value!=1))++reactive_bad_pixels;else if(value>0)++reactive_pixels;}
        struct Header {DWORD size=32,version=1,width=0,height=0;std::uint64_t frame=0;DWORD sequence=0,reserved=0;};static_assert(sizeof(Header)==32,"Reactive capture ABI");
        Header header;header.width=render_width;header.height=render_height;header.frame=presents+1;header.sequence=SceneCaptureSequence();
        const auto path=directory+L"\\on12-reactive-mask-"+std::to_wstring(header.sequence)+L"-"+std::to_wstring(header.frame)+L".private.bin";
        if(!Parents(path.c_str())){reactive_hr=E_ACCESSDENIED;return;}MotionAssetFile output;
        output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);DWORD bytes=0;
        if(output.value==INVALID_HANDLE_VALUE||!WriteFile(output.value,&header,sizeof(header),&bytes,nullptr)||bytes!=sizeof(header)
            ||!WriteFile(output.value,capture.pixels.data(),static_cast<DWORD>(capture.pixels.size()*4),&bytes,nullptr)||bytes!=capture.pixels.size()*4){reactive_hr=E_FAIL;return;}
        if(reactive_selection.Selected()&&!reactive_bad_pixels&&automatic_history.frame_valid&&automatic_history.ready_frame==header.frame
            &&NativeFrameBalanced()&&automatic_delivery.queued==automatic_delivery.consumed)reactive_ready_frame=header.frame;
    }catch(...){reactive_hr=E_OUTOFMEMORY;reactive_selection.Invalidate();}
}
HRESULT CaptureSceneImage(IDirect3DSurface9* surface,const wchar_t* label){
    if(!surface)return E_POINTER;auto* native=context->NativeDevice();D3DSURFACE_DESC desc{};auto hr=surface->GetDesc(&desc);if(FAILED(hr))return hr;
    if((desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8&&desc.Format!=D3DFMT_R32F)||!desc.Width||!desc.Height||desc.Width>4096||desc.Height>4096)return On12Graphics::On12Invalid(901212);
    ComPtr<IDirect3DSurface9> copy;hr=native->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr);if(FAILED(hr))return hr;
    ++automatic_pixel_readbacks;hr=native->GetRenderTargetData(surface,copy.Get());if(FAILED(hr))return hr;D3DLOCKED_RECT lock{};hr=copy->LockRect(&lock,nullptr,D3DLOCK_READONLY);if(FAILED(hr))return hr;
    std::vector<unsigned char> pixels;try{pixels.resize(static_cast<size_t>(desc.Width)*desc.Height*4);}catch(...){copy->UnlockRect();return E_OUTOFMEMORY;}
    if(!lock.pBits||lock.Pitch<static_cast<INT>(desc.Width*4)){copy->UnlockRect();return E_UNEXPECTED;}
    for(UINT y=0;y<desc.Height;++y)std::memcpy(pixels.data()+static_cast<size_t>(y)*desc.Width*4,static_cast<const unsigned char*>(lock.pBits)+static_cast<size_t>(y)*lock.Pitch,desc.Width*4);
    hr=copy->UnlockRect();if(FAILED(hr))return hr;
    struct Header{DWORD size=32,version=1,width=0,height=0;std::uint64_t frame=0;DWORD sequence=0,format=0;};static_assert(sizeof(Header)==32,"Scene colour capture ABI");
    Header header;header.width=desc.Width;header.height=desc.Height;header.frame=presents+1;header.sequence=SceneCaptureSequence();header.format=static_cast<DWORD>(desc.Format);
    const auto path=directory+L"\\"+label+L"-"+std::to_wstring(header.sequence)+L"-"+std::to_wstring(header.frame)+L".private.bin";
    if(!Parents(path.c_str()))return E_ACCESSDENIED;MotionAssetFile output;DWORD bytes=0;
    output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return output.value!=INVALID_HANDLE_VALUE&&WriteFile(output.value,&header,sizeof(header),&bytes,nullptr)&&bytes==sizeof(header)
        &&WriteFile(output.value,pixels.data(),static_cast<DWORD>(pixels.size()),&bytes,nullptr)&&bytes==pixels.size()?S_OK:E_FAIL;
}
HRESULT CaptureSceneMetadata(std::uint64_t previous_frame,bool applied,bool reused,bool sdk,unsigned phases,const std::array<float,2>& jitter,const On12Graphics::Temporal::Parameters& quality,bool current_source_captured,float reference_antialiasing){
    std::ostringstream text;text.imbue(std::locale::classic());text<<std::setprecision(9)
        <<"{\"format\":\"s7-on12-scene-frame-v"<<(sdk?2:1)<<"\",\"sequence\":"<<SceneCaptureSequence()<<",\"frame\":"<<presents+1
        <<",\"epoch\":"<<automatic_epoch<<",\"previous_frame\":"<<previous_frame<<",\"render_size\":["<<render_width<<","<<render_height
        <<"],\"output_size\":["<<output_width<<","<<output_height<<"],\"jitter\":["<<jitter[0]<<","<<jitter[1]
        <<"],\"output_unjittered\":true,\"current_source_captured\":"<<(current_source_captured?"true":"false")<<",\"spatial_reference_antialiasing\":"<<reference_antialiasing
        <<",\"taa_applied\":"<<(applied?"true":"false")<<",\"taa_reused\":"<<(reused?"true":"false")
        <<",\"depth_scale\":"<<temporal_depth_scale<<",\"depth_threshold\":["<<quality.depth_relative<<","<<quality.depth_absolute<<"],\"camera\":[";
    for(size_t n=0;n<temporal_camera.size();++n)text<<(n?",":"")<<temporal_camera[n];text<<"]";
    if(sdk){const auto stats=context->ReconstructionStats();text<<",\"sdk_applied\":true,\"sdk_submitted\":"<<stats.submitted
        <<",\"sdk_generation\":"<<reconstruction_device_generation<<",\"sdk_command_sequence\":"<<reconstruction_accepted_sequence
        <<",\"jitter_phases\":"<<phases<<",\"fallback_antialiasing\":"<<reconstruction_fallback_antialiasing<<",\"warmup_frames\":"<<(scene_burst.Current(presents+1)?scene_burst.warmup:0)<<",\"sdk_provider\":\"";
        for(char c:stats.provider){if(!c)break;if(c=='"'||c=='\\')text<<'\\';if(static_cast<unsigned char>(c)>=32)text<<c;}text<<"\"";}
    text<<",\"colour_motion_enabled\":"<<(colour_motion_enabled?"true":"false")<<",\"colour_motion_sequence\":"<<colour_motion_sequence<<",\"colour_motion_submitted\":"<<colour_motion_submitted;
    text<<",\"static_blend_enabled\":"<<(static_blend_enabled?"true":"false")<<",\"static_blend_sequence\":"<<static_blend_sequence;
    text<<",\"reactive_grade\":"<<reactive_grade;
    text<<"}\n";
    const auto bytes=text.str();const auto path=directory+L"\\on12-scene-frame-"+std::to_wstring(SceneCaptureSequence())+L"-"+std::to_wstring(presents+1)+L".private.json";
    if(!Parents(path.c_str()))return E_ACCESSDENIED;MotionAssetFile output;DWORD written=0;
    output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return output.value!=INVALID_HANDLE_VALUE&&WriteFile(output.value,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size()?S_OK:E_FAIL;
}
}

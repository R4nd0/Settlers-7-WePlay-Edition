// Part of on12_spatial_hook.cpp: connection to the reconstruction worker.
// Owns: the connection and device generation, the rest hold switch and the light
// constants sent with a frame.
#pragma once

namespace {
DWORD reconstruction_sequence=0;HRESULT reconstruction_hr=S_FALSE;bool reconstruction_pipes_consumed=false,reconstruction_desired=false;
bool reconstruction_config_complete=true;
std::uint64_t reconstruction_device_generation=1,reconstruction_command_generation=0;
DWORD reconstruction_accepted_sequence=0;bool reconstruction_device_ready=true;
bool reconstruction_reset_pending=false;
std::uint64_t reconstruction_ready_frame=0;
LONGLONG reconstruction_ui_tick=0;
float reconstruction_fallback_antialiasing=0;
// Light constants of this frame (tap 4.1). A rejected block leaves the fields off.
On12Graphics::SceneLight scene_light;std::uint64_t scene_light_frame=0,scene_light_attempt=0,scene_light_frames=0,scene_light_rejects=0;DWORD scene_light_tries=0;std::uint32_t scene_light_result=0;
// Still view (on12-rest-hold.private.command): 0 one repeated jitter phase, 1 the same with
// the host's hold per pixel, 2 (default) the jitter runs on and the worker shows the mean
// over whole cycles. A worker that cannot do that gets 1.
DWORD rest_hold_mode=2,rest_hold_sequence=0;
bool StillViewCycles(){return rest_hold_mode==2&&context&&context->ReconstructionReady()&&context->ReconstructionStats().still_view;}

void ReconstructionCommand()noexcept {
    if(!scene_mode||!context||stopped||failure)return;
    try{On12Graphics::Reconstruction::ConnectionCommandV2 packet;auto& command=packet.command;MotionAssetFile file;
        file.value=CreateFileW((directory+L"\\on12-reconstruction.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER length{};DWORD read=0;
        if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&length)||(length.QuadPart!=sizeof(command)&&length.QuadPart!=sizeof(packet))
            ||!ReadFile(file.value,&packet,static_cast<DWORD>(length.QuadPart),&read,nullptr)||read!=length.QuadPart||command.size!=read
            ||!((command.version==1&&read==sizeof(command))||(command.version==2&&read==sizeof(packet)&&packet.device_generation))||!command.sequence||command.sequence<=reconstruction_sequence||command.enabled>1)return;
        struct Complete{Complete(){reconstruction_config_complete=false;}~Complete(){reconstruction_config_complete=true;}} complete;
        reconstruction_sequence=command.sequence;reconstruction_command_generation=command.version==1?1:packet.device_generation;reconstruction_pipes_consumed=false;
        if(reconstruction_command_generation!=reconstruction_device_generation){reconstruction_hr=HRESULT_FROM_WIN32(ERROR_RETRY);return;}
        if(command.enabled&&!reconstruction_device_ready){reconstruction_hr=DXGI_ERROR_WAS_STILL_DRAWING;return;}
        reconstruction_accepted_sequence=command.sequence;reconstruction_desired=command.enabled!=0;reconstruction_ui_tick=0;reconstruction_ready_frame=0;
        reconstruction_hr=context->Drain(5000);if(FAILED(reconstruction_hr))return;temporal_previous_frame=0;
        if(!command.enabled){reconstruction_hr=S_OK;return;}
        const auto& c=command.connection;
        if(c.width!=render_width||c.height!=render_height||c.output_width!=output_width||c.output_height!=output_height){reconstruction_hr=E_INVALIDARG;return;}
        std::array<ComPtr<ID3DBlob>,3> shaders;ComPtr<ID3DBlob> compile_errors;const char* entries[]{"VS","PreparePS","ComposePS"};
        const D3D_SHADER_MACRO macros[]{{"PREPARE","1"},{nullptr,nullptr}};
        for(UINT n=0;n<3;++n){compile_errors.Reset();reconstruction_hr=D3DCompile(On12ReconstructionResolveShader,std::strlen(On12ReconstructionResolveShader),"on12-reconstruction-host",n==1?macros:nullptr,nullptr,entries[n],n?"ps_5_0":"vs_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&shaders[n],&compile_errors);if(FAILED(reconstruction_hr))return;}
        reconstruction_hr=context->PrepareReconstruction(c,shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[1]->GetBufferPointer(),shaders[1]->GetBufferSize(),shaders[2]->GetBufferPointer(),shaders[2]->GetBufferSize(),&reconstruction_pipes_consumed);if(FAILED(reconstruction_hr))return;
        for(UINT n=0;n<2;++n){shaders[n].Reset();compile_errors.Reset();reconstruction_hr=D3DCompile(On12RestHoldShader,std::strlen(On12RestHoldShader),"on12-rest-hold",nullptr,nullptr,n?"PS":"VS",n?"ps_5_0":"vs_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&shaders[n],&compile_errors);if(FAILED(reconstruction_hr))return;}
        reconstruction_hr=context->PrepareRestHold(shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[1]->GetBufferPointer(),shaders[1]->GetBufferSize());context->SetRestHold(rest_hold_mode!=0);
    }catch(...){reconstruction_hr=E_OUTOFMEMORY;}
}
void RestHoldCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,mode=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-rest-hold.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.mode>2||command.sequence<=rest_hold_sequence)return;
    rest_hold_sequence=command.sequence;rest_hold_mode=command.mode;if(context)context->SetRestHold(rest_hold_mode!=0);
}
}

#pragma once
#include "on12_native_mailbox.h"
#include "water_on12_identity.h"
#include <d3d9.h>
#include <d3d9on12.h>
#include <d3d12.h>
#include <wrl/client.h>

namespace On12Graphics {
class NativeMailboxLink {
public:
    HRESULT Initialize(IDirect3DDevice9* device,HMODULE runtime){
        if(!device||!runtime||owner_)return E_INVALIDARG;owner_=GetCurrentThreadId();
        registration_=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxRegister"));
        queue_=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxQueue"));query_=reinterpret_cast<Call>(GetProcAddress(runtime,"WePlayOn12MailboxQuery"));
        if(!registration_||!queue_||!query_||!WaterOn12Identity::Belongs(reinterpret_cast<void*>(registration_),runtime)
            ||!WaterOn12Identity::Belongs(reinterpret_cast<void*>(queue_),runtime)||!WaterOn12Identity::Belongs(reinterpret_cast<void*>(query_),runtime))return E_NOINTERFACE;
        device_=device;HRESULT hr=device->QueryInterface(IID_PPV_ARGS(&bridge_));if(FAILED(hr))return hr;
        hr=bridge_->GetD3D12Device(IID_PPV_ARGS(&native_));if(FAILED(hr))return hr;
        D3D12_COMMAND_QUEUE_DESC description{};description.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr=native_->CreateCommandQueue(&description,IID_PPV_ARGS(&native_queue_));if(FAILED(hr))return hr;
        hr=device_->CreateRenderTarget(1,1,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&surface_,nullptr);if(FAILED(hr))return hr;
        hr=bridge_->UnwrapUnderlyingResource(surface_.Get(),native_queue_.Get(),IID_PPV_ARGS(&resource_));if(FAILED(hr))return hr;checked_out_=true;
        hr=bridge_->ReturnUnderlyingResource(surface_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;checked_out_=false;
        config_.device12=reinterpret_cast<std::uintptr_t>(native_.Get());config_.resource12=reinterpret_cast<std::uintptr_t>(resource_.Get());
        if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&config_.cookie),sizeof(config_.cookie),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0||!config_.cookie)return E_FAIL;
        status_=registration_(&config_);registered_=status_==On12NativeMailbox::Accepted;
        return registered_?S_OK:E_FAIL;
    }
    bool Ready()const{return registered_;}
    bool ReleasedWhileLost()const{return lost_release_;} // the last Shutdown skipped its flush wait (lost device)
    HRESULT Marker(DWORD token){
        if(!registered_||GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;if(!token)return E_INVALIDARG;
        RECT rectangle{0,0,1,1};return device_->ColorFill(surface_.Get(),&rectangle,token);
    }
    HRESULT Mark(std::uint64_t frame){
        if(!registered_||GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;
        On12NativeMailbox::Message message;message.device12=config_.device12;message.resource12=config_.resource12;message.cookie=config_.cookie;
        message.sequence=++sequence_;message.frame=frame;message.object=sequence_; // Diagnostic draw tag, never an entity proof.
        status_=queue_(&message);if(status_!=On12NativeMailbox::Accepted)return E_FAIL;
        return Marker(message.token);
    }
    HRESULT Snapshot(){
        if(!registered_||GetCurrentThreadId()!=owner_)return E_UNEXPECTED;
        On12NativeMailbox::Query value;value.device12=config_.device12;value.resource12=config_.resource12;value.cookie=config_.cookie;
        if(query_(&value)!=1)return E_FAIL;last_=value;return S_OK;
    }
    const On12NativeMailbox::Query& Last()const{return last_;}
    DWORD Status()const{return status_;}
    HRESULT Shutdown(){
        if(!owner_)return S_OK;if(GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;
        if(checked_out_){const HRESULT hr=bridge_->ReturnUnderlyingResource(surface_.Get(),0,nullptr,nullptr);if(FAILED(hr))return hr;checked_out_=false;}
        if(registered_){
            // A lost device (another desktop took the input: a Windows security prompt, the lock screen) cannot
            // flush: every step of this wait then answers D3DERR_DEVICELOST. The wait only lets the driver thread
            // receive what was queued; a lost device submits nothing more, so the mailbox is released without it.
            // Failing here would fail the game's own Reset, which the game treats as fatal.
            Microsoft::WRL::ComPtr<IDirect3DQuery9> event;HRESULT hr=device_->CreateQuery(D3DQUERYTYPE_EVENT,&event);
            if(SUCCEEDED(hr))hr=event->Issue(D3DISSUE_END);const auto start=GetTickCount64();BOOL complete=FALSE;
            while(SUCCEEDED(hr)){hr=event->GetData(&complete,sizeof(complete),D3DGETDATA_FLUSH);if(FAILED(hr)||(hr==S_OK&&complete))break;
                if(GetTickCount64()-start>=5000)return HRESULT_FROM_WIN32(WAIT_TIMEOUT);Sleep(1);
            }
            if(FAILED(hr)){if(hr!=D3DERR_DEVICELOST)return hr;lost_release_=true;}
            hr=Snapshot();if(FAILED(hr))return hr;auto stop=config_;stop.flags=1;status_=registration_(&stop);if(status_!=On12NativeMailbox::Accepted)return E_FAIL;
            registered_=false;
        }
        resource_.Reset();surface_.Reset();native_queue_.Reset();native_.Reset();bridge_.Reset();device_.Reset();owner_=0;return S_OK;
    }
private:
    using Call=DWORD(WINAPI*)(void*);
    DWORD owner_=0,status_=On12NativeMailbox::NoDevice;bool registered_=false,checked_out_=false,lost_release_=false;std::uint64_t sequence_=0;
    Call registration_=nullptr,queue_=nullptr,query_=nullptr;On12NativeMailbox::Registration config_;On12NativeMailbox::Query last_;
    Microsoft::WRL::ComPtr<IDirect3DDevice9> device_;Microsoft::WRL::ComPtr<IDirect3DDevice9On12> bridge_;
    Microsoft::WRL::ComPtr<ID3D12Device> native_;Microsoft::WRL::ComPtr<ID3D12CommandQueue> native_queue_;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> surface_;Microsoft::WRL::ComPtr<ID3D12Resource> resource_;
};
}

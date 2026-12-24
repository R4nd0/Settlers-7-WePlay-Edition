#pragma once
// What the graphics card and its driver offer, as one JSON object for the
// worker's backend report (docs/ON12-ALL-GPUS.md). Diagnosis only: nothing is
// selected or refused by these values.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <sstream>
#include <string>

namespace On12Graphics::Reconstruction {
inline std::string DeviceReport(ID3D12Device* device){
    using Microsoft::WRL::ComPtr;std::ostringstream out;out<<'{';
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter1> adapter;DXGI_ADAPTER_DESC1 desc{};
    if(SUCCEEDED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)))&&SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))&&SUCCEEDED(adapter->GetDesc1(&desc))){
        std::string name;for(const wchar_t* at=desc.Description;*at;++at)name+=*at>=32&&*at<127&&*at!='"'&&*at!='\\'?static_cast<char>(*at):'?';
        LARGE_INTEGER driver{};adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice),&driver);
        out<<"\"name\":\""<<name<<"\",\"vendor_id\":"<<desc.VendorId<<",\"device_id\":"<<desc.DeviceId<<",\"software\":"<<((desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)?"true":"false")
            <<",\"driver\":\""<<HIWORD(driver.HighPart)<<'.'<<LOWORD(driver.HighPart)<<'.'<<HIWORD(driver.LowPart)<<'.'<<LOWORD(driver.LowPart)<<"\",";}
    const D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_12_0,D3D_FEATURE_LEVEL_12_1,D3D_FEATURE_LEVEL_12_2};
    // Older runtimes refuse values they do not know, so step down until one is accepted.
    D3D12_FEATURE_DATA_FEATURE_LEVELS level{};level.pFeatureLevelsRequested=levels;
    for(UINT n=5;n;--n){level.NumFeatureLevels=n;if(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS,&level,sizeof(level))))break;}
    D3D12_FEATURE_DATA_SHADER_MODEL model{};
    for(unsigned value=0x68;value>=0x60;--value){model.HighestShaderModel=static_cast<D3D_SHADER_MODEL>(value);if(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&model,sizeof(model))))break;model.HighestShaderModel=D3D_SHADER_MODEL_5_1;}
    D3D12_FEATURE_DATA_D3D12_OPTIONS o{};device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS,&o,sizeof(o));
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1,&o1,sizeof(o1));
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 o4{};device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4,&o4,sizeof(o4));
    const auto flag=[](BOOL value){return value?"true":"false";};
    out<<"\"feature_level\":\""<<(level.MaxSupportedFeatureLevel>>12)<<'_'<<((level.MaxSupportedFeatureLevel>>8)&15)<<"\",\"shader_model\":\""<<(model.HighestShaderModel>>4)<<'_'<<(model.HighestShaderModel&15)
        <<"\",\"wave_ops\":"<<flag(o1.WaveOps)<<",\"wave_lanes\":["<<o1.WaveLaneCountMin<<','<<o1.WaveLaneCountMax<<"],\"native_16bit\":"<<flag(o4.Native16BitShaderOpsSupported)
        <<",\"typed_uav_load\":"<<flag(o.TypedUAVLoadAdditionalFormats)<<",\"binding_tier\":"<<o.ResourceBindingTier<<",\"heap_tier\":"<<o.ResourceHeapTier<<'}';
    return out.str();
}
}

#pragma once
#include "on12_native_motion_packet.h"
namespace D3D9on12 {class Device;class OffsetArg;}
namespace On12NativeMotion {
class Renderer {
public:
    Renderer();~Renderer();
    HRESULT Begin(D3D9on12::Device&,const On12NativeMailbox::Geometry&,std::shared_ptr<Work>,D3D9on12::OffsetArg,D3D9on12::OffsetArg)noexcept;
    HRESULT AutomaticDraw(D3D9on12::Device&,const On12NativeMailbox::Geometry&,std::shared_ptr<Work>,D3D9on12::OffsetArg,D3D9on12::OffsetArg)noexcept;
    HRESULT BeginReactive(D3D9on12::Device&,std::shared_ptr<Work>,D3D9on12::OffsetArg,D3D9on12::OffsetArg)noexcept;
    HRESULT Finish(D3D9on12::Device&,std::shared_ptr<Work>)noexcept;
    void Untracked(D3D9on12::Device&)noexcept;
    HRESULT End(D3D9on12::Device&)noexcept;
    bool Safe()const noexcept;
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
class RestoreGuard {
public:
    explicit RestoreGuard(D3D9on12::Device& device):device_(device){}
    ~RestoreGuard();
private:D3D9on12::Device& device_;
};
}

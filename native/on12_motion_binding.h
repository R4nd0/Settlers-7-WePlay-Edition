#pragma once
#include <d3d9.h>
#include <memory>
#include <cstdint>
#include <string>

namespace On12Graphics {
struct MotionShaderBinding {
    // Borrowed from the cache until Shutdown. This is only program ownership;
    // geometry, pose, jitter and reactive proofs remain the caller's job.
    IDirect3DVertexShader9* vertex=nullptr;
    IDirect3DPixelShader9* pixel=nullptr;
    UINT target=0,raster=0,confidence=0,previous_sampler=0;
};
struct MotionBindingStats {std::uint64_t lookups=0,hits=0,misses=0,hashes=0,created_pairs=0,capacity_rejections=0;};
struct MotionShaderPairKey {std::string vertex,pixel;};
class MotionShaderBindings {
public:
    explicit MotionShaderBindings(size_t capacity=512);
    ~MotionShaderBindings();
    MotionShaderBindings(const MotionShaderBindings&)=delete;
    MotionShaderBindings& operator=(const MotionShaderBindings&)=delete;
    HRESULT Initialize(IDirect3DDevice9*,const void* assets,size_t bytes);
    HRESULT Resolve(IDirect3DVertexShader9*,IDirect3DPixelShader9*,const MotionShaderBinding*&);
    HRESULT Shutdown(); // Owner thread, before renderer DLL teardown.
    MotionBindingStats Stats()const;
    MotionShaderPairKey LastMissingPair()const;
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}

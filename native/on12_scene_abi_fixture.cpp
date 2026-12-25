#define CINTERFACE
#include <d3d9.h>
#include <cstddef>
#include <cstdio>
#include "on12_scene_extent.h"
#include "on12_scene_capture.h"
#define SLOT(name,index) static_assert(offsetof(IDirect3DDevice9Vtbl,name)==index*sizeof(void*),"D3D9 " #name " ABI")
SLOT(Present,17);SLOT(Reset,16);SLOT(StretchRect,34);SLOT(ColorFill,35);
SLOT(SetRenderTarget,37);SLOT(GetRenderTarget,38);SLOT(SetDepthStencilSurface,39);SLOT(GetDepthStencilSurface,40);
SLOT(Clear,43);SLOT(SetViewport,47);SLOT(GetViewport,48);SLOT(GetTexture,64);SLOT(SetTexture,65);
SLOT(BeginStateBlock,60);SLOT(EndStateBlock,61);
SLOT(SetScissorRect,75);SLOT(GetScissorRect,76);SLOT(DrawPrimitive,81);SLOT(DrawIndexedPrimitive,82);
SLOT(DrawPrimitiveUP,83);SLOT(DrawIndexedPrimitiveUP,84);SLOT(SetVertexShader,92);SLOT(SetPixelShader,107);
SLOT(SetVertexShaderConstantF,94);SLOT(GetVertexShaderConstantF,95);
SLOT(GetVertexShaderConstantI,97);SLOT(GetVertexShaderConstantB,99);SLOT(GetStreamSource,101);SLOT(GetStreamSourceFreq,103);SLOT(GetIndices,105);
static_assert(offsetof(IDirect3DStateBlock9Vtbl,Capture)==4*sizeof(void*),"StateBlock Capture ABI");
static_assert(offsetof(IDirect3DStateBlock9Vtbl,Apply)==5*sizeof(void*),"StateBlock Apply ABI");
int main(){
    using On12Graphics::SceneExtent;using On12Graphics::ResizeSceneExtent;const SceneExtent basis{1280,720,1920,1080};SceneExtent out;
    if(!ResizeSceneExtent(basis,1920,1080,out)||out.render_width!=1280||out.render_height!=720)return 1;
    if(!ResizeSceneExtent(basis,1600,900,out)||out.render_width!=1056||out.render_height!=594)return 2;
    if(!ResizeSceneExtent(basis,1280,720,out)||out.render_width!=864||out.render_height!=486)return 3;
    if(!ResizeSceneExtent(basis,800,600,out)||out.render_width!=640||out.render_height!=480)return 4;
    if(ResizeSceneExtent(basis,0,1080,out)||ResizeSceneExtent(basis,8192,4320,out)||ResizeSceneExtent(basis,331,127,out))return 5;
    for(const auto extent:{SceneExtent{0,0,1921,1081},SceneExtent{0,0,1366,768}})
        if(!ResizeSceneExtent(basis,extent.output_width,extent.output_height,out)||out.render_width!=extent.output_width||out.render_height!=extent.output_height||out.output_width!=extent.output_width)return 17;
    if(!ResizeSceneExtent({16,16,32,32},64,64,out)||out.render_width!=32||out.render_height!=32)return 6;
    const SceneExtent native{1920,1080,1920,1080};
    for(const auto extent:{SceneExtent{1600,900,1600,900},SceneExtent{800,600,800,600},SceneExtent{1921,1081,1921,1081}}){
        if(!ResizeSceneExtent(native,extent.output_width,extent.output_height,out)||out.render_width!=extent.render_width||out.render_height!=extent.render_height)return 15;
    }
    if(ResizeSceneExtent(native,0,1080,out)||ResizeSceneExtent(native,8192,4320,out)||ResizeSceneExtent({1920,1080,1280,720},800,600,out))return 16;
    On12Graphics::SceneCaptureBurst burst;On12Graphics::SceneCaptureCommand capture;capture.sequence=2;capture.frames=4;capture.warmup=64;
    if(!burst.Arm(capture,1)||burst.Begin(100,1,63)||burst.remaining!=4||burst.Current(100))return 7;
    for(unsigned n=0;n<4;++n){if(!burst.Begin(101+n,1,64+n)||!burst.Current(101+n))return 8;burst.Complete(101+n);burst.Complete(101+n);if(burst.remaining!=3-n)return 9;}
    if(burst.Begin(105,1,100)||burst.Arm(capture,1))return 10;
    ++capture.sequence;if(!burst.Arm(capture,1)||burst.Begin(106,2,100)||burst.remaining)return 11;
    ++capture.sequence;if(!burst.Arm(capture,2)||!burst.Begin(107,2,100)||burst.Begin(108,2,101)||burst.remaining)return 12;
    for(unsigned frames:{0u,1u,5u}){++capture.sequence;capture.frames=frames;if(burst.Arm(capture,2))return 13;}
    capture.frames=4;capture.warmup=257;++capture.sequence;if(burst.Arm(capture,2))return 14;
    std::puts("{\"passed\":true,\"sdk_abi_checks\":32,\"extent_checks\":14,\"native_aa_extents\":true,\"warm_capture_plan\":true,\"synthetic_only\":true}");
}

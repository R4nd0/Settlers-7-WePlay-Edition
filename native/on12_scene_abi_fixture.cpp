#define CINTERFACE
#include <d3d9.h>
#include <cstddef>
#include <cstdio>
#include "on12_scene_extent.h"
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
    if(ResizeSceneExtent(basis,0,1080,out)||ResizeSceneExtent(basis,8192,4320,out)||ResizeSceneExtent(basis,1921,1081,out))return 5;
    if(!ResizeSceneExtent({16,16,32,32},64,64,out)||out.render_width!=32||out.render_height!=32)return 6;
    std::puts("{\"passed\":true,\"sdk_abi_checks\":32,\"extent_checks\":8,\"synthetic_only\":true}");
}

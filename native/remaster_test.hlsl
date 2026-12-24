// Small passes for the graph fixture only.
#include "remaster_common.hlsli"
Texture2D<float> t0:register(t0);Texture2D<float4> c0:register(t0);Texture2D<float4> c1:register(t1);RWTexture2D<float> u0:register(u0);RWTexture2D<float4> out0:register(u0);
[numthreads(8,8,1)] void Accumulate(uint3 id:SV_DispatchThreadID){u0[id.xy]=t0[id.xy]+1;}
[numthreads(8,8,1)] void Show(uint3 id:SV_DispatchThreadID){out0[id.xy]=float4(t0[id.xy].xxx,c1[id.xy].a);}
[numthreads(8,8,1)] void Invert(uint3 id:SV_DispatchThreadID){float4 c=c0[id.xy];out0[id.xy]=float4(1-c.rgb,c.a);}

// Independent raster reference: hardware SV_Position.z vs interpolated clipW.
cbuffer Reference:register(b0){column_major float4x4 ViewProjection;float4 World[3];float DepthScale;float3 Padding;}
struct Vertex{float4 position:SV_Position;float normalized:TEXCOORD0;};
struct Result{float normalized:SV_Target0;float device:SV_Target1;};
// Root constants require literal array accesses; select values after the loads.
Vertex VS(uint id:SV_VertexID){Vertex v;float4 world=id==0?World[0]:id==1?World[1]:World[2];v.position=mul(ViewProjection,world);v.normalized=v.position.w/DepthScale;return v;}
Result PS(Vertex v){Result r;r.normalized=v.normalized;r.device=v.position.z;return r;}

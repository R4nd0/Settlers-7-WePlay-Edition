// The source is S7 clipW/c17.w. Output is device Z and an explicit validity mask.
Texture2D<float> NormalizedDepth:register(t0);
cbuffer Parameters:register(b0){float A;float B;float Scale;float Clear;uint Width;uint Height;uint Flags;uint Reserved;}
struct Vertex{float4 position:SV_Position;};
struct Result{float depth:SV_Target0;float valid:SV_Target1;};
Vertex VS(uint id:SV_VertexID){Vertex v;float2 uv=float2((id<<1)&2,id&2);v.position=float4(uv*float2(2,-2)+float2(-1,1),0,1);return v;}
Result PS(Vertex v){Result result;result.depth=Clear;result.valid=0;
    float normalized=NormalizedDepth.Load(int3(int2(v.position.xy),0));
    if(!isfinite(normalized)||normalized<=0||normalized>=1)return result;
    float distance=normalized*Scale;if(!isfinite(distance)||distance<=0)return result;
    float z=A+B/distance;if(!isfinite(z)||z < -1e-5||z>1.00001)return result;
    result.depth=saturate(z);result.valid=1;return result;
}

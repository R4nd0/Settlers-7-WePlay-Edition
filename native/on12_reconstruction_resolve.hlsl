// Authored preparation/composition, independent of the selected SDK provider.
// Registers have distinct interpretations in the two separately compiled PSs.
#ifdef PREPARE
Texture2D<float> NormalizedDepth:register(t0);
Texture2D<float4> GeometryMotion:register(t1);
Texture2D<float> Reactive:register(t2);
Texture2D<float4> Current:register(t3);
#else
Texture2D<float4> Reconstructed:register(t0);
Texture2D<float4> Current:register(t1);
Texture2D<float> CurrentOnly:register(t2);
#endif
cbuffer Parameters:register(b0){uint SourceWidth;uint SourceHeight;uint OutputWidth;uint OutputHeight;float A;float B;float Scale;float Clear;}
struct Vertex{float4 position:SV_Position;float2 uv:TEXCOORD0;};
Vertex VS(uint id:SV_VertexID){Vertex v;v.uv=float2((id<<1)&2,id&2);v.position=float4(v.uv*float2(2,-2)+float2(-1,1),0,1);return v;}
#ifdef PREPARE
struct Prepared{float depth:SV_Target0;float2 motion:SV_Target1;float reactive:SV_Target2;float current_only:SV_Target3;float4 color:SV_Target4;};
Prepared PreparePS(Vertex v){int2 pixel=int2(v.position.xy);Prepared result;result.depth=Clear;result.motion=0;result.reactive=result.current_only=1;result.color=Current.Load(int3(pixel,0));
    float normalized=NormalizedDepth.Load(int3(pixel,0));bool valid_depth=false;
    if(isfinite(normalized)&&normalized>0&&normalized<1){float distance=normalized*Scale;
        if(isfinite(distance)&&distance>0){float z=A+B/distance;if(isfinite(z)&&z>=-1e-5&&z<=1.00001){result.depth=saturate(z);valid_depth=true;}}}
    float4 motion=GeometryMotion.Load(int3(pixel,0));float reactive=Reactive.Load(int3(pixel,0));
    bool coordinates=valid_depth&&all(isfinite(motion))&&motion.z>0&&motion.w>=0&&motion.w<=1&&all(abs(motion.xy)<=float2(SourceWidth,SourceHeight));
    // Positive expected previous Z retains verified geometry coordinates even
    // when the native material/alpha qualifier has explicitly rejected history.
    if(coordinates)result.motion=motion.xy;
    if(coordinates&&motion.w==1&&isfinite(reactive)&&reactive>=0&&reactive<=1)result.reactive=result.current_only=reactive;
    return result;
}
#else
float4 Cubic(float t){float t2=t*t,t3=t2*t;return float4(-.5*t+t2-.5*t3,1-2.5*t2+1.5*t3,.5*t+2*t2-1.5*t3,-.5*t2+.5*t3);}
float4 SourceColor(float2 uv,out float fallback){
    // CPU reciprocal and multiplication order match the existing spatial pass,
    // including alpha rounding for non-power-of-two scene sizes.
    float2 position=uv/float2(A,B)-.5;int2 base=int2(floor(position));float2 phase=position-floor(position);
    float4 wx=Cubic(phase.x),wy=Cubic(phase.y),color=0,low=3.402823e38,high=-3.402823e38;fallback=0;
    [unroll]for(int y=0;y<4;++y)[unroll]for(int x=0;x<4;++x){int2 p=clamp(base+int2(x-1,y-1),int2(0,0),int2(SourceWidth,SourceHeight)-1);
        float4 value=Current.Load(int3(p,0));float weight=wx[x]*wy[y];color+=value*wx[x]*wy[y];
        if(x>=1&&x<=2&&y>=1&&y<=2){low=min(low,value);high=max(high,value);}
        if(abs(weight)>0)fallback=max(fallback,CurrentOnly.Load(int3(p,0)));}
    return clamp(color,low,high);
}
float4 ComposePS(Vertex v):SV_Target0{float fallback;float4 source=SourceColor(v.uv,fallback);float3 rgb=source.rgb;
    if(fallback<1){float3 reconstructed=Reconstructed.Load(int3(int2(v.position.xy),0)).rgb;
        if(all(isfinite(reconstructed)))rgb=fallback<=0?reconstructed:lerp(reconstructed,source.rgb,fallback);}
    return float4(rgb,source.a);
}
#endif

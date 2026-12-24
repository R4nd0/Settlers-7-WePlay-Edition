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
SamplerState LinearClamp:register(s0);
#endif
cbuffer Parameters:register(b0){uint SourceWidth;uint SourceHeight;uint OutputWidth;uint OutputHeight;float A;float B;float Scale;float Clear;float2 SourceJitter;float2 SourcePerOutput;
#ifdef PREPARE
    // Camera-only motion for static pixels (see on12_temporal_camera.hlsl).
    row_major float4x4 PreviousClipFromXyw;float2 CameraJitter;float2 RasterOrigin;uint CameraEnabled;uint3 CameraReserved;
#endif
}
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
    bool camera=false;float2 camera_motion=0;float camera_previous=0;
    if(CameraEnabled&&valid_depth){float distance=normalized*Scale;float2 current=float2(pixel)-CameraJitter;
        float2 ndc=(current+RasterOrigin)/float2(SourceWidth,SourceHeight)*float2(2,-2)+float2(-1,1);
        float4 clip=mul(PreviousClipFromXyw,float4(ndc*distance,distance,1));
        if(all(isfinite(clip))&&clip.w>0&&clip.z>=0&&clip.z<=clip.w){float2 previous=(clip.xy/clip.w*float2(0.5,-0.5)+0.5)*float2(SourceWidth,SourceHeight)-RasterOrigin;
            camera_motion=previous-current;camera_previous=clip.w;camera=all(isfinite(camera_motion))&&all(abs(camera_motion)<=float2(SourceWidth,SourceHeight));}}
    // Per-draw motion is written only by moving (skinned) draws in camera mode.
    // A later static occluder leaves it stale: its expected previous distance
    // then disagrees with the reprojected surface, and camera motion wins.
    if(camera&&coordinates&&abs(motion.z-camera_previous)>0.05*camera_previous)coordinates=false;
    if(coordinates)result.motion=motion.xy;
    else if(camera)result.motion=camera_motion;
    // Sky and other far-plane pixels have no surface distance. Reproject them
    // as directions at infinity (camera rotation only) instead of marking them
    // current-only: otherwise every silhouette against the sky shows the raw
    // jittered frame and flickers along the ridge line.
    bool sky=false;
    if((CameraEnabled&2)&&!valid_depth&&isfinite(normalized)&&(normalized<=0||normalized>=1)){float2 current=float2(pixel)-CameraJitter;
        float2 ndc=(current+RasterOrigin)/float2(SourceWidth,SourceHeight)*float2(2,-2)+float2(-1,1);
        float4 clip=mul(PreviousClipFromXyw,float4(ndc,1,0));
        if(all(isfinite(clip))&&clip.w>0){float2 previous=(clip.xy/clip.w*float2(0.5,-0.5)+0.5)*float2(SourceWidth,SourceHeight)-RasterOrigin;
            float2 direction_motion=previous-current;if(all(isfinite(direction_motion))&&all(abs(direction_motion)<=float2(SourceWidth,SourceHeight))){result.motion=direction_motion;sky=true;}}}
    if((coordinates&&motion.w==1)||(!coordinates&&camera)||sky){if(isfinite(reactive)&&reactive>=0&&reactive<=1)result.reactive=result.current_only=reactive;}
    return result;
}
#else
float4 Cubic(float t){float t2=t*t,t3=t2*t;return float4(-.5*t+t2-.5*t3,1-2.5*t2+1.5*t3,.5*t+2*t2-1.5*t3,-.5*t2+.5*t3);}
float4 SourceColor(float2 position,out float fallback){
    // CPU reciprocal and multiplication order match the existing spatial pass,
    // including alpha rounding for non-power-of-two scene sizes.
    int2 base=int2(floor(position));float2 phase=position-floor(position);
    float4 wx=Cubic(phase.x),wy=Cubic(phase.y),color=0,low=3.402823e38,high=-3.402823e38;fallback=0;
    [unroll]for(int y=0;y<4;++y)[unroll]for(int x=0;x<4;++x){int2 p=clamp(base+int2(x-1,y-1),int2(0,0),int2(SourceWidth,SourceHeight)-1);
        float4 value=Current.Load(int3(p,0));float weight=wx[x]*wy[y];color+=value*wx[x]*wy[y];
        if(x>=1&&x<=2&&y>=1&&y<=2){low=min(low,value);high=max(high,value);}
        if(abs(weight)>0)fallback=max(fallback,CurrentOnly.Load(int3(p,0)));}
    return clamp(color,low,high);
}
float Luma(float3 color){return dot(color,float3(.299,.587,.114));}
float3 CurrentAntialiasing(float2 uv,float3 center){
    // The authored spatial edge policy, restricted to current-only RGB.
    // Thin peaks/troughs and low-contrast details retain cubic reconstruction.
    float2 inv=float2(A,B);
    float a=Luma(Current.SampleLevel(LinearClamp,uv+float2(-1,-1)*inv,0).rgb),b=Luma(Current.SampleLevel(LinearClamp,uv+float2(1,-1)*inv,0).rgb);
    float c=Luma(Current.SampleLevel(LinearClamp,uv+float2(-1,1)*inv,0).rgb),d=Luma(Current.SampleLevel(LinearClamp,uv+float2(1,1)*inv,0).rgb),m=Luma(center);
    float low=min(m,min(min(a,b),min(c,d))),high=max(m,max(max(a,b),max(c,d)));
    if(high-low<max(.03125,high*.125))return center;
    float north=Luma(Current.SampleLevel(LinearClamp,uv+float2(0,-1)*inv,0).rgb),south=Luma(Current.SampleLevel(LinearClamp,uv+float2(0,1)*inv,0).rgb);
    float west=Luma(Current.SampleLevel(LinearClamp,uv+float2(-1,0)*inv,0).rgb),east=Luma(Current.SampleLevel(LinearClamp,uv+float2(1,0)*inv,0).rgb),thin=max(.03125,high*.0625);
    if((m>north+thin&&m>south+thin)||(m>west+thin&&m>east+thin)||(m+thin<north&&m+thin<south)||(m+thin<west&&m+thin<east))return center;
    float2 direction=float2(-((a+b)-(c+d)),(a+c)-(b+d));float reduce=max((a+b+c+d)*.03125,.0078125);
    direction=clamp(direction/(min(abs(direction.x),abs(direction.y))+reduce),-8,8)*inv;
    float3 narrow=.5*(Current.SampleLevel(LinearClamp,uv-direction/6,0).rgb+Current.SampleLevel(LinearClamp,uv+direction/6,0).rgb);
    float3 wide=.5*narrow+.25*(Current.SampleLevel(LinearClamp,uv-direction*.5,0).rgb+Current.SampleLevel(LinearClamp,uv+direction*.5,0).rgb);
    float value=Luma(wide);return lerp(center,value<low||value>high?narrow:wide,Scale);
}
float4 ComposePS(Vertex v):SV_Target0{
    // Both branches must use the same unjittered presentation grid. The SDK
    // removes jitter itself; only current source color/coverage need this offset.
    precise float2 source_position=v.position.xy*SourcePerOutput-.5;
    source_position+=SourceJitter;
    float2 source_uv=(source_position+.5)*float2(A,B);
    float fallback;float4 source=SourceColor(source_position,fallback);float3 reconstructed=0;
    bool valid=false;{const float4 sdk=Reconstructed.Load(int3(int2(v.position.xy),0));reconstructed=sdk.rgb;valid=all(isfinite(reconstructed));
        // The worker's still view (on12_fsr_still.hlsl) has blended these pixels itself.
        if(sdk.a>=1.5&&valid)fallback=0;valid=valid&&fallback<1;}
    float3 current=source.rgb;if(Scale>0&&(!valid||fallback>0))current=CurrentAntialiasing(source_uv,current);
    float3 rgb=valid?(fallback<=0?reconstructed:lerp(reconstructed,current,fallback)):current;
    return float4(rgb,source.a);
}
#endif

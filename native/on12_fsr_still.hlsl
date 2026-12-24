// Still view with a running jitter (docs/ON12-STATIC-VIEW-STABILITY.md, "Mean over
// whole jitter cycles"). The upscaler keeps getting new sample positions while the
// camera stands, so its picture stays supersampled; the small change from phase to
// phase is taken out here. Change compares the game's picture with the one of the
// same phase one cycle ago, so the jitter itself is no change. Still keeps, per
// output pixel, the mean over whole cycles and shows it; what really changes shows
// the upscaler's own output.
cbuffer Parameters:register(b0){float2 SourcePerOutput;float2 SourceSize;float2 OutputSize;float2 Jitter;
    uint Phases;uint First;     // First: nothing collected yet
    uint Compared;              // the picture of the same phase one cycle ago is comparable
    float Window;               // frames the mean may span while the camera eases out
    float Moves;uint3 Reserved;}// squared motion in render pixels from which an object moves
Texture2D<float4> Game:register(t0);          // render size, the game's picture
RWTexture2D<uint> Ring:register(u0);          // render size, the same phase one cycle ago
RWTexture2D<float> Changed:register(u1);      // render size, change x 8
uint Pack(float3 c){const uint3 v=uint3(round(saturate(c)*1023));return v.r|v.g<<10|v.b<<20;}
float3 Unpack(uint v){return float3(v&1023,(v>>10)&1023,(v>>20)&1023)/1023;}
[numthreads(8,8,1)]
void Change(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=uint2(SourceSize)))return;
    const uint now=Pack(Game.Load(int3(id.xy,0)).rgb);const float3 d=abs(Unpack(now)-Unpack(Ring[id.xy]));
    Ring[id.xy]=now;Changed[id.xy]=Compared?saturate(max(d.r,max(d.g,d.b))*8):0;
}
Texture2D<float4> Fresh:register(t1);         // output size, this frame's upscaled picture
Texture2D<float> Change8:register(t2);        // render size
Texture2D<float2> Motion:register(t3);        // render size, pixels
Texture2D<float4> PreviousMean:register(t4);  // output size: mean of the running cycle, its frames
Texture2D<float4> PreviousShown:register(t5); // output size: mean of the last whole cycle, state / 3
RWTexture2D<float4> Output:register(u2);
RWTexture2D<float4> Mean:register(u3);
RWTexture2D<float4> Shown:register(u4);
// State: 0 no whole cycle yet, 1 the running cycle is blended in, 2 constant.
static const float Low=3./255,High=8./255,Same=1.5/255,Margin=2./255,Leaves=.12;
[numthreads(8,8,1)]
void Still(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=uint2(OutputSize)))return;
    const int2 pixel=int2(id.xy);const float3 fresh=Fresh.Load(int3(pixel,0)).rgb;
    const int2 source=int2(clamp((pixel+.5)*SourcePerOutput+Jitter,0,SourceSize-1));
    // One render pixel around: the upscaler's edges reach that far.
    float change=0,motion=0;float3 low=fresh,high=fresh;
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){
        const int2 near=clamp(source+int2(x,y),0,int2(SourceSize)-1);change=max(change,Change8.Load(int3(near,0))/8);
        const float2 m=Motion.Load(int3(near,0));motion=max(motion,dot(m,m));
        const float3 c=Fresh.Load(int3(clamp(pixel+int2(x,y),0,int2(OutputSize)-1),0)).rgb;low=min(low,c);high=max(high,c);}
    const float4 mean=PreviousMean.Load(int3(pixel,0)),shown=PreviousShown.Load(int3(pixel,0));
    const float cycle=Phases;const bool finite=all(isfinite(fresh));float state=round(shown.a*3),frames=mean.a+1;float3 now=mean.rgb,held=shown.rgb,calm;
    // Leaves in the wind change all the time: half of the jitter goes when the mean, limited
    // to the colours around the pixel, takes part. An object that really moves gets none of it.
    const float3 live=finite?lerp(clamp(now,low,high),fresh,First?1:saturate(max(Leaves,sqrt(motion)*2))):0;
    if(First||change>=High||motion>=Moves||!finite){now=held=calm=live;frames=1;state=0;}
    else if(state<1){
        // First cycle: later frames count more, because the upscaler is still
        // collecting after a jump. Without a comparable picture only the colours
        // around the pixel tell whether the mean still fits.
        now=lerp(now,fresh,max(2/(frames+1),1/max(Window,1)));if(!Compared)now=clamp(now,low-Margin,high+Margin);calm=now;
        frames=min(frames,cycle);if(frames>=cycle&&Window>=cycle){held=now;state=1;frames=0;}
    }else{
        now=lerp(now,fresh,1/frames);calm=state<2?lerp(held,now,frames/cycle):held;
        if(frames>=cycle){const float3 d=abs(now-held);const bool same=max(d.r,max(d.g,d.b))<Same;if(state<2)held=now;state=same?2:1;frames=0;}
    }
    Mean[pixel]=float4(now,frames);Shown[pixel]=float4(held,state/3);
    // No hard line where a slow change (clouds) crosses the limit.
    Output[pixel]=float4(lerp(calm,live,smoothstep(Low,High,change)),1);
}

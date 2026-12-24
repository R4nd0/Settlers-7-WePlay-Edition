// Still view with FSR 3.1 or 2.3 (docs/ON12-ALL-GPUS.md). With a still camera the
// host repeats one jitter phase, and these versions then lose their collected
// sub-pixel detail within a second: the picture turns into the coarse single
// frame. This pass keeps, per pixel, the difference between the upscaler's fine
// picture and the game's picture from the moment of rest and adds it to the
// current picture. Pixels that change, move or are marked as particles show the
// upscaler's output unchanged.
// A pixel that changed after the stop has no fine picture: by the time it is calm
// again the upscaler draws the raster of the scaling into it (the game darkens a
// whole building that way when its highlight ends). Such a picture is held only
// for a while and then fades to the game's own, interpolated: as coarse, but free
// of the raster. The wait keeps content that is never calm for long, like water,
// from swinging between the two. FSR 4 does not lose its detail and needs none of it.
Texture2D<float4> Fresh:register(t0);       // output size, this frame's FSR picture
Texture2D<float4> Game:register(t1);        // render size, the upscaler's colour input
Texture2D<float2> Motion:register(t2);      // render size, pixels
Texture2D<float> Reactive:register(t3);     // render size
Texture2D<float4> PreviousOffset:register(t4);// output size: difference, age in frames
Texture2D<float4> PreviousReference:register(t5);// output size: game picture of that difference
RWTexture2D<float4> Output:register(u0);    // written only, no typed load
RWTexture2D<float4> Offset:register(u1);
RWTexture2D<float4> Reference:register(u2);
SamplerState LinearClamp:register(s0);
cbuffer Parameters:register(b0){float2 SourceInverse;float2 SourcePerOutput;float2 OutputSize;float2 Jitter;uint First;uint CameraMoves;}
static const float Changed=6.0/255,Settle=24,Wait=48,Fade=24,Fine=200;  // Fine: stored at the stop, stays
float3 At(float2 pixel){return Game.SampleLevel(LinearClamp,((pixel+.5)*SourcePerOutput+Jitter)*SourceInverse,0).rgb;}
[numthreads(8,8,1)]
void Rest(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=uint2(OutputSize)))return;
    const int2 pixel=int2(id.xy);const float3 fresh=Fresh.Load(int3(pixel,0)).rgb,game=At(pixel);
    const int2 source=int2(clamp((pixel+.5)*SourcePerOutput+Jitter,0,1/SourceInverse-1));const float2 motion=Motion.Load(int3(source,0));
    const float4 offset=PreviousOffset.Load(int3(pixel,0));const float3 reference=PreviousReference.Load(int3(pixel,0)).rgb;
    float change=0;
    // One render pixel around: the upscaler's edges reach that far.
    if(!First)[unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){
        const int2 near=int2(clamp(floor(pixel+.5+float2(x,y)/SourcePerOutput),0,OutputSize-1));
        const float3 d=abs(At(near)-PreviousReference.Load(int3(near,0)).rgb);change=max(change,max(d.r,max(d.g,d.b)));}
    // While the last of a camera move fades out the upscaler still collects:
    // follow it and take its picture as soon as the pixel stands.
    const bool moving=dot(motion,motion)>=.0004,marked=Reactive.Load(int3(source,0))>=.9||!all(isfinite(fresh));
    const bool still=!First&&!moving&&!marked&&change<Changed;
    const bool scaled=any(SourcePerOutput<1),keep=still&&offset.a>=Settle;
    const float age=marked?0:First||(moving&&CameraMoves)?Fine:moving?Settle:!still?1:offset.a>=Fine?Fine:min(offset.a+1,Settle+Wait+Fade);
    const float3 held=offset.rgb*(scaled&&keep&&age>Settle+Wait&&age<Fine?.8:1);
    Offset[pixel]=float4(keep?held:fresh-game,age);Reference[pixel]=float4(keep?reference:game,1);
    Output[pixel]=float4(keep?max(game+held,0):fresh,1);
}

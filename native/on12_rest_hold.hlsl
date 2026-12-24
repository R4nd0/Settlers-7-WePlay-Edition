// Rest hold: with a still camera the upscaler gets the same picture every frame
// and still changes single edge pixels by a few grey levels. This pass keeps, per
// pixel, the mean difference between its output and the game's own picture and
// adds that to the current picture. Anything that changes the game's picture in
// the neighbourhood (units, water, flags, shadows, smoke), moves, or is marked as
// a particle takes the upscaler's output unchanged at once.
Texture2D<float4> Reconstructed:register(t0); // output size
Texture2D<float4> Current:register(t1);       // render size, the game's picture
Texture2D<float> CurrentOnly:register(t2);    // render size, particles and invalid pixels
Texture2D<float2> Motion:register(t3);        // render size, pixels
Texture2D<float4> PreviousOffset:register(t4);// output size: mean difference, age in frames
Texture2D<float4> Reference:register(t5);     // output size: game picture when the age started
SamplerState LinearClamp:register(s0);
cbuffer Parameters:register(b0){float2 SourceInverse;float2 SourcePerOutput;float2 Jitter;uint Fresh;uint Reserved;}
static const float Changed=6.0/255,Jump=32.0/255,Settle=24,Longest=240;
float4 VS(uint id:SV_VertexID):SV_Position{const float2 uv=float2((id<<1)&2,id&2);return float4(uv*float2(2,-2)+float2(-1,1),0,1);}
struct Result{float4 held:SV_Target0;float4 offset:SV_Target1;float4 reference:SV_Target2;};
float3 Game(float2 position){return Current.SampleLevel(LinearClamp,(position+.5)*SourceInverse,0).rgb;}
Result PS(float4 at:SV_Position){
    const int2 pixel=int2(at.xy);const float2 position=at.xy*SourcePerOutput-.5+Jitter;Result r;
    const float3 fresh=Reconstructed.Load(int3(pixel,0)).rgb,game=Game(position);
    const float4 previous=PreviousOffset.Load(int3(pixel,0));const float3 reference=Reference.Load(int3(pixel,0)).rgb;
    float change=0;
    // One render pixel around: the upscaler's edges reach that far.
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){const float2 reach=float2(x,y)/SourcePerOutput;
        const float2 near=clamp(at.xy+reach,.5,1/(SourceInverse*SourcePerOutput)-.5);
        const float2 centre=floor(near)+.5;const float3 d=abs(Game(centre*SourcePerOutput-.5+Jitter)-Reference.Load(int3(int2(near),0)).rgb);change=max(change,max(d.r,max(d.g,d.b)));}
    const int2 source=int2(clamp(round(position),0,1/SourceInverse-1));
    const float2 motion=Motion.Load(int3(source,0));const float3 jump=abs(fresh-game-previous.rgb);
    const bool keep=!Fresh&&change<Changed&&all(isfinite(fresh))&&CurrentOnly.Load(int3(source,0))<=0&&dot(motion,motion)<.0004
        &&(previous.a<Settle||max(jump.r,max(jump.g,jump.b))<Jump);
    const float age=keep?min(previous.a+1,Longest):0,weight=age<Settle?1:1/(age-Settle+1);
    r.offset=float4(keep?lerp(previous.rgb,fresh-game,weight):fresh-game,age);
    r.reference=float4(keep?reference:game,1);
    r.held=float4(age<Settle?fresh:game+r.offset.rgb,1);return r;
}

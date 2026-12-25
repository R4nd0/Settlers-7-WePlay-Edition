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
    float Moves;                // squared motion in render pixels from which an object moves
    float3 Moving;}             // moving light (cloud shadows): the passes multiplied the picture by 1 - Colour.a * Moving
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
Texture2D<float4> PreviousMean:register(t4);  // output size: mean of the running cycle, its frames (negative: the pixel changes)
Texture2D<float4> PreviousShown:register(t5); // output size: mean of the last whole cycle, state / 3
Texture2D<float> CurrentOnly:register(t6);    // render size, particles and pixels without a history
Texture2D<float4> Colour:register(t7);        // render size, the upscaler's input; alpha: see Moving
Texture2D<float4> PreviousDrift:register(t8); // output size: mean of that alpha in the running cycle, in the two whole ones before
RWTexture2D<float4> Output:register(u2);      // alpha Calmed: the host's own blend of those pixels is done here
RWTexture2D<float4> Mean:register(u3);
RWTexture2D<float4> Shown:register(u4);
RWTexture2D<float4> Drifted:register(u5);
// State: 0 no whole cycle yet, 1 and 2 the running cycle is blended in, 3 constant.
// Moving light is taken out before all this and put back at the end: the picture
// below stays constant, and the light glides in a straight line from the mean of one
// cycle to that of the next, at most one and a half cycles late.
static const float Low=3./255,High=8./255,Drift=1.5/255,Far=6./255,Margin=2./255,Leaves=.2,Other=6./255,Calmed=2;
float4 Cubic(float t){const float t2=t*t,t3=t2*t;return float4(-.5*t+t2-.5*t3,1-2.5*t2+1.5*t3,.5*t+2*t2-1.5*t3,-.5*t2+.5*t3);}
// The game's picture of this frame without jitter, as the host's composition draws it.
float3 Single(float2 position){
    const int2 base=int2(floor(position));const float2 at=position-floor(position);const float4 wx=Cubic(at.x),wy=Cubic(at.y);float3 colour=0,low=1e9,high=-1e9;
    [unroll]for(int y=0;y<4;++y)[unroll]for(int x=0;x<4;++x){const float3 c=Game.Load(int3(clamp(base+int2(x-1,y-1),0,int2(SourceSize)-1),0)).rgb;
        colour+=c*wx[x]*wy[y];if(x>=1&&x<=2&&y>=1&&y<=2){low=min(low,c);high=max(high,c);}}
    return clamp(colour,low,high);
}
// The place this pixel shows, one frame ago: a slow camera moves the picture by hundredths of a pixel a frame, and a mean
// that stays where it was follows late. Cubic, because a mean is moved again and again and would get soft otherwise.
float3 Moved(Texture2D<float4> past,float2 position){
    const int2 base=int2(floor(position));const float2 at=position-floor(position);const float4 wx=Cubic(at.x),wy=Cubic(at.y);float3 colour=0;
    [unroll]for(int y=0;y<4;++y)[unroll]for(int x=0;x<4;++x)colour+=past.Load(int3(clamp(base+int2(x-1,y-1),0,int2(OutputSize)-1),0)).rgb*wx[x]*wy[y];
    return max(colour,0);
}
[numthreads(8,8,1)]
void Still(uint3 id:SV_DispatchThreadID){
    if(any(id.xy>=uint2(OutputSize)))return;
    const int2 pixel=int2(id.xy);float3 fresh=Fresh.Load(int3(pixel,0)).rgb;
    const int2 source=int2(clamp((pixel+.5)*SourcePerOutput+Jitter,0,SourceSize-1));
    // One render pixel around: the upscaler's edges reach that far.
    float change=0,motion=0,only=0;float3 sum=0,square=0,low=1e9,high=-1e9;
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){
        const int2 near=clamp(source+int2(x,y),0,int2(SourceSize)-1);change=max(change,Change8.Load(int3(near,0))/8);
        const float2 m=Motion.Load(int3(near,0));motion=max(motion,dot(m,m));only=max(only,CurrentOnly.Load(int3(near,0)));
        const float3 c=Fresh.Load(int3(clamp(pixel+int2(x,y),0,int2(OutputSize)-1),0)).rgb;sum+=c;square+=c*c;low=min(low,c);high=max(high,c);}
    // These pixels show this frame. Blended in before the mean, their jitter goes with the rest.
    [branch]if(only>0){
        // Fire has no past here: where the picture really changes, FSR 4 draws the raster of the render pixels.
        only=max(only,smoothstep(High,4*High,change));
        // The colours around the exact place. Around the nearest render pixel they jump from one
        // to the next, and the old picture, limited to them, showed that as rows of dots.
        const float2 exact=(pixel+.5)*SourcePerOutput-.5+Jitter;const int2 corner=int2(floor(exact))-1;float weights=0;sum=square=0;
        [unroll]for(int j=0;j<4;++j)[unroll]for(int i=0;i<4;++i){const float2 away=abs(float2(corner+int2(i,j))-exact);const float w=saturate(2-away.x)*saturate(2-away.y);
            const float3 g=Game.Load(int3(clamp(corner+int2(i,j),0,int2(SourceSize)-1),0)).rgb;sum+=g*w;square+=g*g*w;weights+=w;}
        sum*=9/weights;square*=9/weights;
        fresh=all(isfinite(fresh))?lerp(fresh,Single((pixel+.5)*SourcePerOutput-.5+Jitter),only):Single((pixel+.5)*SourcePerOutput-.5+Jitter);}
    const float2 place=(pixel+.5)*SourcePerOutput-.5+Jitter,part2=frac(place);const int2 base=int2(floor(place)),last=int2(SourceSize)-1;float light=0;
    [branch]if(any(Moving>0)){[unroll]for(int k=0;k<4;++k){const int2 o=int2(k&1,k>>1);light+=Colour.Load(int3(clamp(base+o,0,last),0)).a*(o.x?part2.x:1-part2.x)*(o.y?part2.y:1-part2.y);}light*=1-only;}
    const float3 with=1-light*Moving;fresh/=with;sum/=with;low/=with;high/=with;square/=with*with;float4 drifted=PreviousDrift.Load(int3(pixel,0));
    const float4 mean=PreviousMean.Load(int3(pixel,0)),shown=PreviousShown.Load(int3(pixel,0));
    const float cycle=Phases;const bool finite=all(isfinite(fresh));float state=round(shown.a*3),frames=abs(mean.a)+1;float3 now=mean.rgb,held=shown.rgb,calm;
    const float2 way=Motion.Load(int3(source,0));
    [branch]if(!Compared&&!First&&any(way!=0)&&dot(way,way)<4){const float2 past=pixel+way/SourcePerOutput;now=Moved(PreviousMean,past);if(state>0)held=Moved(PreviousShown,past);}
    // Leaves in the wind change all the time: most of their jitter goes when the mean takes
    // part, limited to the spread of the colours around the pixel. Where the mean lies far
    // outside something else has come (units have no motion vectors here): no part, no trail.
    const float3 centre=sum/9,spread=sqrt(max(square/9-centre*centre,0))+Margin,near_mean=clamp(now,centre-spread,centre+spread);
    const float3 o=abs(now-near_mean);const float other=smoothstep(Other,4*Other,max(o.r,max(o.g,o.b)));
    const float part=First?1:saturate(max(max(Leaves,other),sqrt(motion)*2));const float3 live=finite?lerp(near_mean,fresh,part):0;
    // One frame longer: what has just left the pixel must not stay in the mean.
    const bool changes=First||change>=High||motion>=Moves||!finite;
    // The camera leaves a view that stood: its settled mean would go on collecting pictures of other places, and slow
    // far things would smear. What is shown now is only the start of a short mean.
    if(!Compared&&state>0){now=lerp(held,now,state<2?frames/cycle:state<3?.5*frames/cycle:0);drifted=drifted.w;state=0;frames=cycle;}
    if(changes||mean.a<0||(!Compared&&other>.5)){now=held=calm=live;frames=min(2/part-1,cycle-1);if(changes)frames=-frames;state=0;drifted=light;}
    else if(state<1){
        // First cycle: later frames count more, because the upscaler is still
        // collecting after a jump. Without a comparable picture the colours around the
        // pixel tell whether the mean fits.
        const float weight=max(2/(frames+1),1/max(Window,1));now=lerp(now,fresh,weight);drifted=lerp(drifted.x,light,weight);
        // Fine texture is brighter or darker than the spread around it: the colours themselves are the limit there.
        if(!Compared)now=only>0?clamp(now,centre-spread,centre+spread):clamp(now,min(low,centre-spread),max(high,centre+spread));calm=now;
        frames=min(min(frames,2/weight-1),cycle);if(frames>=cycle&&Window>=cycle){held=now;state=1;frames=0;}
    }else{
        // FSR 4 answers equal input with a mean that still wanders by a few levels. So a view
        // that really stands takes one and a half cycles and is then left alone; a slow
        // change of the game's picture (clouds, light) keeps being followed.
        now=lerp(now,fresh,1/frames);calm=lerp(held,now,state<2?frames/cycle:state<3?.5*frames/cycle:0);
        drifted.x=lerp(drifted.x,light,1/frames);drifted.w=lerp(drifted.y,drifted.z,frames/cycle);
        if(frames>=cycle){const float3 d=abs(now-held);const bool follow=change>=Drift||(state>2&&max(d.r,max(d.g,d.b))>=Far);
            if(state<3)held=calm;state=follow?1:min(state+1,3);frames=0;drifted.yz=float2(drifted.z,drifted.x);}
    }
    Mean[pixel]=float4(now,frames);Shown[pixel]=float4(held,state/3);Drifted[pixel]=drifted;
    // No hard line where a slow change (clouds) crosses the limit.
    Output[pixel]=float4(lerp(calm*(1-drifted.w*Moving),live*with,smoothstep(Low,High,change)),Calmed);
}

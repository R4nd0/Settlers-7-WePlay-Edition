// Motion of small movers (people, animals, carts) from the picture itself.
// The game's camera motion is zero on them and per-draw vectors cost the game
// thread over a millisecond; without any vector the generator shows a mover
// twice, half transparent. Three passes at render size, on the GPU only:
// shrink the finished picture, search a displacement for every 8x8 tile that the
// known motion does not explain, then let each pixel choose among its tiles.
// Vectors are render pixels, previous minus current, like the game's motion.
Texture2D<float4> Picture:register(t0);   // finished picture, output size
Texture2D<float4> Current:register(t1);   // shrunk picture of this frame
Texture2D<float4> Previous:register(t2);  // and of the frame before
Texture2D<float2> Known:register(t3);     // motion of the game and the camera
Texture2D<float4> Tiles:register(t4);     // xy vector, z 1 = mover
RWTexture2D<float4> Small:register(u0);
RWTexture2D<float4> TilesOut:register(u1);
RWTexture2D<float2> Motion:register(u2);
SamplerState LinearClamp:register(s0);
cbuffer Parameters:register(b0){float2 Inverse;int2 Size;}
static const int Tile=8;
static const float Still=4.0/255,Gain=.55,Reach=.0004;

float3 Before(float2 at){return Previous.SampleLevel(LinearClamp,(at+.5)*Inverse,0).rgb;}
float3 Now(int2 at){return Current.Load(int3(clamp(at,0,Size-1),0)).rgb;}
float Difference(float3 a,float3 b){return dot(abs(a-b),float3(.3,.5,.2));}

[numthreads(8,8,1)]void Shrink(uint2 at:SV_DispatchThreadID){if(any(int2(at)>=Size))return;Small[at]=float4(saturate(Picture.SampleLevel(LinearClamp,(at+.5)*Inverse,0).rgb),1);}

// Mean difference of a 14 pixel window, every second pixel. The window of this
// frame is packed (the shrunk picture has 8 bits per channel).
uint Pack(float3 c){const uint3 b=uint3(c*255+.5);return b.x|b.y<<8|b.z<<16;}
float3 Unpack(uint v){return float3(v&255,v>>8&255,v>>16&255)/255;}
int2 Sample(uint n){return int2(n%7u,n/7u)*2-6;}
float Window(uint4 now[13],int2 centre,float2 motion){
    float sum=0;[loop]for(uint n=0;n<49;++n)sum+=Difference(Unpack(now[n>>2][n&3]),Before(centre+Sample(n)+motion));return sum/49;}
[numthreads(8,8,1)]void Search(uint2 id:SV_DispatchThreadID){
    const int2 centre=int2(id)*Tile+Tile/2;const float2 known=Known.Load(int3(min(centre,Size-1),0));
    uint4 now[13];[loop]for(uint n=0;n<13;++n)now[n]=uint4(Pack(Now(centre+Sample(n*4))),Pack(Now(centre+Sample(n*4+1))),Pack(Now(centre+Sample(n*4+2))),Pack(Now(centre+Sample(n*4+3))));
    const float still=Window(now,centre,known);
    if(!(still>Still)){TilesOut[id]=0;return;}
    float best=still*Gain;float2 found=0;bool mover=false;
    [loop]for(int y=-8;y<=8;y+=2)[loop]for(int x=-14;x<=14;x+=2){const float cost=Window(now,centre,known+float2(x,y))+Reach*length(float2(x,y));if(cost<best){best=cost;found=float2(x,y);mover=true;}}
    // A coarse step can miss a thin mover: accept a weaker first hit, decide after refining.
    if(!mover){best=still*.8;[loop]for(int v=-8;v<=8;v+=2)[loop]for(int u=-14;u<=14;u+=2){const float cost=Window(now,centre,known+float2(u,v))+Reach*length(float2(u,v));if(cost<best){best=cost;found=float2(u,v);mover=true;}}}
    if(mover)[loop]for(float step=1;step>.2;step*=.5){const float2 from=found;[loop]for(uint k=0;k<9;++k){const float2 to=from+(float2(k%3u,k/3u)-1)*step;const float cost=Window(now,centre,known+to)+Reach*length(to);if(cost<best){best=cost;found=to;}}}
    TilesOut[id]=mover&&best<still*Gain?float4(known+found,1,best):0;
}

float Patch(int2 at,float2 motion){
    float sum=0;[loop]for(int y=-2;y<=2;++y)[loop]for(int x=-2;x<=2;++x)sum+=Difference(Now(at+int2(x,y)),Before(at+int2(x,y)+motion));return sum/25;}
[numthreads(8,8,1)]void Choose(uint2 id:SV_DispatchThreadID){
    const int2 at=int2(id);if(any(at>=Size))return;
    // Known motion is already in the target; only movers are written.
    const int2 tile=at>>3;float2 found=0;bool mover=false,asked=false;float best=0;
    [loop]for(uint n=0;n<9;++n){const float4 t=Tiles.Load(int3(tile+int2(n%3u,n/3u)-1,0));if(t.z<.5)continue;
        if(!asked){asked=true;best=Patch(at,Known.Load(int3(at,0)))*.7;if(best<Still*.5)return;}
        const float cost=Patch(at,t.xy);if(cost<best){best=cost;found=t.xy;mover=true;}}
    if(mover)Motion[id]=found;
}

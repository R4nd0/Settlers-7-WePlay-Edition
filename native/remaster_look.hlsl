// Atmosphere, bounce light and finishing passes. Everything works from depth,
// camera and the finished 8-bit scene, so all lighting terms are estimates.
#include "remaster_common.hlsli"
cbuffer PassConstants:register(b1){
    float4 g_haze;            // display encoded colour, strength
    float4 g_air;             // start, reach, ground height, height falloff (game units)
    float4 g_shaft;           // strength, length in screen heights, sun tint of the haze, open distance
    float4 g_bounce;          // radius, strength, fade start, fade end
    float4 g_finish;          // bloom strength, bloom threshold, local contrast, dither in 1/255
    float4 g_grade;           // contrast, vibrance, split tone, unused
    uint g_use_bloom,g_use_contrast,g_use_grade,g_view;
};
Texture2D<float4> t0:register(t0);Texture2D<float4> t1:register(t1);Texture2D<float4> t2:register(t2);Texture2D<float4> t3:register(t3);
RWTexture2D<float4> u0:register(u0);RWTexture2D<float> f0:register(u0);
static const float3 Luminance=float3(.2126,.7152,.0722);
// Added light on a dark surface. Added in linear light it would push all dark tones
// to one grey, because the display curve is steep there. The brightening is taken
// at no less than a dark grey instead and added to the display colour, so the
// steps between dark tones stay. Bright tones get the plain linear result.
float3 Floor(float3 light){return sqrt(light*light+.05*.05);}
float3 Lift(float3 display,float3 from,float3 to){return display+ToDisplay(to)-ToDisplay(from);}
uint2 SizeOf(Texture2D<float4> t){uint2 s;t.GetDimensions(s.x,s.y);return s;}

// ---- bounce light, half resolution ----
// t0 scene colour -> u0 linear light at half size
[numthreads(8,8,1)] void Light(uint3 id:SV_DispatchThreadID){u0[id.xy]=float4(ToLinear(t0.SampleLevel(g_linear,(id.xy*2+1)*g_size.zw,0).rgb),1);}
// t0 finer light -> u0
[numthreads(8,8,1)] void Shrink(uint3 id:SV_DispatchThreadID){u0[id.xy]=t0.SampleLevel(g_linear,(id.xy*2+1)/float2(SizeOf(t0)),0);}
// t0 half distance, t1 1/8 light, t2 normals, t3 1/4 distance -> u0 light arriving from nearby surfaces
[numthreads(8,8,1)] void Bounce(uint3 id:SV_DispatchThreadID){
    const uint Slices=2,Steps=5;uint2 p=id.xy;float d=t0[p].x;u0[p]=0;if(Sky(d)||d>=g_bounce.w)return;
    uint2 full=min(p*2+uint2(p.y&1,(p.x^p.y)&1),uint2(g_size.xy)-1);  // the pixel Halve picked
    float3 centre=ViewPosition(full,d*.9995),normal=ToView(t2[full].xyz*2-1),view=-normalize(centre);
    float reach=min(g_bounce.x*g_right.w/d,g_size.y*.25);if(reach<3)return;
    float turn=Noise(p,3.1),along=Noise(p,29.7);float3 sum=0;
    [loop]for(uint s=0;s<Slices*2;++s){
        float angle=(s+turn)*3.14159265/Slices;float2 axis;sincos(angle,axis.y,axis.x);float horizon=0;
        [loop]for(uint k=0;k<Steps;++k){
            float t=(k+along)/Steps;t=t*t*reach+2.5;float2 q=round(float2(full)+axis*t);if(any(q<0)||any(q>=g_size.xy))break;
            float2 uv=(q+.5)*g_size.zw;float z=t3.SampleLevel(g_point,uv,0).x;if(Sky(z))continue;
            float3 delta=ViewPosition(q,z)-centre;float length2=dot(delta,delta);float3 way=delta*rsqrt(max(length2,1));
            float height=dot(way,normal);if(height<=horizon)continue;
            float near=saturate(1-length2/(g_bounce.x*g_bounce.x));
            float facing=saturate(.25-dot(ToView(t2[uint2(q)].xyz*2-1),way));
            sum+=t1.SampleLevel(g_linear,uv,0).rgb*((height*height-horizon*horizon)*near*facing);horizon=lerp(horizon,height,near);
        }
    }
    u0[p]=float4(sum/(Slices*2)*(1-smoothstep(g_bounce.z,g_bounce.w,d)),1);
}
// t0 half distance, t1 signal -> u0
void Smooth(uint2 p,int spread){
    float d=t0[p].x;if(Sky(d)){u0[p]=0;return;}
    int2 limit=int2(SizeOf(t0))-1;float inverse=1/d,weight=4;float3 sum=t1[p].rgb*4;
    float2 slope=float2(1/t0[min(int2(p)+int2(1,0),limit)].x-1/t0[max(int2(p)-int2(1,0),0)].x,1/t0[min(int2(p)+int2(0,1),limit)].x-1/t0[max(int2(p)-int2(0,1),0)].x)*.5;
    slope=clamp(slope,-inverse*.02,inverse*.02);
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x)if(x||y){int2 o=int2(x,y)*spread,q=clamp(int2(p)+o,0,limit);
        float w=(x&&y?1:2)*saturate(1-abs(1/t0[q].x-inverse-dot(slope,float2(o)))*d*40);sum+=t1[q].rgb*w;weight+=w;}
    u0[p]=float4(sum/weight,1);
}
[numthreads(8,8,1)] void SmoothA(uint3 id:SV_DispatchThreadID){Smooth(id.xy,1);}
[numthreads(8,8,1)] void SmoothB(uint3 id:SV_DispatchThreadID){Smooth(id.xy,2);}
[numthreads(8,8,1)] void SmoothC(uint3 id:SV_DispatchThreadID){Smooth(id.xy,4);}

// ---- air ----
// Share of haze in front of a surface. The start and reach already follow the
// zoom (see the C++ side), so the ground the player looks at stays clear.
float3 WorldRay(float2 pixel){return ToWorld(float3(g_ray.xy*pixel+g_ray.zw,1));}
float Haze(float distance,float3 ray){
    float slant=length(ray),path=max(distance-g_air.x,0)*slant;
    // Mean density of an exponential layer between the eye end and the surface.
    float a=(g_eye.z+ray.z*g_air.x-g_air.z)/g_air.w,b=(g_eye.z+ray.z*distance-g_air.z)/g_air.w,low=min(a,b),span=max(abs(a-b),1e-3);
    float density=exp(-max(low,0))*(1-exp(-span))/span;
    return 1-exp(-path/g_air.y*lerp(density,1,.35));
}
// Forward scattering towards the sun, 0..1.
float Glow(float3 ray){float c=saturate(dot(normalize(ray),g_sun.xyz)*.5+.5);c*=c;return g_sun.w>0?c*c*c:0;}
// t0 distance, t1 colour -> u0
[numthreads(8,8,1)] void Aerial(uint3 id:SV_DispatchThreadID){
    float4 colour=t1[id.xy];float d=t0[id.xy].x;float3 ray=WorldRay(id.xy);
    float share=Sky(d)?0:Haze(d,ray)*g_haze.w;  // the game's sky is already hazy at the horizon
    [branch]if(share<=0&&g_view!=4){u0[id.xy]=colour;return;}
    float3 light=ToLinear(colour.rgb),air=ToLinear(g_haze.rgb),warm=g_sun.w>0?g_sun_colour.rgb/max(dot(g_sun_colour.rgb,Luminance),.01):1;
    // The map's fog colour, half way to a neutral of the same brightness: the pure
    // colour pulls warm meadows and forests to blue grey.
    air=lerp(air,dot(air,Luminance)*float3(1.04,1,.93),.5);
    // Dark rock and trunks are lifted less, so far mountains keep their drawing.
    share*=lerp(.45,1,smoothstep(0,.3,dot(light,Luminance)));
    air=lerp(air,air*warm*1.05,Glow(ray)*g_shaft.z);
    if(g_view==4){u0[id.xy]=float4(share.xxx,colour.a);return;}
    float3 low=Floor(light);u0[id.xy]=float4(Lift(colour.rgb,low,lerp(low,air,share)),colour.a);
}
// Light shafts: haze lit by the sun, blurred along the projected sun direction.
// The direction needs no sun position on screen, so it stays continuous when
// the sun is outside the picture or behind the camera (where it fades out).
// t0 1/4 distance -> u0 open air at quarter size
[numthreads(8,8,1)] void Open(uint3 id:SV_DispatchThreadID){float d=t0[id.xy].x;u0[id.xy]=smoothstep(.35,1,d/g_shaft.w);}
float2 SunStep(float2 pixel,out float room){
    float3 s=ToView(g_sun.xyz);float2 r=g_ray.xy*pixel+g_ray.zw,way=(s.xy-r*s.z)/g_ray.xy;float size=length(way);
    room=s.z>1e-3?size/s.z:1e9;return size>1e-4?way/size:0;
}
float4 Along(uint2 p,float scale){
    float2 pixel=(p+.5)*4-.5;float room;float2 way=SunStep(pixel,room);float reach=min(g_shaft.y*g_size.y*scale,room);
    float sum=0,weight=0;[unroll]for(uint k=0;k<12;++k){float t=(k+.5)/12,w=1-t*.6;sum+=t0.SampleLevel(g_linear,(pixel+.5+way*reach*t)*g_size.zw,0).x*w;weight+=w;}
    return sum/weight;
}
[numthreads(8,8,1)] void ShaftNear(uint3 id:SV_DispatchThreadID){u0[id.xy]=Along(id.xy,1./12);}
[numthreads(8,8,1)] void ShaftFar(uint3 id:SV_DispatchThreadID){u0[id.xy]=Along(id.xy,1);}
// t0 distance, t1 shafts, t2 colour -> u0
[numthreads(8,8,1)] void Shafts(uint3 id:SV_DispatchThreadID){
    float4 colour=t2[id.xy];float3 ray=WorldRay(id.xy);float d=t0[id.xy].x;
    // The sky is lit already: the more, the less is added. Surfaces get more with
    // the distance, as there is more lit air in front of them.
    float reach=Sky(d)?.35*(1-smoothstep(.45,.8,dot(colour.rgb,Luminance))):lerp(.25,.8,1-exp(-d/(g_shaft.w*2)));
    float beam=t1.SampleLevel(g_linear,(id.xy+.5)*g_size.zw,0).x*Glow(ray)*g_shaft.x*reach;
    if(g_view==5){u0[id.xy]=float4(beam.xxx,colour.a);return;}
    [branch]if(beam<=0){u0[id.xy]=colour;return;}  // the normal view, sun behind the camera
    float3 low=Floor(ToLinear(colour.rgb)),sun=g_sun_colour.rgb/max(dot(g_sun_colour.rgb,Luminance),.01);
    u0[id.xy]=float4(Lift(colour.rgb,low,low+(1-saturate(low))*sun*beam*.35),colour.a);
}

// ---- valley fog and cloud shadows ----
cbuffer AirConstants:register(b1){
    float4 g_fog;             // display encoded colour, strength
    float4 g_low;             // radius of the surroundings, depth where fog starts, further depth to full fog, highest share
    float4 g_cloud;           // strength, size of a cloud, drift x, drift y (game units)
    float4 g_cloud2;          // share of the ground in shade, lift of the open rest, height of the tree cut, far fade
    uint g_air_mask,g_air_view,g_air_unused0,g_air_unused1;
};
Texture2D<float> h0:register(t0);Texture2D<float> h1:register(t1);Texture2D<float> h2:register(t2);
int2 SizeH(Texture2D<float> t){uint2 s;t.GetDimensions(s.x,s.y);return int2(s);}
float WorldHeight(float2 pixel,float d){return g_eye.z+(WorldRay(pixel).z)*d;}
// t0 1/8 distance -> f0 height of the ground at 1/8 size: the lowest of the
// neighbours, so trees, roofs and people do not count as land.
[numthreads(8,8,1)] void Land(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy,limit=SizeH(h0)-1;float d=h0[p];if(Sky(d)){f0[p]=1e9;return;}
    float low=WorldHeight(p*8+4,d);const float centre=low;
    [unroll]for(int y=-2;y<=2;++y)[unroll]for(int x=-2;x<=2;++x)if(x||y){int2 q=clamp(p+int2(x,y),0,limit);float z=h0[q];
        if(!Sky(z)&&abs(z-d)<d*.12)low=min(low,WorldHeight(q*8+4,z));}
    f0[p]=max(low,centre-g_cloud2.z);
}
// The land seen so far, on a square grid of the world that wraps around: height and
// how sure it is. A valley is a property of the place then: it does not matter which
// part of it is in the picture, and the fog does not change with the camera.
static const int Grid=512;
RWTexture2D<uint> m0:register(u0);RWTexture2D<float2> g0:register(u0);
Texture2D<uint> marks:register(t0);Texture2D<float2> kept:register(t1);Texture2D<float2> land0:register(t0);
int2 Wrap(int2 cell){return cell&(Grid-1);}
float Cell(){return g_low.x/18;}
[numthreads(8,8,1)] void ClearMarks(uint3 id:SV_DispatchThreadID){m0[id.xy]=0xffffffffu;}
// t0 1/8 distance, t1 land -> m0 lowest height seen in every cell, in whole units
[numthreads(8,8,1)] void MarkLand(uint3 id:SV_DispatchThreadID){
    float d=h0[id.xy],z=h1[id.xy];if(Sky(d)||z>1e8)return;float2 way=WorldRay(id.xy*8+4).xy*d;
    if(dot(way,way)>pow(Cell()*Grid*.45,2))return;uint unused;InterlockedMin(m0[Wrap(int2(floor((g_eye.xy+way)/Cell())))],uint(clamp(z+1e6,0,4e6)),unused);
}
// t0 marks, t1 land of the frame before -> g0. Lower ground is believed quickly and
// higher slowly, so a passing cart or a new tree does not move the fog. New land fades
// in, except when there is no memory at all; cell 0 tells that.
[numthreads(8,8,1)] void KeepLand(uint3 id:SV_DispatchThreadID){
    float2 old=kept[id.xy];uint mark=marks[id.xy];bool fresh=kept[uint2(0,0)].y<=0;
    if(mark!=0xffffffffu){float z=float(mark)-1e6;bool other=old.y<=0||abs(z-old.x)>g_low.x*.5;old=other?float2(z,fresh?1:.05):float2(lerp(old.x,z,z<old.x?.3:.03),min(old.y+.05,1));}
    if(all(id.xy==0))old.y=max(old.y,1e-4);g0[id.xy]=old;
}
float2 LandAt(float2 cell){
    int2 i=int2(floor(cell));float2 f=cell-i;float sum=0,weight=0,sure=0;
    [unroll]for(int y=0;y<2;++y)[unroll]for(int x=0;x<2;++x){float2 v=land0[Wrap(i+int2(x,y))];float w=(x?f.x:1-f.x)*(y?f.y:1-f.y);sure+=w*v.y;w*=v.y>.01;sum+=v.x*w;weight+=w;}
    return weight>0?float2(sum/weight,sure):0;
}
// t0 land -> g0 how deep the land lies between higher ground, height of the land.
// Eight ways, each paired with the opposite one: only the lower of the two rises
// counts, so a plain below a cliff is no valley. Unknown land counts as open.
[numthreads(8,8,1)] void Hollow(uint3 id:SV_DispatchThreadID){
    float2 at=land0[id.xy];if(at.y<=.01){g0[id.xy]=float2(0,1e9);return;}float rise[16];
    [unroll]for(uint k=0;k<16;++k){rise[k]=0;float2 way;sincos(k*.39269908,way.y,way.x);
        [unroll]for(uint r=0;r<3;++r){float2 z=LandAt(id.xy+way*18*(.35+r*.325));rise[k]=max(rise[k],clamp(z.x-at.x,0,g_low.z*2)*z.y);}}
    float sum=0,most=0;[unroll]for(uint n=0;n<8;++n){float low=min(rise[n],rise[n+8]);sum+=low;most=max(most,low);}
    g0[id.xy]=float2(lerp(sum/8,most,.5)*at.y,at.x);
}
// t0 hollow -> g0 smooth, with small holes closed
[numthreads(8,8,1)] void SoftHollow(uint3 id:SV_DispatchThreadID){
    float2 sum=0;float weight=0;[unroll]for(int y=-2;y<=2;++y)[unroll]for(int x=-2;x<=2;++x){float2 v=land0[Wrap(int2(id.xy)+int2(x,y))];float w=(3-abs(x))*(3-abs(y))*(v.y<1e8);sum+=v*w;weight+=w;}
    g0[id.xy]=weight>0?sum/weight:float2(0,1e9);
}
// t0 hollow and land, t1 distance, t2 colour -> u0
[numthreads(8,8,1)] void ValleyFog(uint3 id:SV_DispatchThreadID){
    float4 colour=t2[id.xy];float d=h1[id.xy];u0[id.xy]=g_air_view==10?float4(0,0,0,colour.a):colour;if(Sky(d))return;
    float3 ray=WorldRay(id.xy),at=g_eye.xyz+ray*d;float2 cell=at.xy/Cell()-.5;int2 base=int2(floor(cell));float2 f=cell-base;f=f*f*(3-2*f);float2 sum=0;float weight=0;
    [unroll]for(int y=0;y<2;++y)[unroll]for(int x=0;x<2;++x){float2 v=land0[Wrap(base+int2(x,y))];float w=(x?f.x:1-f.x)*(y?f.y:1-f.y)*(v.y<1e8);sum+=v*w;weight+=w;}
    if(weight<=.01)return;sum/=weight;float far_=Cell()*Grid*.45,fade=1-smoothstep(.8,1,length(ray.xy)*d/far_);
    // Depth of this very point below the surroundings: what stands up rises out of the fog.
    float below=sum.x-max(at.z-sum.y,0)-g_low.y;
    // Seen from above there is less fog in front of the ground than along a valley.
    float share=smoothstep(0,1,below/g_low.z)*g_low.w*g_fog.w*fade*clamp(.5/max(-normalize(ray).z,.1),.65,1.25);
    if(g_air_view==10){u0[id.xy]=float4(share.xxx,colour.a);return;}if(share<=0)return;
    float3 light=ToLinear(colour.rgb),air=ToLinear(g_fog.rgb),warm=g_sun.w>0?g_sun_colour.rgb/max(dot(g_sun_colour.rgb,Luminance),.01):1;
    air=lerp(air,dot(air,Luminance)*float3(1.04,1,.93),.5);air=lerp(air,air*warm,.35);
    float3 low=Floor(light);u0[id.xy]=float4(Lift(colour.rgb,low,lerp(low,air,share)),colour.a);
}
float Lattice(int2 p){uint n=uint(p.x)*1597334677u^uint(p.y)*3812015801u;n=(n^(n>>15))*2246822519u;return float((n^(n>>13))&65535u)/65535.;}
float Value(float2 p){int2 i=int2(floor(p));float2 f=p-i;f=f*f*f*(f*(f*6-15)+10);return lerp(lerp(Lattice(i),Lattice(i+int2(1,0)),f.x),lerp(Lattice(i+int2(0,1)),Lattice(i+int2(1,1)),f.x),f.y);}
// Shadows of clouds: a soft pattern fixed to the land along the direction of the
// sun. Only direct light changes, so what is in shade already stays as it is.
// t0 distance, t1 colour -> u0
[numthreads(8,8,1)] void CloudShadows(uint3 id:SV_DispatchThreadID){
    float4 colour=t1[id.xy];float d=h0[id.xy];u0[id.xy]=colour;if(Sky(d)||g_sun.z<.12)return;
    float3 at=g_eye.xyz+WorldRay(id.xy)*d;float2 q=(at.xy-g_sun.xy/g_sun.z*at.z-g_cloud.zw)/g_cloud.y;
    float n=Value(q)*.58+Value(q*2.03+17.3)*.28+Value(q*4.1-5.1)*.14;
    // The sum of the three has mean .5 and a spread of about .15.
    float cloud=smoothstep(-.07,.07,n-(.5+(.5-g_cloud2.x)*.42)),fade=1-smoothstep(g_cloud2.w*.5,g_cloud2.w,d);
    if(g_air_view==11){u0[id.xy]=float4(cloud.xxx,colour.a);return;}
    float direct=(g_air_mask?saturate(colour.a):1)*fade*smoothstep(.12,.3,g_sun.z);
    float3 k=lerp(1,lerp((1+g_cloud2.y).xxx,1-g_cloud.x*float3(1.12,1.0,.72),cloud),direct),c=colour.rgb;
    c=lerp(c*k,c*k/(1+c*(k-1)),step(1,k));u0[id.xy]=float4(c,colour.a);
}

// ---- finish ----
// t0 colour -> u0 light above the threshold at half size (13 taps, weighted against single bright pixels)
float3 Bright(float2 uv){float3 c=ToLinear(t0.SampleLevel(g_linear,uv,0).rgb);float top=max(c.r,max(c.g,c.b)),over=saturate((top-g_finish.y)/(1-g_finish.y));return c*over*over;}
[numthreads(8,8,1)] void Highlights(uint3 id:SV_DispatchThreadID){
    float2 uv=(id.xy*2+1)*g_size.zw;float3 sum=0;float weight=0;
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){float3 c=Bright(uv+float2(x,y)*2*g_size.zw);float w=(2-abs(x))*(2-abs(y))/(1+4*dot(c,Luminance));sum+=c*w;weight+=w;}
    u0[id.xy]=float4(sum/weight,1);
}
[numthreads(8,8,1)] void BloomDown(uint3 id:SV_DispatchThreadID){
    float2 texel=1/float2(SizeOf(t0)),uv=(id.xy*2+1)*texel;
    u0[id.xy]=(t0.SampleLevel(g_linear,uv,0)*4+t0.SampleLevel(g_linear,uv+texel*float2(-1,-1),0)+t0.SampleLevel(g_linear,uv+texel*float2(1,-1),0)+t0.SampleLevel(g_linear,uv+texel*float2(-1,1),0)+t0.SampleLevel(g_linear,uv+texel,0))/8;
}
// t0 coarser result, t1 this level -> u0
[numthreads(8,8,1)] void BloomUp(uint3 id:SV_DispatchThreadID){
    float2 texel=1/float2(SizeOf(t0)),uv=(id.xy+.5)/float2(SizeOf(t1));float4 wide=0;
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x)wide+=t0.SampleLevel(g_linear,uv+float2(x,y)*texel,0)*((2-abs(x))*(2-abs(y))/16.);
    u0[id.xy]=lerp(t1[id.xy],wide,.6);
}
float Tone(float3 display){return log2(dot(display,Luminance)+.04);}
// t0 colour -> f0 tone at quarter size
[numthreads(8,8,1)] void ToneMap(uint3 id:SV_DispatchThreadID){
    float2 uv=(id.xy*4+2)*g_size.zw;f0[id.xy]=Tone((t0.SampleLevel(g_linear,uv+float2(-1,-1)*g_size.zw,0).rgb+t0.SampleLevel(g_linear,uv+float2(1,-1)*g_size.zw,0).rgb+t0.SampleLevel(g_linear,uv+float2(-1,1)*g_size.zw,0).rgb+t0.SampleLevel(g_linear,uv+float2(1,1)*g_size.zw,0).rgb)/4);
}
void Base(int2 p,int spread){
    int2 limit=int2(SizeOf(t0))-1;float centre=t0[p].x,sum=0,weight=0;
    [unroll]for(int y=-2;y<=2;++y)[unroll]for(int x=-2;x<=2;++x){float v=t0[clamp(p+int2(x,y)*spread,0,limit)].x,e=(v-centre)*1.1,w=exp(-.35*(x*x+y*y)-e*e);sum+=v*w;weight+=w;}
    f0[p]=sum/weight;
}
[numthreads(8,8,1)] void BaseA(uint3 id:SV_DispatchThreadID){Base(id.xy,1);}
[numthreads(8,8,1)] void BaseB(uint3 id:SV_DispatchThreadID){Base(id.xy,2);}
[numthreads(8,8,1)] void BaseC(uint3 id:SV_DispatchThreadID){Base(id.xy,4);}
// t0 colour, t1 bloom, t2 base tone, t3 tone -> u0
[numthreads(8,8,1)] void Finish(uint3 id:SV_DispatchThreadID){
    float2 uv=(id.xy+.5)*g_size.zw;float4 source=t0[id.xy];float3 c=saturate(source.rgb);
    const float tone=t2.SampleLevel(g_linear,uv,0).x,base=saturate(exp2(tone)-.04);  // brightness of the surroundings
    if(g_use_contrast){
        // Structure of several pixels only: raising single-pixel detail would also
        // raise the flicker of leaves and grass (measured).
        float detail=t3.SampleLevel(g_linear,uv,0).x-tone;
        // Large steps are silhouettes: leave them alone, otherwise they get halos.
        float gain=g_finish.z*detail/(1+detail*detail*1.5);
        c*=exp2(gain*(gain>0?1-smoothstep(.55,1,dot(c,Luminance)):smoothstep(.03,.3,dot(c,Luminance))));
    }
    if(g_use_bloom){
        // No glow on what is bright over a large area, read from the smooth base: a
        // bright sky keeps its clouds, and the limit itself draws no edge.
        float3 b=t1.SampleLevel(g_linear,uv,0).rgb*g_finish.x*(1-smoothstep(.55,.85,base)),low=Floor(ToLinear(c));c=Lift(c,low,low+b*(1-saturate(low)));
    }
    if(g_use_grade){
        c=saturate(c);
        // The curve is read at the smooth brightness of the surroundings: as a curve
        // per pixel it would raise single-pixel contrast, and with it the flicker.
        float y=base;
        // Contrast around the brightness of sunlit meadows, which therefore stay as
        // painted. Below, half as much and none near black: shaded walls keep detail.
        const float Pivot=.42;float up=1-(1-Pivot)*pow(saturate((1-y)/(1-Pivot)),1+g_grade.x),down=Pivot*pow(max(y,1e-4)/Pivot,1+g_grade.x*.5);
        // Large bright areas (sky, sunlit snow) are full already: more would only clip.
        float room=1-smoothstep(.65,.9,y);
        float wanted=y>Pivot?lerp(y,up,room):lerp(y,down,smoothstep(.05,.25,y));c=saturate(c*(wanted/max(y,1e-4)));
        float top=max(c.r,max(c.g,c.b)),low=min(c.r,min(c.g,c.b)),chroma=top>0?(top-low)/top:0;
        c=lerp(dot(c,Luminance).xxx,c,1+g_grade.y*(1-chroma)*room);
        // Warm light, cool shade on stone, plaster and snow only: on saturated grass
        // the same tint turns green into olive. Brightness stays.
        float3 tint=lerp(float3(.93,.99,1.10),float3(1.03,1.0,.95),smoothstep(.1,.7,wanted));tint/=dot(tint,Luminance);
        c*=lerp(1,tint,g_grade.z*saturate(1-chroma*1.6)*room);
    }
    float noise=(Noise(id.xy,0)+Noise(id.xy,71.3)-1)*g_finish.w/255;  // triangular, against banding of the 8-bit source
    u0[id.xy]=float4(saturate(c+noise),source.a);
}

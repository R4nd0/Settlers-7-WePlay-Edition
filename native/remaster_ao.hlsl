// Horizon-based ambient occlusion and contact shadows from depth only.
// Own implementation of the published method: Jimenez, Wu, Pesce, Jarabo,
// "Practical Realtime Strategies for Accurate Indirect Occlusion" (2016).
#include "remaster_common.hlsli"
cbuffer PassConstants:register(b1){
    float g_radius,g_max_pixels,g_strength,g_fade_start; // units, pixels, 0..1, units
    float g_fade_end,g_contact_length,g_contact_thickness,g_contact_strength;
    uint g_use_occlusion,g_use_contact,g_view,g_pad;     // view: 0 image, 1 occlusion, 2 contact, 3 normals
};
Texture2D<float> t0:register(t0);Texture2D<float> t1:register(t1);Texture2D<float> t2:register(t2);Texture2D<float> t3:register(t3);
Texture2D<float4> t4:register(t4);Texture2D<float4> t5:register(t5);
RWTexture2D<float> u0:register(u0);RWTexture2D<float> u1:register(u1);RWTexture2D<float> u2:register(u2);RWTexture2D<float> u3:register(u3);
RWTexture2D<float4> c0:register(u0);
static const float Pi=3.14159265;

// t0 device depth -> u0 distance
[numthreads(8,8,1)] void Linearize(uint3 id:SV_DispatchThreadID){u0[id.xy]=ViewDistance(t0[id.xy]);}

// t0 finer distance -> u0 half-size distance. A rotated pick keeps real surfaces
// instead of averaging a foreground edge with the background.
[numthreads(8,8,1)] void Halve(uint3 id:SV_DispatchThreadID){
    uint2 size;t0.GetDimensions(size.x,size.y);uint2 offset=uint2(id.y&1,(id.x^id.y)&1);
    u0[id.xy]=t0[min(id.xy*2+offset,size-1)];
}

// t0 distance -> c0 world normal (xyz*.5+.5). 1/distance is linear in screen
// space on a plane, so the neighbour that continues its own plane is chosen.
float3 Side(int2 p,float centre,int2 step,int2 limit,out float error){
    int2 a=clamp(p+step,0,limit),b=clamp(p+2*step,0,limit);float da=t0[a],db=t0[b];
    error=abs(2/da-1/db-1/centre);if(any(a!=p+step)||any(b!=p+2*step))error=1e9;return ViewPosition(a,da);
}
[numthreads(8,8,1)] void Normals(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy,limit=int2(g_size.xy)-1;float d=t0[p];if(Sky(d)){c0[p]=float4(.5-.5*g_forward.xyz,0);return;}
    float3 centre=ViewPosition(p,d);float el,er,eu,ed;
    float3 l=Side(p,d,int2(-1,0),limit,el),r=Side(p,d,int2(1,0),limit,er),u=Side(p,d,int2(0,-1),limit,eu),n=Side(p,d,int2(0,1),limit,ed);
    float3 dx=er<el?r-centre:centre-l,dy=eu<ed?u-centre:centre-n;
    float3 normal=cross(dy,dx);float size=dot(normal,normal);normal=size>0?normal/sqrt(size):-normalize(centre);
    if(dot(normal,centre)>0)normal=-normal;
    c0[p]=float4(ToWorld(normal)*.5+.5,1);
}

// t0..t3 distance full, 1/2, 1/4, 1/8; t4 normals -> u0 visibility
float DistanceAt(float2 pixel,float reach){
    float2 uv=(pixel+.5)*g_size.zw;
    float d;[branch]if(reach<8)d=t0.SampleLevel(g_point,uv,0);else [branch]if(reach<20)d=t1.SampleLevel(g_point,uv,0);
    else [branch]if(reach<48)d=t2.SampleLevel(g_point,uv,0);else d=t3.SampleLevel(g_point,uv,0);
    return d;
}
float Horizon(float cosine,float start,float3 centre,float3 view,float2 pixel,float reach){
    float3 delta=ViewPosition(pixel,DistanceAt(pixel,reach))-centre;float length2=dot(delta,delta),inverse=rsqrt(max(length2,1e-6));
    return max(cosine,lerp(start,dot(delta,view)*inverse,saturate(2-2*length2*inverse/g_radius)));
}
[numthreads(8,8,1)] void Occlusion(uint3 id:SV_DispatchThreadID){
    const uint Slices=2,Steps=4;uint2 p=id.xy;float d=t0[p];if(Sky(d)||d>=g_fade_end){u0[p]=1;return;}
    float3 centre=ViewPosition(p,d*.9995),view=-normalize(centre),normal=ToView(t4[p].xyz*2-1);
    float reach=min(g_radius*g_right.w/d,g_max_pixels);if(reach<1.5){u0[p]=1;return;}
    float turn=Noise(p,0),along=Noise(p,47.13),visible=0;
    [loop]for(uint s=0;s<Slices;++s){
        float phi=(s+turn)*Pi/Slices;float2 axis2;sincos(phi,axis2.y,axis2.x);float3 direction=float3(axis2,0);
        float3 ortho=direction-dot(direction,view)*view,axis=normalize(cross(ortho,view)),projected=normal-axis*dot(normal,axis);
        float size=max(length(projected),1e-4),cosn=saturate(dot(projected,view)/size),n=(dot(ortho,projected)<0?-1:1)*acos(cosn);
        float start0=cos(n+Pi/2),start1=cos(n-Pi/2),h0=start0,h1=start1;
        [loop]for(uint k=0;k<Steps;++k){
            float t=(k+along)/Steps;t=t*t*reach+1.3;float2 offset=round(float2(axis2.x,-axis2.y)*t);
            h0=Horizon(h0,start0,centre,view,float2(p)+offset,t);h1=Horizon(h1,start1,centre,view,float2(p)-offset,t);
        }
        float a0=-acos(clamp(h1,-1,1)),a1=acos(clamp(h0,-1,1));
        visible+=size*(cosn*2+2*(a0+a1)*sin(n)-cos(2*a0-n)-cos(2*a1-n))*.25;
    }
    visible=saturate(visible/Slices);u0[p]=lerp(visible,1,smoothstep(g_fade_start,g_fade_end,d));
}

// t0 distance, t4 normals -> u0 light visibility along the sun direction
[numthreads(8,8,1)] void Contact(uint3 id:SV_DispatchThreadID){
    const uint Steps=12;uint2 p=id.xy;float d=t0[p];u0[p]=1;if(Sky(d)||d>=g_fade_end)return;
    float3 normal=ToView(t4[p].xyz*2-1),sun=ToView(g_sun.xyz);float facing=dot(normal,sun);if(facing<=0)return; // already unlit in the game
    float reach=min(g_contact_length,g_max_pixels*2*d/g_right.w);
    float3 start=ViewPosition(p,d)+normal*d*(.0006+.0012*(1-facing)),end=start+sun*reach;
    if(end.z<d*.05)return;
    float noise=Noise(p,17.7),hit=0;
    [loop]for(uint k=0;k<Steps;++k){
        float t=(k+noise+.2)/Steps;float3 ray=start+sun*reach*t;float2 q=round(PixelOf(ray));
        if(any(q<0)||any(q>=g_size.xy))break;if(all(q==float2(p)))continue;
        float behind=ray.z-t0[uint2(q)];
        if(behind>d*.0004&&behind<g_contact_thickness){hit=1-t*t;break;}
    }
    u0[p]=1-hit*saturate(facing*8)*(1-smoothstep(g_fade_start,g_fade_end,d));
}

// t0 distance, t1 signal -> u0. One edge-aware filter, run with two footprints.
void Denoise(uint2 p,int spread){
    float d=t0[p];if(Sky(d)){u0[p]=1;return;}
    int2 limit=int2(g_size.xy)-1;float inverse=1/d,sum=t1[p]*4,weight=4;
    // Expected change of 1/distance per pixel from the flatter side of each axis.
    float2 slope=float2(1/t0[min(int2(p)+int2(1,0),limit)]-inverse,1/t0[min(int2(p)+int2(0,1),limit)]-inverse);
    float2 other=float2(inverse-1/t0[max(int2(p)-int2(1,0),0)],inverse-1/t0[max(int2(p)-int2(0,1),0)]);
    slope=float2(abs(slope.x)<abs(other.x)?slope.x:other.x,abs(slope.y)<abs(other.y)?slope.y:other.y);
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){if(x||y){
        int2 o=int2(x,y)*spread,q=clamp(int2(p)+o,0,limit);float error=abs(1/t0[q]-inverse-dot(slope,float2(o)))*d;
        float w=(x&&y?1:2)*saturate(1-error*120);sum+=t1[q]*w;weight+=w;}}
    u0[p]=sum/weight;
}
[numthreads(8,8,1)] void DenoiseNear(uint3 id:SV_DispatchThreadID){Denoise(id.xy,1);}
[numthreads(8,8,1)] void DenoiseFar(uint3 id:SV_DispatchThreadID){Denoise(id.xy,2);}

// t0 distance, t1 occlusion, t2 contact, t3 reactive, t4 normals, t5 scene colour -> c0
[numthreads(8,8,1)] void Apply(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float4 colour=t5[p];float d=t0[p];
    float occlusion=g_use_occlusion?t1[p]:1,contact=g_use_contact?t2[p]:1;
    if(g_view){c0[p]=float4(g_view==1?occlusion.xxx:g_view==2?contact.xxx:t4[p].xyz,colour.a);return;}
    if(Sky(d)||(occlusion>=1&&contact>=1)){c0[p]=colour;return;}
    // Water, particles and other blended pixels do not own the depth below them.
    float solid=1-saturate(t3[p]);
    float3 light=ToLinear(colour.rgb);
    // Multiple bounces keep bright surfaces lighter (polynomial fit of the paper).
    float3 albedo=saturate(light*1.5),a=2.0404*albedo-.3324,b=-4.7951*albedo+.6417,c=2.7552*albedo+.6903;
    float3 bounced=max(occlusion.xxx,((occlusion*a+b)*occlusion+c)*occlusion);
    // The composite already holds direct light: occlude bright (sunlit) pixels less.
    float ambient=1-.5*saturate(dot(light,float3(.2126,.7152,.0722))*2);
    light*=lerp(1,bounced,g_strength*ambient*solid);
    light*=lerp(1,contact,g_contact_strength*solid);
    c0[p]=float4(ToDisplay(light),colour.a);
}

// Horizon-based ambient occlusion and contact shadows from depth only.
// Own implementation of the published method: Jimenez, Wu, Pesce, Jarabo,
// "Practical Realtime Strategies for Accurate Indirect Occlusion" (2016).
#include "remaster_common.hlsli"
cbuffer PassConstants:register(b1){
    float g_radius,g_max_pixels,g_strength,g_fade_start; // units, pixels, 0..1, units
    float g_fade_end,g_contact_length,g_contact_thickness,g_contact_strength;
    float g_power,g_bounce_strength,g_foliage,g_clearance; // exponent, 0..1, share removed in tree crowns, height that never shades
    uint g_use_occlusion,g_use_contact,g_use_bounce,g_view; // view: 0 image, 1 occlusion, 2 contact, 3 normals, 6 bounce, 7 crowns
};
Texture2D<float> t0:register(t0);Texture2D<float> t1:register(t1);Texture2D<float> t2:register(t2);Texture2D<float> t3:register(t3);
Texture2D<float4> t4:register(t4);Texture2D<float4> t5:register(t5);Texture2D<float4> t6:register(t6);Texture2D<float> t7:register(t7);Texture2D<float> t8:register(t8);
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

// Where depth based shading would be wrong: tree crowns, hedges and grass
// (depth jumps at almost every pixel) and water (the depth is that of the bed).
// There is no material class yet, so jumps and a strong blue stand in for it.
// t0 distance, t5 scene colour -> u0 1 where the pixel is one of them, half size: every pixel is asked once, not by each neighbour
[numthreads(8,8,1)] void Jumps(uint3 id:SV_DispatchThreadID){
    int2 size=int2(g_size.xy),p=min(int2(id.xy)*2+int2(id.y&1,(id.x^id.y)&1),size-1);float d=t0[p];u0[id.xy]=0;if(Sky(d))return;
    // Near the camera a leaf covers many pixels: compare at 15 cm there.
    int reach=clamp(int(.15/g_forward.w*g_right.w/d),2,9);int2 q=clamp(p,reach,size-1-reach);d=t0[q];
    float across=abs(d/t0[q-int2(reach,0)]+d/t0[q+int2(reach,0)]-2),down=abs(d/t0[q-int2(0,reach)]+d/t0[q+int2(0,reach)]-2);
    float3 colour=t5[q].rgb;u0[id.xy]=min(across,down)>.0025||(colour.b>colour.r*1.35&&colour.b>colour.g*1.03);
}
// t0 distance, t1 marks (1/2) -> u0 share of such pixels around, quarter size
[numthreads(8,8,1)] void Broken(uint3 id:SV_DispatchThreadID){
    int2 c=int2(id.xy)*4+2,size=int2(g_size.xy);int reach=clamp(int(.15/g_forward.w*g_right.w/t0[min(c,size-1)]),2,9);uint2 half_;t1.GetDimensions(half_.x,half_.y);float count=0;
    // Between four marks: the mean of 64 of them keeps the share calm while the camera moves.
    [unroll]for(int y=-2;y<2;++y)[unroll]for(int x=-2;x<2;++x)count+=t1.SampleLevel(g_linear,float2((c+((int2(x,y)*3*reach)>>1)+1)>>1)/float2(half_),0);
    u0[id.xy]=count/16;
}
// t0 -> u0, 5x5 tent
[numthreads(8,8,1)] void Crowns(uint3 id:SV_DispatchThreadID){
    uint2 size;t0.GetDimensions(size.x,size.y);float sum=0;
    [unroll]for(int y=-2;y<=2;++y)[unroll]for(int x=-2;x<=2;++x)sum+=t0[clamp(int2(id.xy)+int2(x,y),0,int2(size)-1)]*((3-abs(x))*(3-abs(y)));
    u0[id.xy]=smoothstep(.25,.6,sum/81);
}

// t0..t3 distance full, 1/2, 1/4, 1/8; t4 normals -> u0 visibility
float DistanceAt(float2 pixel,float reach){
    float2 uv=(pixel+.5)*g_size.zw;
    float d;[branch]if(reach<8)d=t0.SampleLevel(g_point,uv,0);else [branch]if(reach<20)d=t1.SampleLevel(g_point,uv,0);
    else [branch]if(reach<48)d=t2.SampleLevel(g_point,uv,0);else d=t3.SampleLevel(g_point,uv,0);
    return d;
}
float Horizon(float cosine,float start,float3 centre,float3 view,float3 normal,float3 upward,float2 pixel,float reach){
    float3 delta=ViewPosition(pixel,DistanceAt(pixel,reach))-centre;float length2=dot(delta,delta),inverse=rsqrt(max(length2,1e-6));
    // Grass cards and terrain ripples stay below the clearance and occlude nothing.
    // Normals inside grass point anywhere, so the height has to differ as well.
    float rise=smoothstep(g_clearance,g_clearance*2.5,dot(delta,normal))*smoothstep(g_clearance*.1,g_clearance*.35,abs(dot(delta,upward)));
    return max(cosine,lerp(start,dot(delta,view)*inverse,rise*saturate(2-2*length2*inverse/g_radius)));
}
[numthreads(8,8,1)] void Occlusion(uint3 id:SV_DispatchThreadID){
    const uint Slices=2,Steps=4;uint2 p=id.xy;float d=t0[p];if(Sky(d)||d>=g_fade_end){u0[p]=1;return;}
    float3 centre=ViewPosition(p,d*.9995),view=-normalize(centre),normal=ToView(t4[p].xyz*2-1),upward=ToView(float3(0,0,1));
    float reach=min(g_radius*g_right.w/d,g_max_pixels);if(reach<1.5){u0[p]=1;return;}
    float turn=Noise(p,0),along=Noise(p,47.13),visible=0;
    [loop]for(uint s=0;s<Slices;++s){
        float phi=(s+turn)*Pi/Slices;float2 axis2;sincos(phi,axis2.y,axis2.x);float3 direction=float3(axis2,0);
        float3 ortho=direction-dot(direction,view)*view,axis=normalize(cross(ortho,view)),projected=normal-axis*dot(normal,axis);
        float size=max(length(projected),1e-4),cosn=saturate(dot(projected,view)/size),n=(dot(ortho,projected)<0?-1:1)*acos(cosn);
        float start0=cos(n+Pi/2),start1=cos(n-Pi/2),h0=start0,h1=start1;
        [loop]for(uint k=0;k<Steps;++k){
            float t=(k+along)/Steps;t=t*t*reach+1.3;float2 offset=round(float2(axis2.x,-axis2.y)*t);
            h0=Horizon(h0,start0,centre,view,normal,upward,float2(p)+offset,t);h1=Horizon(h1,start1,centre,view,normal,upward,float2(p)-offset,t);
        }
        float a0=-acos(clamp(h1,-1,1)),a1=acos(clamp(h0,-1,1));
        visible+=size*(cosn*2+2*(a0+a1)*sin(n)-cos(2*a0-n)-cos(2*a1-n))*.25;
    }
    visible=saturate(visible/Slices);u0[p]=lerp(visible,1,smoothstep(g_fade_start,g_fade_end,d));
}

// Does the object at this pixel go on upwards by the clearance? Seen from above, a
// grass card ends before that and the ground behind it lies clearly farther away.
bool Tall(float2 pixel,float3 upward){
    float3 top=ViewPosition(pixel,t0[uint2(pixel)])+upward*(g_clearance*1.4);float2 at=clamp(round(PixelOf(top)),0,g_size.xy-1);
    return t0[uint2(at)]<top.z+g_clearance*.6;
}
// t0 distance, t4 normals, t5 crowns -> u0 light visibility along the sun
// direction. What grass and crowns would cast is reduced like what they receive.
[numthreads(8,8,1)] void Contact(uint3 id:SV_DispatchThreadID){
    const uint Steps=12;uint2 p=id.xy;float d=t0[p];u0[p]=1;if(Sky(d)||d>=g_fade_end)return;
    float3 normal=ToView(t4[p].xyz*2-1),sun=ToView(g_sun.xyz);float facing=dot(normal,sun);if(facing<=0)return; // already unlit in the game
    float reach=min(g_contact_length,g_max_pixels*2*d/g_right.w);
    float3 start=ViewPosition(p,d)+normal*d*(.0006+.0012*(1-facing)),end=start+sun*reach;
    if(end.z<d*.05)return;
    float noise=Noise(p,17.7),hit=0;float3 upward=ToView(float3(0,0,1));
    [loop]for(uint k=0;k<Steps;++k){
        float t=(k+noise+.2)/Steps;float3 ray=start+sun*reach*t;float2 q=round(PixelOf(ray));
        if(any(q<0)||any(q>=g_size.xy))break;if(all(q==float2(p)))continue;
        float behind=ray.z-t0[uint2(q)];
        if(behind>d*.0004&&behind<g_contact_thickness&&Tall(q,upward)){hit=(1-t*t)*(1-g_foliage*t5.SampleLevel(g_linear,(q+.5)*g_size.zw,0).r);break;}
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

// t0 distance, t1 occlusion, t2 contact, t3 reactive, t4 normals, t5 scene colour,
// t6 bounce light and t7 its distance at half size, t8 crowns at quarter size -> c0
float3 Incoming(uint2 p,float d){
    uint2 size;t7.GetDimensions(size.x,size.y);float2 at=(p+.5)*.5-.5;int2 base=int2(floor(at));float2 f=at-base;float3 sum=0;float weight=1e-5;
    [unroll]for(int y=0;y<2;++y)[unroll]for(int x=0;x<2;++x){int2 q=clamp(base+int2(x,y),0,int2(size)-1);
        float w=(x?f.x:1-f.x)*(y?f.y:1-f.y)*(.001+saturate(1-abs(t7[q]/d-1)*25));sum+=t6[q].rgb*w;weight+=w;}
    return sum/weight;
}
[numthreads(8,8,1)] void Apply(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float4 colour=t5[p];float d=t0[p];bool sky=Sky(d);
    float crown=t8.SampleLevel(g_linear,(p+.5)*g_size.zw,0),kept=1-g_foliage*crown;
    float occlusion=g_use_occlusion?lerp(1,pow(saturate(t1[p]),g_power),kept):1,contact=g_use_contact?lerp(1,t2[p],kept*kept):1;
    float3 incoming=g_use_bounce&&!sky?Incoming(p,d)*kept:0;
    if(g_view&&g_view!=4&&g_view!=5){c0[p]=float4(g_view==1?occlusion.xxx:g_view==2?contact.xxx:g_view==3?t4[p].xyz:g_view==6?ToDisplay(incoming*g_bounce_strength):crown.xxx,colour.a);return;}
    if(sky){c0[p]=colour;return;}
    // Water, particles and other blended pixels do not own the depth below them.
    // The mask is at most .5 on them (docs/REMASTER-FRAME-CONTRACT.md, "The reactive mask").
    float solid=1-smoothstep(.08,.42,t3[p]);
    float3 light=ToLinear(colour.rgb);
    // Multiple bounces keep bright surfaces lighter (polynomial fit of the paper).
    float3 albedo=saturate(light*1.5),a=2.0404*albedo-.3324,b=-4.7951*albedo+.6417,c=2.7552*albedo+.6903;
    float3 bounced=max(occlusion.xxx,((occlusion*a+b)*occlusion+c)*occlusion);
    // The composite already holds direct light: occlude bright (sunlit) pixels less.
    float bright=dot(light,float3(.2126,.7152,.0722)),ambient=1-.5*saturate(bright*2);
    // What the game already drew dark lies in its shadow: no direct light left to
    // take away, and more occlusion would only bury the painted detail.
    float lit=smoothstep(.01,.10,bright);ambient*=lerp(.4,1,lit);
    // Surface colour guess: hue of the pixel at a middle brightness.
    float3 surface=min(light/(bright+.06)*.35,.8);
    light*=lerp(1,bounced,saturate(g_strength*ambient*solid));
    light*=lerp(1,contact,g_contact_strength*solid*lit);
    light+=incoming*surface*(g_bounce_strength*solid);
    c0[p]=float4(ToDisplay(light),colour.a);
}

// ---- sun and shade ----
// The game adds its sun and an ambient cube in display space and multiplies the
// result with the surface colour. Both constants are known, so the light a surface
// received can be computed again from its normal and replaced by a clearer one.
// Open, flat, sunlit ground is the reference and keeps its colour exactly.
RWTexture2D<float4> n0:register(u0);
Texture2D<float4> t9:register(t9);
float PixelsPerMetre(float distance,float divisor){return g_right.w/(distance*g_forward.w*divisor);}
// Smooth distance at quarter size: the shape of a crown, a hill or a rock without
// its leaves and stones. Neighbours more than a few metres off are other objects.
void FormBlur(uint2 p,float spread){
    uint2 size;t0.GetDimensions(size.x,size.y);float d=t0[p];if(Sky(d)){u0[p]=d;return;}
    float metre=1/g_forward.w,step=clamp(PixelsPerMetre(d,4)*spread,1,12),sum=0,weight=0;
    [loop]for(int y=-2;y<=2;++y)[unroll]for(int x=-2;x<=2;++x){
        float v=t0[clamp(int2(p)+int2(round(float2(x,y)*step)),0,int2(size)-1)],e=(v-d)/(2.2*metre+d*.006);float w=exp(-.28*(x*x+y*y)-e*e);sum+=v*w;weight+=w;}
    u0[p]=sum/weight;
}
// t0 distance -> u0 quarter size: the front surface of 4x4 pixels. One picked pixel is a leaf in one frame and
// the gap beside it in the next, and with it the light of a whole branch would change while the camera moves.
[numthreads(8,8,1)] void FormStart(uint3 id:SV_DispatchThreadID){
    int2 at=id.xy*4,limit=int2(g_size.xy)-1;float front=1e30;[unroll]for(uint n=0;n<16;++n)front=min(front,t0[min(at+int2(n&3,n>>2),limit)]);
    if(Sky(front)){u0[id.xy]=front;return;}float sum=0,weight=0,far=front+1.5/g_forward.w+front*.01;
    [unroll]for(uint m=0;m<16;++m){float d=t0[min(at+int2(m&3,m>>2),limit)],w=saturate((far-d)*g_forward.w/1.5);sum+=d*w;weight+=w;}
    u0[id.xy]=sum/max(weight,1e-6);
}
[numthreads(8,8,1)] void FormA(uint3 id:SV_DispatchThreadID){FormBlur(id.xy,.22);}
[numthreads(8,8,1)] void FormB(uint3 id:SV_DispatchThreadID){FormBlur(id.xy,.4);}
// t0 smooth distance (1/4) -> wide smooth distance: folds of the ground without tufts of grass
[numthreads(8,8,1)] void FormC(uint3 id:SV_DispatchThreadID){FormBlur(id.xy,1.1);}
[numthreads(8,8,1)] void FormD(uint3 id:SV_DispatchThreadID){FormBlur(id.xy,2);}
float3 FormPoint(int2 q,float d){return ViewPosition(float2(q)*4+1.5,d);}
float3 FormSide(int2 p,float centre,int2 step,int2 limit,out float error){
    int2 a=clamp(p+step,0,limit),b=clamp(p+2*step,0,limit);float da=t0[a],db=t0[b];
    error=abs(2/da-1/db-1/centre);if(any(a!=p+step))error=1e9;return FormPoint(a,da);
}
float3 FormNormal(int2 p,float metres,int2 limit){
    float d=t0[p];int step=clamp(int(PixelsPerMetre(d,4)*metres+.5),1,8);float3 centre=FormPoint(p,d);float el,er,eu,ed;
    float3 l=FormSide(p,d,int2(-step,0),limit,el),r=FormSide(p,d,int2(step,0),limit,er),u=FormSide(p,d,int2(0,-step),limit,eu),n=FormSide(p,d,int2(0,step),limit,ed);
    float wx=el/(el+er+1e-12),wy=ed/(eu+ed+1e-12);
    float3 dx=lerp(centre-l,r-centre,wx),dy=lerp(centre-n,u-centre,wy),normal=cross(dy,dx);
    normal=normalize(normal+1e-9);return ToWorld(dot(normal,centre)>0?-normal:normal);
}
[numthreads(8,8,1)] void Wide(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy;uint2 size;t0.GetDimensions(size.x,size.y);if(Sky(t0[p])){n0[p]=0;return;}n0[p]=float4(FormNormal(p,1.2,int2(size)-1),0);
}
// t0 smooth distance, t4 normals, t5 normal of the wide form -> n0 normal of the form; 0-.5 how much it stands up, .5-1 share of the exact normal
[numthreads(8,8,1)] void Form(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy;uint2 size;t0.GetDimensions(size.x,size.y);int2 limit=int2(size)-1;float d=t0[p];if(Sky(d)){n0[p]=0;return;}
    float3 normal=FormNormal(p,.4,limit);
    // How far this point stands above the lowest one around: grass does not count as form.
    float here=ToWorld(FormPoint(p,d)).z,low=here,reach=clamp(PixelsPerMetre(d,4)*1.1,1,14);
    [unroll]for(int j=-2;j<=2;++j)[unroll]for(int i=-2;i<=2;++i){int2 q=clamp(p+int2(round(float2(i,j)*reach)),0,limit);float v=t0[q];if(abs(v-d)*g_forward.w<14)low=min(low,ToWorld(FormPoint(q,v)).z);}
    float tall=smoothstep(1.3,2.6,(here-low)*g_forward.w);
    normal=normalize(lerp(t5[p].xyz,normal,tall)+1e-6);
    float3 sum=0;[unroll]for(int y=-1;y<=2;++y)[unroll]for(int x=-1;x<=2;++x)sum+=t4[clamp(p*4+int2(x,y)*3,0,int2(g_size.xy)-1)].xyz*2-1;
    n0[p]=float4(normal,tall*(.5+.5*smoothstep(.80,.96,length(sum)/16)));
}
// t0 smooth distance, t4 form -> n0
[numthreads(8,8,1)] void FormSmooth(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy;uint2 size;t0.GetDimensions(size.x,size.y);float d=t0[p];float4 sum=0;
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x){int2 q=clamp(p+int2(x,y),0,int2(size)-1);sum+=t4[q]*((2-abs(x))*(2-abs(y))*saturate(1.2-abs(t0[q]-d)*g_forward.w/3));}
    n0[p]=float4(normalize(sum.xyz+1e-9),sum.w/16);
}
// The form of a frame hangs on which leaf each sample met, and the jitter changes that every frame. So the
// form is kept and carried along by its place in the world; only what was hidden before starts anew.
// t0 smooth distance (1/4), t4 form, t5 form and t1 distance of the frame before -> n0 form, u1 distance
cbuffer KeptConstants:register(b1){float4 p_unused[10],p_ray,p_right,p_up,p_forward,p_eye;};  // camera of the frame before
[numthreads(8,8,1)] void FormKeep(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy;uint2 size;t0.GetDimensions(size.x,size.y);float d=t0[p];float4 now=t4[p];n0[p]=now;u1[p]=d;if(Sky(d)||p_eye.w<=0||(g_flags&1))return;
    float3 from=g_eye.xyz+ToWorld(FormPoint(p,d))-p_eye.xyz;float z=dot(from,p_forward.xyz);if(z<=0)return;
    float2 at=((float2(dot(from,p_right.xyz),dot(from,p_up.xyz))/z-p_ray.zw)/p_ray.xy-1.5)/4;int2 base=int2(floor(at));float2 f=at-base;float4 old=0;float weight=0;
    [unroll]for(int y=0;y<2;++y)[unroll]for(int x=0;x<2;++x){int2 q=base+int2(x,y);if(any(q<0)||any(q>=int2(size)))continue;
        float w=(x?f.x:1-f.x)*(y?f.y:1-f.y)*saturate(2-abs(t1[q]-z)*g_forward.w/(1+z*g_forward.w*.01));old+=t5[q]*w;weight+=w;}
    if(weight<.3)return;now=lerp(old/weight,now,.1);n0[p]=float4(normalize(now.xyz+1e-9),now.w);
}
cbuffer RelightConstants:register(b1){
    float4 r_ambient[6];
    float4 r_shade;           // tint of shade, strength
    float4 r_relief;          // exponent on surfaces, in crowns, warm key, exponent of lit surfaces
    float4 r_far;             // fade start, end, rest at the end, light on crowns
    uint r_mask,r_view,r_unused0,r_unused1;
    // indirect_light only
    float4 i_reach;           // reach of light, of occlusion, thickness of what occludes (units), most pixels
    float4 i_strength;        // light, occlusion, exponent of the occlusion, clearance (units)
    float4 i_share;           // fade start, fade end (units), light of what lies in shade, rest in crowns
    float4 i_receive;         // light on sunlit surfaces, saturation of the light, rest under a moon, share of a contact shadow that remains in the shade
    // sun_contact only
    float4 k_reach;           // length, thickness of large occluders, clearance (units), radius of the sun's disc
    float4 k_strength;        // of large occluders, of small ones, most pixels, colour step that tells a thing from grass
};
float3 Ambient(float3 n){float3 s=n*n;return s.x*r_ambient[n.x>0?0:1].rgb+s.y*r_ambient[n.y>0?2:3].rgb+s.z*r_ambient[n.z>0?4:5].rgb;}
static const float3 Grey=float3(.2126,.7152,.0722);
// Sunlit snow is brighter than white. The materials press it into the last step (RemasterWhite), so a share of its
// light has to be taken from what it was before: taken from the pressed value it left slate grey instead of pale blue.
float Pale(float3 c){float most=max(c.r,max(c.g,c.b));return smoothstep(.72,.84,min(c.r,min(c.g,c.b))/max(most,.01))*smoothstep(.8,.9,most);}
float3 Snowed(float3 c){return min(c,.84)+.16*(1-exp(-max(0,c-.84)/.2));}
float Unsnowed(float c){return min(c,.84)-.2*log(1-min(max(0,c-.84)/.16,.985));}
// Snow under k times the light. Only the brightness goes through the curve: channel by channel a pale rock in full sun,
// red and green clipped and blue not, turned yellow.
float3 SnowLight(float3 c,float3 k){const float most=max(max(c.r,max(c.g,c.b)),.01);return c*Snowed(Unsnowed(most)*k)/most;}
// The game's shadow result is one hard sample per pixel. Its edge jumps when the camera
// moves, so it is averaged over the neighbours at the same distance.
float Sunlit(int2 p,float d){
    int2 limit=int2(g_size.xy)-1;float sum=LitOf(t5[p].a)*2,weight=2;const int2 Way[8]={int2(1,0),int2(-1,0),int2(0,1),int2(0,-1),int2(1,1),int2(-1,1),int2(1,-1),int2(-1,-1)};
    [unroll]for(uint n=0;n<8;++n){int2 q=clamp(p+Way[n],0,limit);float w=(n<4?1:.6)*saturate(1-abs(t0[q]/d-1)*40);sum+=LitOf(t5[q].a)*w;weight+=w;}
    return sum/weight;
}
// Falls, foam, spray, smoke and fire have no depth of their own: distance, normal and shade are those of
// the ground behind. 1 where the picture shows that ground, 0 where they cover it. The mask of blended
// things (at most .5) tells most; the rest shows itself, because in shade nothing can be
// brighter than the brightest side of the ambient light would make a white wall.
// Where the cover itself is known it decides alone: the mask grows with the contrast, so in fog it took
// the shading from dark trees and left it on the bright meadow beside them. Squared, because what still
// shows through lies under scattered light.
float Ground(int2 p,float4 scene,float lit){
    float3 colour=scene.rgb;float through=1-(r_mask?CoverOf(scene.a):0),most=.05;[unroll]for(uint n=0;n<6;++n)most=max(most,dot(r_ambient[n].rgb,Grey));
    return (through<1?through*through:1-smoothstep(.08,.42,t3[p]))*(1-smoothstep(1.02,1.3,dot(colour,Grey)/(most+dot(max(g_sun_colour.rgb,0),Grey)*lit)));
}
// t0 distance, t1 smooth distance (1/4), t3 reactive, t4 normals, t5 colour, t6 form (1/4), t8 crowns
[numthreads(8,8,1)] void Relight(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float4 colour=t5[p];float d=t0[p];if(Sky(d)){c0[p]=colour;return;}
    uint2 size;t1.GetDimensions(size.x,size.y);float2 at=(p-1.5)/4;int2 base=int2(floor(at));float2 f=at-base;float4 form=0;
    [unroll]for(int y=0;y<2;++y)[unroll]for(int x=0;x<2;++x){int2 q=clamp(base+int2(x,y),0,int2(size)-1);
        form+=t6[q]*((x?f.x:1-f.x)*(y?f.y:1-f.y)*(.001+saturate(1-abs(t1[q]/d-1)*20)));}
    float3 soft=normalize(form.xyz+1e-9),exact=t4[p].xyz*2-1;float part=2*saturate(form.w/max(length(form.xyz),1e-6)),stands=saturate(part),share=saturate(part-1);
    float crown=t8.SampleLevel(g_linear,(p+.5)*g_size.zw,0);share*=(1-crown)*smoothstep(.95,.82,dot(soft,exact));
    float3 n=normalize(lerp(soft,exact,share)+1e-6),sun=g_sun.xyz,light;
    light=max(g_sun_colour.rgb,.05);
    float facing=dot(n,sun),flat=sun.z,mask=r_mask?Sunlit(p,d):1,direct=lerp(.35,1,mask);
    float full=max(dot(Ambient(float3(0,0,1))+light*flat*direct,Grey),.02),got=dot(Ambient(n)+light*saturate(facing)*direct,Grey);
    float relief=pow(max(got/full,.01),(got>full?r_relief.w:lerp(r_relief.x,r_relief.y,crown))*lerp(.1,1,stands));
    // A moon lifts less: what it reaches stays as dark as the game made it. 1 from a covered sky upward.
    float day=smoothstep(.15,.8,dot(g_sun_colour.rgb,Grey));if(relief>1)relief=lerp(1,relief,lerp(.4,1,day));
    // Open ground is in shade only where the game says so, not on every slope.
    float lit=lerp(1,smoothstep(-.05,.2,facing),stands)*mask;
    float3 key=lerp(1,lerp(float3(1.01,.996,.972),float3(1.15,1.055,.89),saturate((relief-1)*3)*stands),lit*r_relief.z);
    // Only a warm sun warms: the moon and a covered sky keep the colour the map gives them.
    key=lerp(dot(key,Grey),key,saturate((g_sun_colour.r/max(g_sun_colour.b,.01)-1)*5));
    // Crowns are the largest dark area of many maps: their sunward side carries the difference.
    // A curve instead of a factor: leaves and gaps rise alike, so the leaf edges flicker no more than before.
    // Water counts as a crown too (Broken): no leaf is as blue as green, and foam would show as dark holes in the lifted water.
    float leaf=smoothstep(1,.85,colour.b/max(colour.g,.02)),tree=r_far.w*crown*leaf*stands*mask*smoothstep(.1,.75,facing)*day,lift=pow(clamp(dot(colour.rgb,Grey),.07,1),-tree/(1+tree));
    key*=1+(lift-1)*float3(1.05,1,.8);
    // What is dark already lies in the game's own shade and gets no second one.
    float room=smoothstep(.1,.36,dot(colour.rgb,Grey));
    // Straw or a lamp with nearly full red is lit, whatever the smoothed form says: the cool tint would turn it green. Snow has no such colour.
    room*=1-smoothstep(.8,.96,colour.r)*smoothstep(.15,.35,colour.r-colour.b);
    if(relief<1)relief=lerp(1,relief,room);
    float3 shade=lerp(1,r_shade.rgb,(1-lit)*(1-.8*crown)*r_shade.w*room);
    float solid=Ground(p,colour,mask),near=lerp(1,r_far.z,smoothstep(r_far.x,r_far.y,d));
    float3 k=lerp(1,relief*key*shade,solid*near),c=colour.rgb;
    if(r_view==8){c0[p]=float4(k*.5,colour.a);return;}if(r_view==9){c0[p]=float4(n*.5+.5,colour.a);return;}
    // The sun warms and lifts what it reaches, shade turns cool: the mean of a picture stays.
    // Brighter without clipping, darker as a plain product.
    // White snow has no room for a tint: it made cream patches of it.
    float white=Pale(c);[branch]if(white>0)k=lerp(k,dot(k,Grey),white*.7);const float3 snow=SnowLight(c,k);
    c=lerp(k>1?c*k/(1+c*(k-1)):c*k,snow,white);c0[p]=float4(c,colour.a);
}

// ---- indirect light ----
// Occlusion and the light of nearby surfaces from one trace: every slice of the hemisphere has
// 32 sectors, a sample covers those between its front and a back of fixed thickness, and what
// it newly covers brings its light. Own implementation of the published method: Therrien,
// Levesque, Gilet, "Screen Space Indirect Lighting with Visibility Bitmask" (2023).
// The noise is a fixed 4x4 tile that the filter takes out again: nothing is remembered
// from frame to frame, so nothing can trail behind a moving unit or shimmer at rest.
// t0 distance, t4 normals, t5 colour -> n0 light leaving the surfaces, half size
[numthreads(8,8,1)] void Emit(uint3 id:SV_DispatchThreadID){
    int2 limit=int2(g_size.xy)-1;float3 sum=0;
    [unroll]for(uint n=0;n<4;++n){int2 p=min(int2(id.xy)*2+int2(n&1,n>>1),limit);if(Sky(t0[p]))continue;float4 c=t5[p];
        float lit=(r_mask?LitOf(c.a):1)*(g_sun.w>0?smoothstep(-.3,0,dot(t4[p].xyz*2-1,g_sun.xyz)):1);sum+=ToLinear(c.rgb)*lerp(i_share.z,1,lit);}
    n0[id.xy]=float4(sum*.25,1);
}
// t5 finer light -> n0
[numthreads(8,8,1)] void EmitHalf(uint3 id:SV_DispatchThreadID){uint2 size;t5.GetDimensions(size.x,size.y);n0[id.xy]=t5.SampleLevel(g_linear,(id.xy*2+1)/float2(size),0);}
uint Sectors(float from,float to){uint a=uint(saturate(from)*32+.5),b=uint(saturate(to)*32+.5);return b<=a?0:b-a>=32?0xffffffffu:((1u<<(b-a))-1)<<a;}
// Traced and filtered at half size, for the pixel whose distance Halve picked; Indirect brings it back to full size
// along the surfaces (Found). At full size this one stage took more than a quarter of the time of all passes.
int2 Picked(int2 h){return min(h*2+int2(h.y&1,(h.x^h.y)&1),int2(g_size.xy)-1);}
// t0..t3 distance full to 1/8, t4 normals, t5 t6 t9 light 1/2 to 1/8 -> n0 light, visibility
[numthreads(8,8,1)] void Trace(uint3 id:SV_DispatchThreadID){
    const uint Slices=2,Steps=7;uint2 h=id.xy,p=Picked(h);float d=t0[p];n0[h]=float4(0,0,0,1);if(Sky(d)||d>=i_share.y)return;
    float3 centre=ViewPosition(p,d*.9995),view=-normalize(centre),normal=ToView(t4[p].xyz*2-1),upward=ToView(float3(0,0,1));
    float reach=min(i_reach.x*g_right.w/d,i_reach.w);if(reach<2)return;
    float turn=((((h.x+h.y)&3)<<2)+(h.x&3)+.5)/16,along=(((h.y-h.x)&3)+.5)/4,hidden=0,whole=0;float3 light=0;
    [loop]for(uint s=0;s<Slices;++s){
        float phi=(s+turn)*Pi/Slices;float2 axis2;sincos(phi,axis2.y,axis2.x);float3 direction=float3(axis2,0);
        float3 ortho=direction-dot(direction,view)*view,axis=normalize(cross(ortho,view)),projected=normal-axis*dot(normal,axis);
        float size=max(length(projected),1e-4),n=(dot(ortho,projected)<0?-1:1)*acos(saturate(dot(projected,view)/size));uint covered=0;whole+=size;
        [loop]for(uint k=0;k<Steps*2;++k){
            float side=k&1?-1:1,t=((k>>1)+along)/Steps;t=t*t*reach+1.3;float2 q=float2(p)+round(float2(axis2.x,-axis2.y)*(t*side));
            if(any(q<0)||any(q>=g_size.xy))continue;float z=DistanceAt(q,t);if(Sky(z))continue;
            float3 delta=ViewPosition(q,z)-centre;float far_=length(delta);if(far_>=i_reach.x)continue;
            // Grass cards and ripples of the ground neither shade nor shine (see Horizon).
            float rise=smoothstep(i_strength.w,i_strength.w*2.5,dot(delta,normal))*smoothstep(i_strength.w*.1,i_strength.w*.35,abs(dot(delta,upward)));if(rise<=0)continue;
            float3 way=delta/max(far_,1e-3);float front=side*acos(clamp(dot(way,view),-1,1))-n,back=side*acos(clamp(dot(normalize(delta-view*i_reach.z),view),-1,1))-n;
            float a=.5+.5*sin(clamp(front,-Pi/2,Pi/2)),b=.5+.5*sin(clamp(back,-Pi/2,Pi/2));uint own=Sectors(min(a,b),max(a,b)),fresh=own&~covered;if(!fresh)continue;
            covered|=own;float part=countbits(fresh)*(size/32)*rise,near=far_/i_reach.x;
            hidden+=part*saturate(2-2*far_/i_reach.y);float2 uv=(q+.5)*g_size.zw;float3 shine;
            [branch]if(t<16)shine=t5.SampleLevel(g_linear,uv,0).rgb;else [branch]if(t<56)shine=t6.SampleLevel(g_linear,uv,0).rgb;else shine=t9.SampleLevel(g_linear,uv,0).rgb;
            light+=shine*(part*(1-near*near)*saturate(.25-dot(ToView(t4[uint2(q)].xyz*2-1),way)));
        }
    }
    float seen=1-smoothstep(i_share.x,i_share.y,d);n0[h]=float4(light/whole*seen,1-saturate(hidden/whole)*seen);
}
// Neighbours on the plane of this pixel, as Denoise. t0 distance, t5 signal -> n0
float2 Slope(int2 p,float inverse,int2 limit){
    float2 slope=float2(1/t0[min(p+int2(1,0),limit)]-inverse,1/t0[min(p+int2(0,1),limit)]-inverse),other=float2(inverse-1/t0[max(p-int2(1,0),0)],inverse-1/t0[max(p-int2(0,1),0)]);
    return float2(abs(slope.x)<abs(other.x)?slope.x:other.x,abs(slope.y)<abs(other.y)?slope.y:other.y);
}
// Every 4x4 window holds each value of the noise tile once. t0 is the distance at half size here and in Spread.
[numthreads(8,8,1)] void Untile(uint3 id:SV_DispatchThreadID){
    uint2 size;t0.GetDimensions(size.x,size.y);int2 p=id.xy,limit=int2(size)-1;float d=t0[p];if(Sky(d)){n0[p]=float4(0,0,0,1);return;}
    float inverse=1/d,weight=1e-3;float2 slope=Slope(p,inverse,limit);float4 sum=t5[p]*1e-3;
    [unroll]for(int y=-2;y<2;++y)[unroll]for(int x=-2;x<2;++x){int2 q=clamp(p+int2(x,y),0,limit);
        float w=saturate(1.2-abs(1/t0[q]-inverse-dot(slope,float2(x,y)))*d*100);sum+=t5[q]*w;weight+=w;}
    n0[p]=sum/weight;
}
// Light is smooth over much more than the tile; the occlusion stays as it is.
// Not across an edge: at this step the foot of a wall is still on the plane of the ground.
void Spread(int2 p,int spread){
    uint2 size;t0.GetDimensions(size.x,size.y);int2 limit=int2(size)-1;float d=t0[p];float4 own=t5[p];float3 normal=t4[Picked(p)].xyz*2-1;if(Sky(d)){n0[p]=own;return;}
    float inverse=1/d,weight=4;float2 slope=clamp(Slope(p,inverse,limit),-inverse*.04,inverse*.04);float3 sum=own.rgb*4;
    [unroll]for(int y=-1;y<=1;++y)[unroll]for(int x=-1;x<=1;++x)if(x||y){int2 o=int2(x,y)*spread,q=clamp(p+o,0,limit);
        float w=(x&&y?1:2)*saturate(1.2-abs(1/t0[q]-inverse-dot(slope,float2(o)))*d*40)*saturate(.1+dot(t4[Picked(q)].xyz*2-1,normal)*2);sum+=t5[q].rgb*w;weight+=w;}
    n0[p]=float4(sum/weight,own.a);
}
[numthreads(8,8,1)] void SpreadA(uint3 id:SV_DispatchThreadID){Spread(id.xy,2);}
[numthreads(8,8,1)] void SpreadB(uint3 id:SV_DispatchThreadID){Spread(id.xy,5);}
// The found light at a full pixel: from the four half pixels around, those on its own surface.
float4 Found(int2 p,float d){
    uint2 size;t1.GetDimensions(size.x,size.y);int2 base=(p>>1)+(p&1)-1;float4 sum=0;float weight=0;
    [unroll]for(uint n=0;n<4;++n){int2 q=clamp(base+int2(n&1,n>>1),0,int2(size)-1);float2 away=abs(float2(Picked(q)-p));
        float w=(saturate(1-away.x*.4)*saturate(1-away.y*.4)+.02)*(.0005+saturate(1.2-abs(t1[q]/d-1)*40));sum+=t6[q]*w;weight+=w;}
    // A thin thing none of the four met stands free: what lies behind it says nothing about its shade.
    return lerp(float4(0,0,0,1),sum/weight,saturate(weight*12));
}
// t0 distance, t1 distance (1/2), t3 reactive, t4 normals, t5 colour, t6 light and visibility (1/2), t8 crowns -> c0
[numthreads(8,8,1)] void Indirect(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float4 colour=t5[p];float d=t0[p];if(Sky(d)){c0[p]=r_view==11?0:colour;return;}float4 found=Found(p,d);
    float crown=t8.SampleLevel(g_linear,(p+.5)*g_size.zw,0);
    // What the game lit this surface with, in its own display space: that gives the surface
    // colour, and how much of the light is ambient.
    float3 n=t4[p].xyz*2-1,sun=max(g_sun_colour.rgb,.05)*(g_sun.w>0),ambient=max(Ambient(n),.1);float lit=(r_mask?Sunlit(p,d):1)*(g_sun.w>0?saturate(dot(n,g_sun.xyz)):0);
    float solid=Ground(p,colour,r_mask?Sunlit(p,d):1);float3 given=ambient+sun*lit,surface=min(ToLinear(colour.rgb/given),.75);float share=dot(ambient,Grey)/dot(given,Grey);
    float3 light=ToLinear(colour.rgb);float bright=dot(light,Grey);
    // Dark already: more occlusion would only bury the painted detail.
    float visible=lerp(1,pow(saturate(found.a),i_strength.z),i_strength.y*solid*(1-crown)*lerp(.35,1,share)*lerp(.4,1,smoothstep(.01,.10,bright)));
    float3 albedo=saturate(light*1.5),a=2.0404*albedo-.3324,b=-4.7951*albedo+.6417,c=2.7552*albedo+.6903;light*=max(visible.xxx,((visible*a+b)*visible+c)*visible);
    float day=smoothstep(.15,.8,dot(g_sun_colour.rgb,Grey));
    float3 glow=max(lerp(dot(found.rgb,Grey),found.rgb,i_receive.y),0)*(i_strength.x*solid*lerp(1,i_share.w,crown)*lerp(i_receive.x,1,smoothstep(.35,.95,share))*lerp(i_receive.z,1,day));
    if(r_view==11){c0[p]=float4(ToDisplay(glow),colour.a);return;}if(r_view==12){c0[p]=float4(visible.xxx,colour.a);return;}
    c0[p]=float4(saturate(ToDisplay(light+glow*surface)),colour.a);
}

// ---- contact shadows of the sun, large and small ----
// One ray towards a point of the sun's disc, dense near the surface, so a shadow is sharp at the foot
// of a thing and soft further out. What goes on upwards by the clearance counts as before. Lower things
// (feet, fence posts, barrels, wall bases) count when they differ in colour from what they shade and
// neither side lies in leaves or grass: a tuft has the colour of its meadow.
// t0 distance, t4 normals, t5 colour, t8 crowns -> u0 share of the sun that is taken
float2 Hue(float3 c){return (c.rg-c.b)/(max(c.r,max(c.g,c.b))+.08);}
[numthreads(8,8,1)] void SunRay(uint3 id:SV_DispatchThreadID){
    const uint Steps=14;uint2 p=id.xy;float d=t0[p];u0[p]=0;if(Sky(d)||d>=i_share.y)return;
    float3 normal=ToView(t4[p].xyz*2-1),sun=ToView(g_sun.xyz);float facing=dot(normal,sun);if(facing<=0)return;
    float turn=((((p.x+p.y)&3)<<2)+(p.x&3)+.5)/16,along=(((p.y-p.x)&3)+.5)/4;float2 disc;sincos(turn*2*Pi,disc.y,disc.x);
    float3 side=normalize(cross(sun,abs(sun.y)<.9?float3(0,1,0):float3(1,0,0))),up=cross(side,sun);sun=normalize(sun+(side*disc.x+up*disc.y)*(k_reach.w*sqrt(along)));
    float reach=min(k_reach.x,k_strength.z*d/g_right.w),taken=0;float3 start=ViewPosition(p,d)+normal*d*(.0005+.001*(1-facing)),upward=ToView(float3(0,0,1)),own=t5[p].rgb;
    float smooth=1-t8.SampleLevel(g_linear,(p+.5)*g_size.zw,0);if((start+sun*reach).z<d*.05)return;
    [loop]for(uint k=0;k<Steps;++k){
        float t=(k+along)/Steps;t=t*t+.004;float3 ray=start+sun*reach*t;float2 q=round(PixelOf(ray));if(any(q<0)||any(q>=g_size.xy))break;if(all(q==float2(p)))continue;
        float behind=ray.z-t0[uint2(q)];if(behind<=d*.0004||behind>=k_reach.y*lerp(.3,1,sqrt(t)))continue;
        float leaf=1-t8.SampleLevel(g_linear,(q+.5)*g_size.zw,0);float3 top=ViewPosition(q,t0[uint2(q)])+upward*(k_reach.z*1.4);float2 at=clamp(round(PixelOf(top)),0,g_size.xy-1);
        float share=t0[uint2(at)]<top.z+k_reach.z*.6?k_strength.x*leaf:0;
        // Thin or low: only close by, where the shadow belongs to its foot.
        float3 other=t5[uint2(q)].rgb;float step_=length(Hue(other)-Hue(own))+abs(dot(other-own,Grey))*.5;
        share=max(share,k_strength.y*smooth*leaf*smoothstep(k_strength.w,k_strength.w*2.5,step_)*saturate(1.6-3*t));
        taken=max(taken,share*(1-t*t));if(taken>=k_strength.x)break;
    }
    u0[p]=saturate(taken)*saturate(facing*8)*(1-smoothstep(i_share.x,i_share.y,d));
}
// t0 distance, t1..t3 shares of sun contact, shadows from afar, foot of things -> c0.xyz, as Untile. The 4x4 window
// is four gathers; most of the picture has no share at all and ends after them.
[numthreads(8,8,1)] void GroundSoft(uint3 id:SV_DispatchThreadID){
    int2 p=id.xy;c0[p]=0;float4 share[3][4];float most=0;float2 at[4];
    [unroll]for(uint n=0;n<4;++n){at[n]=(float2(p)+float2(n&1?1:-1,n>>1?1:-1))*g_size.zw;share[0][n]=t1.GatherRed(g_point,at[n]);share[1][n]=t2.GatherRed(g_point,at[n]);share[2][n]=t3.GatherRed(g_point,at[n]);
        most+=dot(share[0][n]+share[1][n]+share[2][n],1);}
    [branch]if(most<=0)return;float d=t0[p];if(Sky(d))return;
    int2 limit=int2(g_size.xy)-1;float inverse=1/d,weight=1e-3;float2 slope=Slope(p,inverse,limit);float3 sum=0;
    // A gather returns its texels as (0,1) (1,1) (1,0) (0,0).
    [unroll]for(uint k=0;k<4;++k){float2 base=float2(k&1?0:-2,k>>1?0:-2);float4 away=base.x+float4(0,1,1,0),down=base.y+float4(1,1,0,0);
        float4 w=saturate(1.2-abs(1/t0.GatherRed(g_point,at[k])-inverse-(slope.x*away+slope.y*down))*d*100);
        sum+=float3(dot(share[0][k],w),dot(share[1][k],w),dot(share[2][k],w));weight+=dot(w,1);}
    c0[p]=float4(sum/weight,0);
}
// t0 distance, t3 reactive, t4 normals, t5 colour, t6 shares -> c0. The sun is taken out of the light the game gave, so
// a shadow has the tone of the game's own and ends where those begin. r_shade.w: strength at the foot of things.
[numthreads(8,8,1)] void GroundShade(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float4 colour=t5[p];float3 share=t6[p].xyz;if(r_view==13||r_view==15||r_view==16){c0[p]=float4(1-(r_view==13?share.x:r_view==15?share.y:share.z).xxx,colour.a);return;}
    float d=t0[p];[branch]if(!any(share>0)||Sky(d)){c0[p]=colour;return;}
    float3 n=t4[p].xyz*2-1,ambient=max(Ambient(n),.1),sun=max(g_sun_colour.rgb,0)*saturate(dot(n,g_sun.xyz));float lit=r_mask?Sunlit(p,d):1;sun*=lit;float3 rest=ambient/(ambient+sun);
    // In the shade there is no sun to take, but the foot of a wall still sees less of the sky.
    const float white=Pale(colour.rgb);const float3 before=colour.rgb;
    float taken=share.x*Ground(p,colour,lit);colour.rgb*=lerp(1,rest,taken)*(1-taken*i_receive.w*(1-lit));
    // Dark ground lies in shade already and keeps its drawing.
    float hidden=share.z*r_shade.w*Ground(p,colour,lit)*lerp(.4,1,smoothstep(.06,.25,dot(colour.rgb,Grey)));colour.rgb*=1-hidden*float3(.96,1,1);
    colour.rgb*=lerp(1,rest,share.y*Ground(p,colour,lit));
    [branch]if(white>0)colour.rgb=lerp(colour.rgb,SnowLight(before,colour.rgb/max(before,.01)),white);c0[p]=colour;
}

// ---- the foot of low things ----
// Crates, barrels, posts and tents are lower than the clearance of the occlusion, so nothing told them from the
// ground around them. Here what rises a little close by takes some of the sky from flat ground, on every side and
// in shade too, with the rule of SunRay for leaves and tufts. r_shade: reach, least rise, most rise (units), strength.
// t0 distance, t4 normals, t5 colour, t8 crowns -> u0 share of the sky that is hidden
[numthreads(8,8,1)] void FootRay(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float d=t0[p];u0[p]=0;if(Sky(d)||d>=i_share.y)return;
    float flat=smoothstep(.45,.8,t4[p].z*2-1),smooth=1-t8.SampleLevel(g_linear,(p+.5)*g_size.zw,0);if(flat*smooth<=.01)return;
    float reach=min(r_shade.x*g_right.w/d,64);if(reach<1.5)return;
    float turn=((((p.x+p.y)&3)<<2)+(p.x&3)+.5)/16,along=(((p.y-p.x)&3)+.5)/4,sum=0;float3 centre=ViewPosition(p,d),upward=ToView(float3(0,0,1)),own=t5[p].rgb,face=ToView(normalize(t4[p].xyz*2-1));
    [loop]for(uint k=0;k<12;++k){
        // A ring in the plane of the ground: seen flat it stays round on the ground, not in the picture.
        float2 way;sincos((k+turn)*Pi/6,way.y,way.x);float far_=r_shade.x*sqrt((frac(k*.618+along)+.08)/1.08);
        float2 q=round(PixelOf(centre+ToView(float3(way*far_,0))));if(any(q<0)||any(q>=g_size.xy)||all(q==float2(p)))continue;
        float z=t0[uint2(q)];if(Sky(z))continue;float3 delta=ViewPosition(q,z)-centre;
        // Above the ground and above its slope: on a rock the next point uphill is no thing that stands there.
        float rise=min(dot(delta,upward),dot(delta,face));
        [branch]if(rise<=r_shade.y||rise>=r_shade.z*2)continue;  // open ground, most of the picture
        // What hides the ground from the camera stands before it: its foot is nearer than the point that is seen.
        float2 other_=ToWorld(delta).xy;float near=saturate(2-1.4*length(other_)/r_shade.x);
        float leaf=1-t8.SampleLevel(g_linear,(q+.5)*g_size.zw,0);float3 other=t5[uint2(q)].rgb;float step_=length(Hue(other)-Hue(own))+abs(dot(other-own,Grey))*.5;
        sum+=smoothstep(r_shade.y,r_shade.y*3,rise)*(1-smoothstep(r_shade.z,r_shade.z*2,rise))*near*leaf*smoothstep(k_strength.w,k_strength.w*2.5,step_)*(1.25-far_/r_shade.x);
    }
    u0[p]=(1-exp(-sum*.65))*flat*smooth*(1-smoothstep(i_share.x,i_share.y,d));
}
// ---- shadows from afar ----
// The game gives trees no shadow once they are cards, and nothing one behind the end of its shadow range.
// Here a ray goes from the ground towards the sun and looks for something in the picture that stands in its way.
// Where the game still draws its own shadow there is no sun left to take, so one goes over into the other.
// k_reach: length, thickness of what shades, least height (units), strength. k_strength.xy: from where it comes in, i_share.xy: where it goes.
// t0 distance, t4 normals, t8 crowns -> u0 share of the sun that is taken
[numthreads(8,8,1)] void FarRay(uint3 id:SV_DispatchThreadID){
    const uint Steps=16;uint2 p=id.xy;float d=t0[p];u0[p]=0;if(Sky(d)||d<=k_strength.x||d>=i_share.y)return;
    float3 normal=ToView(t4[p].xyz*2-1),sun=ToView(g_sun.xyz);float facing=dot(normal,sun);if(facing<=0||g_sun.z<=.05)return;
    float crown=t8.SampleLevel(g_linear,(p+.5)*g_size.zw,0);if(crown>=.95)return;
    // A low sun would need a ray across half the map: the shadow is cut instead.
    float reach=min(k_reach.x,k_reach.x*.6428/g_sun.z),from=k_reach.z/g_sun.z,along=((((p.x+p.y)&3)<<2)+(p.x&3)+.5)/16;
    float3 start=ViewPosition(p,d)+normal*d*.0008;float least=max(k_reach.z*.3,d*.0012),taken=0;
    [loop]for(uint k=0;k<Steps;++k){
        float t=(k+along)/Steps,far_=from+(reach-from)*t;float3 ray=start+sun*far_;if(ray.z<d*.05)break;
        float2 q=round(PixelOf(ray));if(any(q<0)||any(q>=g_size.xy))break;if(all(q==float2(p)))continue;
        float behind=ray.z-t0[uint2(q)];if(behind<=least||behind>=k_reach.y)continue;
        // Nothing beyond the edge of the picture can shade, so a shadow goes before its tree leaves it.
        float2 rim=min(q,g_size.xy-1-q)*g_size.w;
        taken=saturate(min(rim.x,rim.y)*20)*saturate(5-5*t)*saturate((k_reach.y-behind)/(k_reach.y*.3));if(taken>0)break;
    }
    u0[p]=taken*k_reach.w*(1-crown)*saturate(facing*8)*smoothstep(k_strength.x,k_strength.y,d)*(1-smoothstep(i_share.x,i_share.y,d));
}

// ---- shadows of clouds ----
// Uses the constants of Relight: r_shade = most of the sun a cloud takes, 1/size (1/units),
// share of the ground in shade, softness; r_relief.xy = way of the wind so far, in sizes,
// r_relief.z = share by the light of the map (CloudLight).
// Four layers of noise, turned against each other and carried at different speeds, so
// a cloud slowly changes its form and nothing repeats. The mean of the sum is .5.
float2 Turn(float2 p,float c,float s){return float2(p.x*c-p.y*s,p.x*s+p.y*c);}
// Share of the ground a cloud covers, on the plane the sun shines through at height 0.
float CloudCover(float2 at,bool fine){
    float2 q=Turn(at*r_shade.y,.829,.559),w=Turn(r_relief.xy,.829,.559);
    float2 bend=float2(Value(q*.71-w*.8+31.7),Value(Turn(q,.6,.8)*.77-Turn(w,.6,.8)*.85+7.9))-.5;q+=bend*1.1;
    float n=Value(q-w)*.66+Value(Turn(q,.454,.891)*2.13-Turn(w,.454,.891)*2.3+3.3)*.25+(fine?Value(Turn(q,-.31,.951)*4.7-Turn(w,-.31,.951)*5.2+11.1):.5)*.09;
    // The threshold for a share of the ground, from the measured spread of the sum.
    float centre=.5+(.5-r_shade.z)*.46;return smoothstep(centre-r_shade.w,centre+r_shade.w,n);
}
RWTexture2D<float2> m0:register(u0);
static const float CloudGrid=512,CloudWide=4;
// The pattern once per frame on the ground around the point looked at, x in fine cells
// (r_far.z), y four times as wide. The cells lie fixed in the world, so a moving camera moves no cloud.
[numthreads(8,8,1)] void CloudMap(uint3 id:SV_DispatchThreadID){
    [branch]if(r_relief.z<=0){m0[id.xy]=0;return;}float2 cell=id.xy+.5-CloudGrid/2;
    m0[id.xy]=float2(CloudCover((floor(r_far.xy/r_far.z)+cell)*r_far.z,true),CloudCover((floor(r_far.xy/(r_far.z*CloudWide))+cell)*r_far.z*CloudWide,false));
}
// t0 distance, t4 normals, t5 colour, t6 pattern -> c0, in alpha the share of the sun taken (on12_fsr_still.hlsl).
// Follows the ground along the direction of the sun. Only sunlight is taken, in the tone of the game: shade stays.
// The last pass: what it does to the picture is a plain factor, which a still view can take out again.
[numthreads(8,8,1)] void CloudShadow(uint3 id:SV_DispatchThreadID){
    uint2 p=id.xy;float4 colour=t5[p];float d=t0[p],day=r_relief.z;c0[p]=float4(r_view==14?0:colour.rgb,0);[branch]if(Sky(d)||day<=0)return;
    float3 at=g_eye.xyz+ToWorld(ViewPosition(p,1))*d;at.xy-=g_sun.xy/g_sun.z*at.z;
    float2 near=at.xy-floor(r_far.xy/r_far.z)*r_far.z,wide=at.xy-floor(r_far.xy/(r_far.z*CloudWide))*r_far.z*CloudWide;near/=r_far.z*CloudGrid;wide/=r_far.z*CloudWide*CloudGrid;
    float edge=max(abs(near.x),abs(near.y)),end=max(abs(wide.x),abs(wide.y)),cover=0;
    [branch]if(edge<.5)cover=t6.SampleLevel(g_linear,near+.5,0).x;[branch]if(edge>.4)cover=lerp(cover,t6.SampleLevel(g_linear,wide+.5,0).y,smoothstep(.4,.48,edge));
    // Too small for the pixels of slanted ground, or beyond the pattern: slowly to their mean, so there is no edge and no shimmer.
    cover=lerp(cover,r_shade.z,max(smoothstep(.12,.5,d/g_right.w*5*r_shade.y),smoothstep(.38,.48,end)));
    if(r_view==14){c0[p]=float4((cover*day).xxx,0);return;}[branch]if(cover<=.002)return;
    // The share of the sun in the light on open ground (r_ambient[0], CloudTaken in remaster_effects.cpp), for all surfaces turned
    // to the sun. Taken per normal it would follow every blade of grass and shimmer when the camera moves.
    float3 n=t4[p].xyz*2-1;int2 limit=int2(g_size.xy)-1;[unroll]for(uint k=0;k<4;++k){int2 q=clamp(int2(p)+(int2(k&1,k>>1)*2-1)*3,0,limit);n+=(t4[q].xyz*2-1)*(abs(t0[q]/d-1)<.02);}
    float taken=cover*day*r_shade.x*smoothstep(0,.4,dot(normalize(n+1e-6),g_sun.xyz))*(r_mask?Sunlit(p,d)*(1-CoverOf(colour.a)):1);
    // Sunlit snow is far brighter than the picture can show: the same share taken from it leaves it white, not grey.
    taken*=1-.75*smoothstep(.62,.92,min(colour.r,min(colour.g,colour.b)));
    c0[p]=float4(colour.rgb*(1-taken*r_ambient[0].rgb),taken);
}

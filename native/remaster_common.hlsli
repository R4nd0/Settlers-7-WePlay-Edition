// Shared bindings of every remaster stage (see FrameConstants in remaster_graph.h).
cbuffer FrameConstants:register(b0){
    float4 g_size,g_depth,g_ray,g_right,g_up,g_forward,g_eye,g_sun,g_sun_colour;
    uint g_index,g_flags,g_depth_flags,g_ran;
};
SamplerState g_point:register(s0);SamplerState g_linear:register(s1);
// Linear view distance along the camera axis (game units); the far distance for sky and unusable depth.
float ViewDistance(float device){float d=g_depth.y/(device-g_depth.x);return device==g_depth.w||!(d>0)||d>=g_depth.z?g_depth.z:d;}
// View space: x right, y up, z forward. The pixel is an integer texel index.
float3 ViewPosition(float2 pixel,float distance){return float3(g_ray.xy*pixel+g_ray.zw,1)*distance;}
float2 PixelOf(float3 view){return (view.xy/view.z-g_ray.zw)/g_ray.xy;}
float3 ToWorld(float3 v){return v.x*g_right.xyz+v.y*g_up.xyz+v.z*g_forward.xyz;}
float3 ToView(float3 w){return float3(dot(w,g_right.xyz),dot(w,g_up.xyz),dot(w,g_forward.xyz));}
bool Sky(float distance){return distance>=g_depth.z*.999;}
// Interleaved gradient noise (Jimenez 2014), shifted each frame for the temporal upscaler.
float Noise(uint2 pixel,float shift){return frac(52.9829189*frac(dot(float2(pixel)+5.588238*float(g_index%64)+shift,float2(.06711056,.00583715))));}
// The scene colour is display encoded; shading terms are applied in approximate linear light.
float3 ToLinear(float3 c){return pow(max(c,0),2.2);}
float3 ToDisplay(float3 c){return pow(max(c,0),1/2.2);}
// With a sun mask the alpha of the scene colour holds two values (on12_sun_mask_pass.h): the game's own
// shadow result, 1 = sunlit, plus twice the cover in steps of 1/63: how much of the pixel belongs to
// smoke, fog, fire or falling water in front of the surface whose depth it has.
float LitOf(float a){return saturate(a-2*floor(a*.5));}
float CoverOf(float a){return saturate(floor(a*.5)/63);}
// Smooth random values without a period.
float Lattice(int2 p){uint n=uint(p.x)*1597334677u^uint(p.y)*3812015801u;n=(n^(n>>15))*2246822519u;return float((n^(n>>13))&65535u)/65535.;}
float Value(float2 p){int2 i=int2(floor(p));float2 f=p-i;f=f*f*(3-2*f);return lerp(lerp(Lattice(i),Lattice(i+int2(1,0)),f.x),lerp(Lattice(i+int2(0,1)),Lattice(i+int2(1,1)),f.x),f.y);}

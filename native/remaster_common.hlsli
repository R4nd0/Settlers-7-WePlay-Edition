// Shared bindings of every remaster stage (see FrameConstants in remaster_graph.h).
cbuffer FrameConstants:register(b0){
    float4 g_size,g_depth,g_ray,g_right,g_up,g_forward,g_eye,g_sun,g_sun_colour;
    uint g_index,g_flags,g_depth_flags,g_ran;
    float4 g_air_map;
};
SamplerState g_point:register(s0);SamplerState g_linear:register(s1);
// Linear view distance along the camera axis (game units); the far distance for sky and unusable depth.
float ViewDistance(float device){float d=g_depth.y/(device-g_depth.x);return device==g_depth.w||!(d>0)||d>=g_depth.z?g_depth.z:d;}
// View space: x right, y up, z forward. The pixel is an integer texel index.
float3 ViewPosition(float2 pixel,float distance){return float3(g_ray.xy*pixel+g_ray.zw,1)*distance;}
float2 PixelOf(float3 view){return (view.xy/view.z-g_ray.zw)/g_ray.xy;}
float3 ToWorld(float3 v){return v.x*g_right.xyz+v.y*g_up.xyz+v.z*g_forward.xyz;}
float3 ToView(float3 w){return float3(dot(w,g_right.xyz),dot(w,g_up.xyz),dot(w,g_forward.xyz));}
float3 WorldRay(float2 pixel){return ToWorld(float3(g_ray.xy*pixel+g_ray.zw,1));}
// Share of a surface that the haze of the map leaves visible, 1 without haze. The game lays haze over the
// finished surfaces; this is the formula of its own program (Fog.inc), so what happens to the light of a
// surface afterwards can stop where the surface is no longer seen.
float Seen(float2 pixel,float distance){
    if(!(g_air_map.x>0||g_air_map.w>0))return 1;
    float3 way=WorldRay(pixel)*(distance*g_forward.w);float path=length(way),rise=g_air_map.z*way.z;
    float open=saturate(exp2(g_air_map.y-(abs(rise)>1e-4?(1-exp(-rise))/rise:1)*path*g_air_map.x));
    return lerp(exp(-g_air_map.w*path),1,open);
}
// The same as strength of the passes: slight haze, as clear maps have it, changes nothing.
float SeenShare(float2 pixel,float distance){return smoothstep(.1,.6,Seen(pixel,distance));}
bool Sky(float distance){return distance>=g_depth.z*.999;}
// Interleaved gradient noise (Jimenez 2014), shifted each frame for the temporal upscaler.
float Noise(uint2 pixel,float shift){return frac(52.9829189*frac(dot(float2(pixel)+5.588238*float(g_index%64)+shift,float2(.06711056,.00583715))));}
// The scene colour is display encoded; shading terms are applied in approximate linear light.
float3 ToLinear(float3 c){return pow(max(c,0),2.2);}
float3 ToDisplay(float3 c){return pow(max(c,0),1/2.2);}

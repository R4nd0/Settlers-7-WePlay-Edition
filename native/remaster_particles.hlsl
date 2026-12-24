// Remaster smoke, dust and mist (docs/REMASTER-PARTICLES.md). Own code only.
//
// tools/remaster/particles.py compiles this for the billboard particles of the
// game. Inputs are what the game's own vertex program hands over; all textures
// and constants are the game's. Lengths are centimetres.
#ifndef SOFT
#define SOFT 1
#endif
#ifndef WIDTH
#define WIDTH 250.0f        // longest fade in front of ground and walls that is ours
#endif
#ifndef STRETCH
#define STRETCH 8.0f        // our fade against the one of the game (6 or 30 for smoke and dust)
#endif
sampler2D g_Distance : register(s0);     // distance along the camera axis / far distance
sampler2D g_Puff     : register(s1);

float4 g_Camera  : register(c0);         // near plane size, near, far
float4 g_Sun     : register(c6);
float4 g_Sky     : register(c8);
float4 g_Depth   : register(c72);        // the game's own fade: 1 / (length / far distance)
float4 g_Lit     : register(c74);        // x: takes the light of the scene

struct ParticleIn
{
    float4 color         : COLOR0;
    float4 texcoord      : TEXCOORD0;    // two frames of the animation
    float4 screen        : TEXCOORD1;    // clip position x, y, blend of the frames, clip w
    float3 transmittance : TEXCOORD2;
    float3 inscatter     : TEXCOORD3;
};

float4 Puff(float4 uv, float blend) { return lerp(tex2D(g_Puff, uv.xy), tex2D(g_Puff, uv.zw), blend); }

float4 Particle(ParticleIn i) : COLOR
{
    float4 color = i.color * Puff(i.texcoord, i.screen.z);
    if (g_Lit.x > 0)
        color.rgb *= g_Sky.rgb + g_Sun.rgb * .71f;
#if SOFT
    float2 at = i.screen.xy / i.screen.w * float2(.5f, -.5f) + .5f;
    float gap = tex2Dlod(g_Distance, float4(at, 0, 0)).r - i.screen.w / g_Camera.w;
    // Smoke, dust and mist take the light of the scene; flames and sparks do not and keep the
    // fade of the game, else a fire in front of a wall would go out. Never shorter than the game's.
    float scale = g_Lit.x > 0 ? min(g_Depth.x, max(g_Depth.x / STRETCH, g_Camera.w / WIDTH)) : g_Depth.x;
    float fade = saturate(gap * scale);
    color.a *= fade * fade * (3 - 2 * fade);
#endif
    color.rgb = color.rgb * i.transmittance + i.inscatter;
    return color;
}

// Remaster roads, paths and yards (docs/REMASTER-ROADS.md). Own code only.
//
// tools/remaster/roads.py compiles this on the player's PC between the helper
// functions and the pixel programs of the player's own shader source, as
// remaster_material.hlsl does. All strengths 0 and the normal map gain 1: the same result as the original.
sampler2D g_RoadDetail : register(s11);  // slope (-dh/du, +dh/dv), tone, height; mean .5
float4 g_Road       : register(c200);    // slope, tone, wheel ruts, small shadows
float4 g_RoadPaving : register(c201);    // relief of the painted stones, their contrast, gain of the game's normal map, tone calm
float4 g_RoadEdge   : register(c202);    // border: height, sharpness; 1 = full level, 0 = light level

// The strip in the mask pictures, .125 a metre: its middle, the wheels beside it, the width of one rut.
#define ROAD_CENTRE .247f
#define ROAD_TRACK .075f
#define ROAD_WHEEL .017f

static float3 s_Bump = 0;     // world space, added to the normal
static float  s_Relief = 1;   // slope of the game's own normal map
static float  s_Tone = 1;
static float  s_Open = 1;     // sky light in joints and ruts
static float  s_Sun = 1;      // small shadows
static float  s_Height = 0;   // -1 to 1
static float  s_Near = 0;     // 1 near, 0 far: the border gets its softness back

float3 RoadNormal(float3 n) { return normalize(float3(n.xy * s_Relief + s_Bump.xy, n.z)); }
// Sky light has no direction in these programs; a share of the slope toward the sun keeps relief in the shade.
float RoadSky() { return s_Open * (1 + .4f * dot(s_Bump.xy, g_PSSunDirection.xy)); }
float3 RoadAmbient() { return GetAmbientLight() * RoadSky(); }
float3 RoadAmbient(float3 n) { return GetAmbientLight(n); }
float3 RoadDiffuse(float3 n) { return GetDiffuseLight(RoadNormal(n)) * s_Sun; }
float3 RoadDiffuse(float3 l, float3 n) { return GetDiffuseLight(l, RoadNormal(n)) * s_Sun; }
float3 RoadGroundAmbient(float m) { return GetTerrainAmbientLight(m) * RoadSky(); }
float3 RoadGroundDiffuse(float3 l, float3 n, float m) { return GetTerrainDiffuseLight(l, RoadNormal(n), m) * s_Sun; }

// The tone moves the lightness; the colourfulness follows it only in part, or light spots of soil look orange.
float3 RoadFog(float4 fog, float3 c)
{
    c *= s_Tone;
    float grey = dot(c, float3(.299f, .587f, .114f));
    return ApplySimpleFog(fog, max(0, lerp(grey, c, pow(s_Tone, -g_RoadPaving.w))));
}

// Turned by an integer matrix: with p at 8 repeats per tile of 32 m every size repeats a whole number of times.
float2 RoadTurn(float2 p) { return float2(p.x + 2 * p.y, p.y - 2 * p.x) * .125f; }
float4 RoadBack(float4 b) { return float4(float2(b.x + 2 * b.y, b.y - 2 * b.x) * .4472f, b.zw); }

// Trodden earth at p (4 m units, x and y of the world). ground: strength.
void RoadGround(float2 p, float ground, float4 rut)
{
    float2 dx = ddx(p), dy = ddy(p);
    float pixel = 4 * sqrt(max(dot(dx, dx), dot(dy, dy)));       // metres
    s_Near = 1 - smoothstep(.09f, .26f, pixel);
    float4 a = (tex2D(g_RoadDetail, p * .5f) - .5f) * 2;
    float4 b = RoadBack((tex2D(g_RoadDetail, RoadTurn(p)) - .5f) * 2);
    float4 d = a + b * .7f;
    [branch] if (g_RoadEdge.z > .5f)
    {
        // Grain for the near zoom, and short shadows of the stones toward the sun.
        float4 c = (tex2Dgrad(g_RoadDetail, p.yx * 1.5f, dx.yx * 1.5f, dy.yx * 1.5f) - .5f) * 2;
        d += float4(-c.y, -c.x, c.zw) * float4(.55f, .55f, .5f, .35f) * (1 - smoothstep(.012f, .05f, pixel));
        float2 way = g_PSSunDirection.xy / max(length(g_PSSunDirection.xy), .001f);
        float top = max(tex2Dgrad(g_RoadDetail, (p + way * .008f) * .5f, dx * .5f, dy * .5f).w - .04f,
                        tex2Dgrad(g_RoadDetail, (p + way * .018f) * .5f, dx * .5f, dy * .5f).w - .09f);
        s_Sun = 1 - saturate((top * 2 - 1 - a.w) * 1.6f) * g_Road.w * ground * (1 - smoothstep(.02f, .08f, pixel));
    }
    d = d * ground;
    // Wheels press the grain flat and leave their own walls.
    d.xyz *= 1 - .45f * rut.z;
    s_Bump = float3(d.x, -d.y, 0) * g_Road.x + float3(rut.xy, 0);
    s_Tone = max(.3f, 1 + d.z * g_Road.y + .02f * g_Road.x * ground + rut.w);
    s_Open = 1 - .22f * rut.z;
    s_Height = d.w;
}

// The stones of all painted road pictures are greyer than the sand between them, on dark and on
// light ones. x: how grey against the mean, y: lightness against the mean.
float2 RoadStone(float3 c, float3 mean)
{
    float a = (c.r - c.b) / (c.r + c.b + .02f), b = (mean.r - mean.b) / (mean.r + mean.b + .02f);
    return float2(clamp(1 - a / max(b, .03f), -.8f, .8f), dot(c, float3(.299f, .587f, .114f)) / dot(mean + .01f, float3(.299f, .587f, .114f)) - 1);
}

void RoadPainted(sampler2D from, float2 p, float2 across, float on)
{
    float2 dx = ddx(p), dy = ddy(p);
    float pixel = sqrt(max(dot(dx, dx), dot(dy, dy)));
    // The smallest level is the mean of the picture. It also tells earth (very yellow) from paving.
    float3 mean = tex2Dlod(from, float4(p, 0, 9)).rgb;
    float earth = smoothstep(.44f, .50f, (mean.r - mean.b) / (mean.r + .001f));

    // Wheel ruts: two hollows along the road. The strip lies in the upper part of the mask, a round end piece below.
    float2 vx = ddx(across), vy = ddy(across);
    float turn = dx.x * dy.y - dx.y * dy.x;
    float2 side = float2(vx.y * dy.y - vy.y * dx.y, vy.y * dx.x - vx.y * dy.x) * (turn < 0 ? -1 : 1);
    side /= max(length(side), 1e-9f);
    float4 wide = (tex2Dlod(g_RoadDetail, float4(RoadTurn(p), 0, 4)) - .5f) * 2;
    float at = across.y - ROAD_CENTRE + wide.w * .012f, track = (abs(at) - ROAD_TRACK) / ROAD_WHEEL;
    float deep = exp(-track * track) * (across.y < .49f) * saturate(.75f + wide.z * .9f) * (.25f + .75f * earth);
    deep *= g_Road.z * on * (1 - smoothstep(.02f, .075f, pixel));
    // Walls: the slope of the hollow. Tone: a dark floor between lighter rims, zero on average.
    float wall = track * (at < 0 ? -1 : 1) * deep;
    float rim = exp(-(abs(track) - 1.9f) * (abs(track) - 1.9f) * 2.5f) * (across.y < .49f) * g_Road.z * on * (1 - smoothstep(.02f, .075f, pixel)) * earth;
    RoadGround(p, on * lerp(.3f, 1, earth), float4(side * wall * -.55f, deep, rim * .10f - deep * .13f));

    // Relief of the painted stones: height is greyness, slope its differences.
    float reach = max(2.f / 512, pixel * .75f), stones = on * g_RoadPaving.x * (1 - smoothstep(.012f, .05f, pixel));
    float2 here = RoadStone(tex2D(from, p).rgb, mean);
    float2 slope = float2(RoadStone(tex2Dgrad(from, p + float2(reach, 0), dx, dy).rgb, mean).x - RoadStone(tex2Dgrad(from, p - float2(reach, 0), dx, dy).rgb, mean).x,
                          RoadStone(tex2Dgrad(from, p + float2(0, reach), dx, dy).rgb, mean).x - RoadStone(tex2Dgrad(from, p - float2(0, reach), dx, dy).rgb, mean).x);
    s_Bump.xy -= slope * stones;
    s_Tone = max(.3f, s_Tone + (here.y * lerp(1, .45f, saturate(-here.x * 4)) - .16f * saturate(-here.x) + .02f) * g_RoadPaving.y * on);
    s_Open *= 1 + min(0, here.x) * .35f * stones * (1 - earth);
    s_Height += here.x * .5f * on;
}

// Higher parts reach further into the grass, and the border gets firm near by. 0 and 1 stay.
float RoadAlpha(float a, float share)
{
    a = saturate(a);
    float2 k = g_RoadEdge.xy * (s_Near * share);
    a = saturate(a + s_Height * k.x * a * (1 - a) * 4);
    return saturate((a - .5f) * (1 + 2 * k.y) + .5f);
}

#ifndef ROAD_STRIP
// The game adds the difference of the picture from grey to the colour of the yard. A share of its lightness more:
// joints and stones stand out. The smallest level is the mean, so the colour of the yard stays.
float4 RoadYardColor(float4 picture, float2 p)
{
    float3 mean = tex2Dlod(g_BaseMap, float4(p, 0, 9)).rgb;
    float more = dot(picture.rgb - mean, float3(.299f, .587f, .114f)) * g_RoadPaving.y * .9f;
    return g_DecalColor + float4(more.xxx, 0);
}
#define g_DecalColor RoadYardColor(Color, _Input.m_TexCoord)
#endif
#define GetAmbientLight RoadAmbient
#define GetDiffuseLight RoadDiffuse
#define GetTerrainAmbientLight RoadGroundAmbient
#define GetTerrainDiffuseLight RoadGroundDiffuse
#define ApplySimpleFog RoadFog

//ENTRIES
#ifdef ROAD_STRIP
// A marked road (planned, selected, blocked) stays the game's.
float RoadOn() { return dot(abs(g_ColorMark.rgb), 1) < .002f; }
float4 RoadInner(m_FogValues i) : COLOR
{
    float on = RoadOn();
    RoadPainted(g_InnerDiffuseMap, i.m_TexCoord0.zw, i.m_TexCoord1.xy, on);
    float4 c = PS_MainInner(i);
    c.a = RoadAlpha(tex2D(g_InnerMaskMap, i.m_TexCoord1.xy).r, .5f * on) * i.m_TexCoord1.z;
    return c;
}
float4 RoadOuter(m_FogValues i) : COLOR
{
    float on = RoadOn();
    RoadPainted(g_OuterDiffuseMap, i.m_TexCoord0.zw, i.m_TexCoord1.xy, on);
    float4 c = PS_MainOuter(i);
    c.a = RoadAlpha(tex2D(g_OuterMaskMap, i.m_TexCoord1.xy).r, on) * i.m_TexCoord1.z;
    return c;
}
#else
// Yards: the same ground at the same place, the relief of the game's own stones deeper.
#define ROAD_YARD(name, input, original) \
float4 name(input i) : COLOR \
{ \
    RoadGround(i.m_TexCoord, .4f, 0); \
    s_Relief = g_RoadPaving.z; \
    float4 c = original(i); \
    c.a = RoadAlpha(c.a, 1); \
    return c; \
}
ROAD_YARD(RoadYard, PSDecalIn, PSDecalMain)
ROAD_YARD(RoadYardBump, PSDecalBumpIn, PSDecalBumpMain)
ROAD_YARD(RoadYardParallax, PSDecalParallaxIn, PSDecalParallaxMain)
// Floors with a picture of their own: no place in the world to lay grain on, only their relief.
float4 RoadFloorBump(PSDetailDecalBumpIn i) : COLOR { s_Relief = g_RoadPaving.z; return PSDetailDecalBumpMain(i); }
float4 RoadFloorParallax(PSDetailDecalParallaxIn i) : COLOR { s_Relief = g_RoadPaving.z; return PSDetailDecalParallaxMain(i); }
#endif

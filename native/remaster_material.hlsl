// Remaster materials (docs/REMASTER-MATERIALS.md). Own code only.
//
// tools/remaster/materials.py compiles this on the player's PC between the
// helper functions and the pixel programs of the player's own shader source.
// From here on the programs of the game call the functions below instead of
// their helpers of the same name; everything else in them stays as it is.
// All strengths 0: the same result as the original program.
sampler2D g_RemasterDetail : register(s12);  // xy slope (-dh/du, +dh/dv), z albedo, w open sky; mean .5
float4 g_RemasterRock  : register(c216);     // slope, albedo, cavity, second scale
float4 g_RemasterStone : register(c217);     // normal sharpening, highlight, sky reflection, highlight filter

static float3 s_Bump = 0;      // world space, added to the normal
static float  s_Albedo = 1;
static float  s_Cavity = 1;    // ambient light only
static float3 s_Sky = 0;

float3 RemasterBump(float3 n)
{
    return normalize(n + s_Bump - n * dot(n, s_Bump));
}

void RemasterSurface(float4 d, float3 bump)
{
    s_Bump = bump * g_RemasterRock.x;
    // Tilted normals catch less light on average; the slope share gives that back.
    s_Albedo = max(0, 1 + .011f * g_RemasterRock.x + (d.z - .5f) * 2 * g_RemasterRock.y);
    s_Cavity = max(0, 1 + (d.w - .5f) * 2 * g_RemasterRock.z);  // mean 1: no darker rock
}

// Two sizes of the same texture hide its repeat; the larger one is turned by swapping the axes.
float4 RemasterFetch(float2 uv)
{
    float4 a = tex2D(g_RemasterDetail, uv), b = tex2D(g_RemasterDetail, uv.yx * .231f + .37f);
    float4 s = float4(a.xy * 2 - 1, a.zw - .5f), t = float4(1 - b.yx * 2, b.zw - .5f);
    float4 r = s + t * g_RemasterRock.w;
    return float4(r.xy, r.zw + .5f);
}

// Surfaces with their own texture coordinates: the frame of the normal map.
void RemasterRockUV(float2 uv, float3 tangent, float3 binormal)
{
    float4 d = RemasterFetch(uv);
    RemasterSurface(d, tangent * d.x + binormal * d.y);
}

// Surfaces textured from three sides in world space (metres, z up).
void RemasterRockWorld(float3 p, float3 weight)
{
    p *= float3(1, 1, 1.7f) / 6;  // layers lie flat
    float4 x = RemasterFetch(p.yz), y = RemasterFetch(p.xz), z = RemasterFetch(p.xy);
    float3 bump = float3(0, x.x, -x.y) * weight.x + float3(y.x, 0, -y.y) * weight.y + float3(z.x, -z.y, 0) * weight.z;
    RemasterSurface(x * weight.x + y * weight.y + z * weight.z, bump);
}

float3 RemasterAmbient(float3 n) { return GetAmbientLight(RemasterBump(n)) * (s_Albedo * s_Cavity); }
float3 RemasterAmbient() { return GetAmbientLight(); }
float3 RemasterDiffuse(float3 l, float3 n) { return GetDiffuseLight(l, n); }
float3 RemasterDiffuse(float3 n) { return GetDiffuseLight(RemasterBump(n)) * s_Albedo; }

#ifdef REMASTER_STONE
// Stronger relief from the shipped normal map: its slope grows, the surface itself stays.
float3 RemasterNormal(float2 uv, float3 t, float3 b, float3 n)
{
    float3 r = GetWorldSpaceNormal(uv, t, b, n), g = normalize(n);
    return normalize(r + (r - g * dot(r, g)) * g_RemasterStone.x);
}
float3 RemasterNormal(float2 uv, float3 t, float3 b, float3 n, float3 m) { return GetWorldSpaceNormal(uv, t, b, n, m); }

// The mask is both amount and smoothness. A smoother point gets a smaller and
// brighter highlight; normals that change within a pixel widen it again, so
// it cannot sparkle. Sun side only.
float3 RemasterSpecular(float intensity, float exponent, float3 light, float3 view, float3 n)
{
    float3 old = GetSpecularLight(intensity, exponent, light, view, n);
    float gloss = saturate(intensity);
    float3 dx = ddx(n), dy = ddy(n), h = normalize(view + light);
    float width = 2 / (lerp(8, 70, sqrt(gloss)) + 2);
    width = min(1, width + min(.35f, (dot(dx, dx) + dot(dy, dy)) * g_RemasterStone.w));
    float power = 2 / width - 2;
    float fresnel = pow(1 - saturate(dot(view, h)), 5), edge = pow(1 - saturate(dot(view, n)), 5);
    float3 now = gloss * (power + 8) / 16 * pow(saturate(dot(n, h)), power + .01f) * saturate(dot(n, light) * 4) * (1 + 2 * fresnel) * g_PSSunSpecularColor.rgb;
    s_Sky = GetAmbientLight(reflect(-view, n)) * (gloss * (.15f + edge)) * g_RemasterStone.z;
    return lerp(old, now, g_RemasterStone.y);
}
float3 RemasterSpecular(float i, float e, float3 l, float3 v, float3 n, float3 c) { return GetSpecularLight(i, e, l, v, n, c); }
float3 RemasterSpecular(float i, float e, float3 v, float3 n) { return RemasterSpecular(i, e, g_PSSunDirection.xyz, v, n); }

float3 RemasterColor(float3 c, float3 o, float3 a, float3 d, float3 s) { return GetColor(c, o, a, d, s); }
float3 RemasterColor(float3 c, float3 o, float3 a, float3 d, float3 s, float3 shadow)
{
    // The original keeps a third of the sun's highlight in full shadow.
    float3 lit = (c + o) * (a + d * shadow);
    return saturate(lit + s * lerp(shadow + .333f, shadow, g_RemasterStone.y) + s_Sky * a);
}
#define GetWorldSpaceNormal RemasterNormal
#define GetSpecularLight RemasterSpecular
#define GetColor RemasterColor
#endif
#if defined(REMASTER_GROUND) || defined(REMASTER_TUFT)
// Ground layers. One draw is one material over a tile of 32 m; up to a dozen lie on
// each other, so nothing is read where a layer is not there. The game repeats its
// detail 8 times per tile; every mapping below repeats a whole number of times too.
sampler2D g_RemasterGrass : register(s13);   // as g_RemasterDetail, w height
sampler2D g_RemasterSoil  : register(s14);
float4 g_RemasterMeadow : register(c218);    // slope, tone, height blend, colour border (m)
float4 g_RemasterEarth  : register(c219);
float4 g_RemasterGround : register(c220);    // gain of the game's own detail, second size, soft (snow, sand), warm tips

static float  s_Gain = 1;
static float2 s_Shift = 0;
static float3 s_Tint = 1;
static float  s_Height = 0;    // -1 to 1, times the strength of the height blend

float4 RemasterLayer(sampler2D from, float2 tile, float2 dx, float2 dy)
{
    // 8 m, and turned by an integer matrix 14 m: together they hide the repeat.
    float4 a = tex2Dgrad(from, tile * 4, dx * 4, dy * 4) - .5f;
    float2 r = float2(tile.x + 2 * tile.y, tile.y - 2 * tile.x);
    float4 b = tex2Dgrad(from, r, float2(dx.x + 2 * dx.y, dx.y - 2 * dx.x), float2(dy.x + 2 * dy.y, dy.y - 2 * dy.x)) - .5f;
    // Slopes are (-dh/du, +dh/dv); turn the second one back.
    b.xy = float2(b.x + 2 * b.y, b.y - 2 * b.x) * .4472f;
    return (a + b * g_RemasterGround.y) * 2;
}

void RemasterApply(float4 d, float4 k, float warm)
{
    s_Bump = float3(d.x, -d.y, 0) * k.x;
    s_Albedo = max(.2f, 1 + .035f * k.x + d.z * k.y);
    s_Tint = 1 + float3(.6f, .25f, -1) * (d.z * g_RemasterGround.w * warm);
    s_Height = d.w * k.z;
}
// A colour times 1.2 is lighter and also more colourful, and the light spots of lit soil looked
// orange. The tone moves the lightness; the colourfulness follows it only in part.
#ifndef REMASTER_CALM
#define REMASTER_CALM .6f
#endif
float3 RemasterTone(float3 c)
{
    // The same step is far more visible on bright sand and snow than on grass.
    float tone = lerp(s_Albedo, 1, .6f * smoothstep(.3f, .65f, dot(c, float3(.299f, .587f, .114f))));
    c *= s_Tint * tone;
    return max(0, lerp(dot(c, float3(.299f, .587f, .114f)), c, pow(tone, -REMASTER_CALM)));
}
float3 RemasterTerrainDiffuse(float3 l, float3 n, float m) { return GetDiffuseLight(l, RemasterBump(n)) * m; }
#endif

#ifdef REMASTER_TUFT
// Flat patches of grass that cover most of a meadow. They take the colour of the ground
// below, so they need the same detail in the same place, or they lie on it like felt.
void RemasterTuft(float2 tile)
{
    RemasterApply(RemasterLayer(g_RemasterGrass, tile, ddx(tile), ddy(tile)), g_RemasterMeadow, 1);
}
float3 RemasterFog(float4 fog, float3 colour) { return ApplySimpleFog(fog, RemasterTone(colour)); }
#define ApplySimpleFog RemasterFog
#define GetTerrainDiffuseLight RemasterTerrainDiffuse
#endif

#ifdef REMASTER_GROUND
// detail: 8 repeats per tile. colour: place in the ground colour map.
void RemasterGround(float2 detail, float2 colour, float2 place)
{
    float2 tile = detail / 8, dx = ddx(tile), dy = ddy(tile), cx = ddx(colour);
    float scale = length(cx) / max(length(dx), 1e-9f) / 32;    // colour map per metre
    float level = .5f * log2(max(dot(dx, dx), dot(dy, dy)) * 4096 * 4096 + 1e-9f);
    // The exponent of the highlight names the material: 60 grass and forest, 7 snow, 100 paving, 20 sand and leaves.
    float e = g_SpecularExponent;
    float grass = e > 50 && e < 70, paved = e > 90, soft = e > 6 && e < 8;
    s_Gain = 1 + g_RemasterGround.x * saturate((level - .5f) / 2.5f) * (soft ? g_RemasterGround.z : 1);
    [branch] if (GetAlpha(place) > .004f)
    {
        float4 d, k;
        [branch] if (grass) { d = RemasterLayer(g_RemasterGrass, tile, dx, dy); k = g_RemasterMeadow; }
        else { d = RemasterLayer(g_RemasterSoil, tile, dx, dy); k = g_RemasterEarth * (soft ? g_RemasterGround.z : paved ? .85f : 1); }
        RemasterApply(d, k, grass);
        s_Shift = float2(d.x, -d.y) * (k.w * scale);
    }
}

float4 RemasterBase(float2 uv, float3 modifier)
{
    float4 c = GetBaseColor(uv + s_Shift, modifier);
    return float4(RemasterTone(c.rgb), c.a);
}
// Between two materials the higher parts win; 0 and 1 stay. High parts gain more than low
// parts lose: thinner layers everywhere would uncover the bare colour map below.
float RemasterAlpha(float2 uv) { float a = saturate(GetAlpha(uv)); return saturate(a + (s_Height > 0 ? s_Height : s_Height * .35f) * 4 * a * (1 - a)); }
#undef g_HighPassFactor
#define g_HighPassFactor (PSConstant1.y * s_Gain)
#define GetBaseColor RemasterBase
#define GetAlpha RemasterAlpha
#define GetTerrainDiffuseLight RemasterTerrainDiffuse
#endif
#define GetAmbientLight RemasterAmbient
#define GetDiffuseLight RemasterDiffuse

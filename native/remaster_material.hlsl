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
#define GetAmbientLight RemasterAmbient
#define GetDiffuseLight RemasterDiffuse

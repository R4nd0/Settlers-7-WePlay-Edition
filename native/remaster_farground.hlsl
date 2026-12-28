// Remaster far ground (docs/REMASTER-FARGROUND.md). Own code only.
//
// tools/remaster/farground.py compiles this on the player's PC between the helper functions
// and the pixel programs of the player's own terrain source, as remaster_material.hlsl does.
// From here on the base ground, its distant form, the slope layers and the map edge call the
// functions below. All strengths 0: the same result as the original program.
sampler2D g_FarDetail : register(s11);   // xy slope (-dh/du, +dh/dv), z tone, w wide patches; mean .5
float4 g_FarForm  : register(c196);      // relief of the land, own hummocks, hollows and ridges, steep slopes
float4 g_FarTone  : register(c197);      // x tone of the grain, w share on snow and sand
float4 g_FarRange : register(c198);      // starts at (m), 1 / length (m), share before it
float4 g_FarEdge  : register(c199);      // x mist beyond the map edge, y hummocks on slopes, zw with the next one: height
float4 g_FarMap   : register(c203);      // part of the whole map's textures that the map takes; their width in metres; height = z of the edge * depth + w of it * x + z * y + w (cm)

static float  s_Far = 0;                 // strength at this pixel
static float2 s_Place = 0;               // place on the map, 0 to 1
static float2 s_Slope = 0;               // own hummocks, world space
static float  s_Grain = 0, s_Ridge = 0;

// Seen from above, a steep flank of snow or soil is one long smear of the map's colours. Our picture lies on the flank itself,
// from the three sides by the shares of the slope, 32 m and 8 m wide.
static float3 s_Flank = 0;
static float  s_Rough = 0;
float3 FarSide(float2 uv, float2 dx, float2 dy, float share)
{
    [branch] if (share <= .01f) return 0;
    return ((tex2Dgrad(g_FarDetail, uv, dx, dy).xyz - .5f) * 2.4f + (tex2Dgrad(g_FarDetail, uv * 4 + .37f, dx * 4, dy * 4).xyz - .5f) * 1.0f) * share;
}

float2 FarTurn(float2 v) { return float2(v.x * .8f - v.y * .6f, v.x * .6f + v.y * .8f); }
float2 FarBack(float2 v) { return float2(v.x * .8f + v.y * .6f, v.y * .8f - v.x * .6f); }

// Behind the map's edge its textures hold nothing, or the opposite side where they repeat, and the filter mixes
// that in. Next to the edge the place moves inwards by the width of the filter; four widths further in nothing changes.
float2 FarInside(float2 place)
{
    float2 wide = min(abs(ddx(place)) + abs(ddy(place)) + .5f / 1024, .02f);
    float2 half_ = g_FarMap.x * .5f, far = abs(place - half_), move = max(0, far - half_ + wide + .75f * (half_ - far));
    // Another picture that repeats on purpose is no map; without strength everything is the original.
    return place + (place < half_ ? 1 : -1) * move * (far < half_ + .01f) * saturate(g_FarEdge.x * 1000);
}
// The same step for a picture of a part of the map, whose coordinate runs along the same axes.
float2 FarInsideTile(float2 uv, float2 place)
{
    float2 a = ddx(place), b = ddy(place);
    return uv + (FarInside(place) - place) * (ddx(uv) * a + ddy(uv) * b) / max(a * a + b * b, 1e-16f);
}
// Way to the map's edge in metres, along the nearer axis; beyond the edge the map is mirrored outwards.
float FarRim(float2 place) { float2 rim = min(place, g_FarMap.x - place); return max(0, min(rim.x, rim.y)) * g_FarMap.y; }

// The land's own form over about `reach` metres: the map's normal, read with a wide footprint.
float2 FarForm(float2 offset, float reach)
{
    float2 dx = ddx(s_Place), dy = ddy(s_Place);
    float wide = reach / g_FarMap.y;
    return tex2Dgrad(g_NormalMap, clamp(s_Place + offset * wide, wide, g_FarMap.x - wide), max(abs(dx), float2(wide, 0)), max(abs(dy), float2(0, wide))).ag * 2 - 1;
}

// Meadows 0, slopes 1: 8 and 24 degrees.
float FarSteep(float2 n) { return smoothstep(.02f, .16f, dot(n, n)); }

// place: position on the whole map. distance: along the view axis, in centimetres.
void FarSurface(float2 place, float distance)
{
    s_Place = place;
    float2 m = place * g_FarMap.y;
    // Only the grain of about 2 to 3 pixels, whatever the height of the camera: the picture less the same picture one and a half
    // levels coarser. Anything larger would be a form that the map does not have and that the near ground does not show,
    // so it would come and go with the distance (docs/REMASTER-FARGROUND.md, "Calm from above").
    float4 a = tex2D(g_FarDetail, m / 128), fine = (a - tex2Dbias(g_FarDetail, float4(m / 128, 0, 1.5f))) * 2;
    // The start is moved by up to 35 m from place to place: a circle around the camera would be seen while zooming.
    float metres = distance * .01f + (a.w * 2 - 1) * 35;
    s_Far = lerp(g_FarRange.z, 1, smoothstep(0, 1, saturate((metres - g_FarRange.x) * g_FarRange.y)));
    // The land beyond the map edge has no distance and always the full strength. The last 160 m of the map
    // go there as well, or the edge would show as a line.
    s_Far = lerp(1, s_Far, smoothstep(0, 160, FarRim(place)));
#ifndef FAR_LIGHT
    float3 at = float3(m, -.01f * (g_FarEdge.z * distance + (g_FarEdge.w * m.x + g_FarMap.z * m.y) * 100 + g_FarMap.w)) / 32, ax = ddx(at), ay = ddy(at);
    float3 up = normalize(GetWorldSpaceNormal(place));
    float flank = g_FarEdge.z != 0 && distance < 5e5f ? (1 - smoothstep(.70f, .88f, up.z)) * saturate(g_FarForm.y * 1000) : 0;
    [branch] if (flank > .01f)
    {
        float3 share = pow(max(0, abs(up) - .2f), 3); share /= max(dot(share, 1), 1e-4f);
        float3 x = FarSide(at.yz, ax.yz, ay.yz, share.x), y = FarSide(at.xz, ax.xz, ay.xz, share.y), z = FarSide(at.xy, ax.xy, ay.xy, share.z);
        s_Flank = float3(y.x + z.x, x.x - z.y, x.y + y.y) * flank;
        s_Rough = (x.z + y.z + z.z) * flank;
    }
#endif
    s_Slope = float2(fine.x, -fine.y);
    s_Grain = fine.z;
#ifndef FAR_LIGHT
    // Where the slopes run apart is a ridge, where they meet a hollow. Two widths.
    float2 e = FarForm(float2(1, 0), 10), w = FarForm(float2(-1, 0), 10), s = FarForm(float2(0, 1), 10), n = FarForm(float2(0, -1), 10), mid = (e + w + s + n) * .25f;
    // Only on slopes: on a meadow they would be dark blobs.
    s_Ridge = clamp((e.x - w.x + s.y - n.y) * 1.6f, -1, 1) * FarSteep(mid);
#endif
}

static float3 s_Plain = float3(0, 0, 1);  // the slope as the map has it
float3 FarNormal(float2 place)
{
    float3 n = GetWorldSpaceNormal(FarInside(place));
    s_Plain = n;
#ifndef FAR_LIGHT
    float2 wide = FarForm(0, 30);
#else
    float2 wide = 0;
#endif
    // Steeper than it is, and most of all where it differs from the land around; meadows keep their light.
    float steep = FarSteep(n.xy);
    float2 tilt = n.xy + (((n.xy - wide) * g_FarForm.x + n.xy * g_FarForm.w) * steep + s_Slope * (g_FarForm.y * (1 + steep * g_FarEdge.y))) * s_Far;
    return float3(tilt, n.z) + s_Flank;  // every caller makes it unit length or is one below
}
float3 FarUnitNormal(float2 place) { return normalize(FarNormal(place)); }
// The steeper form must not turn a slope out of the sun that the map leaves in it: whole flanks of snow went slate grey.
float3 FarSun(float3 light, float3 n, float much)
{
    return max(GetTerrainDiffuseLight(light, n, much), GetTerrainDiffuseLight(light, normalize(s_Plain), much) * .66f);
}

float3 FarColour(float3 c)
{
    const float3 eye = float3(.299f, .587f, .114f);
    // Snow and sand are bright: the same step is far more visible there and looks like dirt.
    float share = s_Far * lerp(1, g_FarTone.w, smoothstep(.3f, .6f, dot(c, eye)));
    float tone = max(.3f, 1 + (s_Grain * g_FarTone.x + s_Ridge * g_FarForm.z) * share);
    // The colour stays the map's: soil is soil and grass is grass.
    // Every caller reads the colour before the normal: on snow and ice full forms were black and white speckle.
    float bright = smoothstep(.3f, .6f, dot(c, eye));
    s_Flank *= lerp(1, .38f, bright);
    c *= tone * max(.4f, 1 + s_Rough * lerp(.5f, .12f, bright));
    // The tone moves the lightness; the colourfulness follows it only in part (as RemasterTone).
    return max(0, lerp(dot(c, eye), c, pow(tone, -.6f)));
}
// Tint of the season for this colour of the map (docs/REMASTER-FARGROUND.md, "One colour near and far"). The map is painted
// green where grass grows and red or grey where the soil is bare. The same lines stand in three files: near ground, far
// ground and grass must agree at every place.
float4 g_SeasonBare  : register(c186);   // added to bare ground; w 1: known, 0: the game's own way
float4 g_SeasonGrass : register(c187);
float3 SeasonTint(float3 map)
{
    float high = max(map.r, max(map.g, map.b)), low = min(map.r, min(map.g, map.b));
    float grass = saturate((map.g - map.r) / max(high, .02f) * 2.5f + 1.125f) * smoothstep(.1f, .3f, (high - low) / max(high, .02f));
    return lerp(g_SeasonBare.rgb, g_SeasonGrass.rgb, grass);
}
float4 FarBase(float2 uv, float3 modifier)
{
    float4 c = GetBaseColor(uv, g_SeasonBare.w > 0 ? .5f : modifier);
    c.rgb += SeasonTint(c.rgb) * g_SeasonBare.w;
    return float4(FarColour(c.rgb), c.a);
}
// Sunlit snow keeps its forms instead of being cut off at white: the lines of remaster_material.hlsl.
float3 FarWhite(float4 fog, float3 c)
{
    float most = max(c.r, max(c.g, c.b)), pale = smoothstep(.72f, .84f, min(c.r, min(c.g, c.b)) / max(most, .01f)) * smoothstep(.7f, .9f, most);
    return ApplySimpleFog(fog, lerp(c, min(c, .84f) + .16f * (1 - exp(-max(0, c - .84f) / .2f)), pale));
}
#define ApplySimpleFog FarWhite
#define GetTerrainDiffuseLight FarSun
#define GetWorldSpaceNormal FarUnitNormal
#define GetBaseColor FarBase

// The ground beyond the map edge mirrors the map outwards: the nearest border of the texture coordinate
// tells how far out a point lies. It fades into the map's own fog colour instead of ending at a rim.
float4 FarMist(float4 c, float2 place)
{
    float out_ = smoothstep(80, 900, FarRim(place));
    float3 fog = g_PSSimpleFogColor.rgb;
    return float4(lerp(c.rgb, fog * (.35f + .65f * dot(c.rgb, float3(.299f, .587f, .114f))), out_ * g_FarEdge.x), c.a);
}

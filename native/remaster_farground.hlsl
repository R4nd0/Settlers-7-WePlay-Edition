// Remaster far ground (docs/REMASTER-FARGROUND.md). Own code only.
//
// tools/remaster/farground.py compiles this on the player's PC between the helper functions
// and the pixel programs of the player's own terrain source, as remaster_material.hlsl does.
// From here on the base ground, its distant form, the slope layers and the map edge call the
// functions below. All strengths 0: the same result as the original program.
sampler2D g_FarDetail : register(s11);   // xy slope (-dh/du, +dh/dv), z shrubs and tufts, w dry or lush; mean .5
float4 g_FarForm  : register(c196);      // relief of the land, own hummocks, hollows and ridges, steep slopes
float4 g_FarTone  : register(c197);      // tufts, broad tone, dry and lush, share on snow and sand
float4 g_FarRange : register(c198);      // starts at (m), 1 / length (m), share before it
float4 g_FarEdge  : register(c199);      // mist beyond the map edge; hummocks on slopes; grass in soil; dry and moist land
float4 g_FarMap   : register(c203);      // part of the whole map's textures that the map takes; their width in metres

static float  s_Far = 0;                 // strength at this pixel
static float2 s_Place = 0;               // place on the map, 0 to 1
static float2 s_Slope = 0;               // own hummocks, world space
static float  s_Tufts = 0, s_Broad = 0, s_Dry = 0, s_Ridge = 0, s_Steep = 0, s_Land = 0;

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

// place: position on the whole map. distance: along the view axis, in centimetres.
void FarSurface(float2 place, float distance)
{
    s_Place = place;
    float2 m = place * g_FarMap.y;
    // Hummocks and shrubs of 1 to 25 m; the same picture turned and larger for the 10 to 200 m forms.
    float4 a = tex2D(g_FarDetail, m / 128) * 2 - 1, b = tex2D(g_FarDetail, FarTurn(m) / 611 + .37f) * 2 - 1;
    // The start is moved by up to 35 m from place to place: a circle around the camera would be seen while zooming.
    float metres = distance * .01f + (b.w * .9f + a.w * .1f) * 35;
    s_Far = lerp(g_FarRange.z, 1, smoothstep(0, 1, saturate((metres - g_FarRange.x) * g_FarRange.y)));
    // The game's near layers end between 150 and 192 m and take the grain of the ground with them. There the own
    // tufts and hummocks are stronger; they calm down until 340 m, where they are too small to be seen singly.
    float grain = smoothstep(100, 165, metres) * (1 - smoothstep(200, 340, metres));
    // The land beyond the map edge has no distance and always the full strength. The last 160 m of the map
    // go there as well, or the edge would show as a line.
    float inside = smoothstep(0, 160, FarRim(place));
    s_Far = lerp(1, s_Far, inside);
    grain = 1 + .9f * grain * inside;
    s_Slope = float2(a.x, -a.y) * grain + FarBack(float2(b.x, -b.y));
    s_Tufts = a.z * grain;
    // Only a little of the patches of `a`: they come back every 128 m and show as a weave on open land.
    s_Broad = b.z * .6f + b.w * .25f + a.w * .1f;
    s_Dry = b.w * .9f + a.w * .1f;
#ifndef FAR_LIGHT
    // Where the slopes run apart is a ridge, where they meet a hollow. Two widths.
    float near = FarForm(float2(1, 0), 10).x - FarForm(float2(-1, 0), 10).x + FarForm(float2(0, 1), 10).y - FarForm(float2(0, -1), 10).y;
    s_Ridge = clamp(near * 1.6f, -1, 1);
    // Dry and moist land in forms of 80 to 800 m. The place is bent by the smaller forms, so that no outline of
    // one picture is found again where it repeats, after 2.3 km and turned.
    s_Land = tex2D(g_FarDetail, float2(m.y, -m.x) / 2333 + float2(b.w, -b.w) * .03f + .61f).w * 2 - 1;
    s_Dry += s_Land * .5f;
#endif
}

float3 FarNormal(float2 place)
{
    float3 n = GetWorldSpaceNormal(FarInside(place));
#ifndef FAR_LIGHT
    float2 wide = FarForm(0, 30);
#else
    float2 wide = 0;
#endif
    // Steeper than it is, and most of all where it differs from the land around; flat ground stays flat.
    // Slopes are bare and broken, meadows smooth.
    s_Steep = saturate(dot(n.xy, n.xy) * 5);
    float2 tilt = n.xy + ((n.xy - wide) * g_FarForm.x + n.xy * g_FarForm.w + s_Slope * (g_FarForm.y * (1 + s_Steep * g_FarEdge.y))) * s_Far;
    return float3(tilt, n.z);            // every caller makes it unit length or is one below
}
float3 FarUnitNormal(float2 place) { return normalize(FarNormal(place)); }

float3 FarColour(float3 c)
{
    const float3 eye = float3(.299f, .587f, .114f);
    // Snow and sand are bright: the same step is far more visible there and looks like dirt.
    float share = s_Far * lerp(1, g_FarTone.w, smoothstep(.3f, .6f, dot(c, eye)));
    float tone = max(.3f, 1 + (s_Tufts * g_FarTone.x + s_Broad * g_FarTone.y + s_Ridge * g_FarForm.z + (s_Land + s_Ridge * .3f) * g_FarEdge.w) * share);
    float dry = (s_Dry + s_Ridge * .5f) * share, before = dot(c, eye);
    // Snow and grey rock have no colour of their own to vary.
    float high = max(c.r, max(c.g, c.b)), low = min(c.r, min(c.g, c.b));
    dry *= smoothstep(.15f, .4f, (high - low) / max(high, .02f));
    // Dry: straw. Lush: bare soil, which is red, goes part of the way to the olive of the game's
    // own meadows and never past it; ground that is green already only gets a little richer.
    c *= 1 + float3(.1f, .06f, -.25f) * (dry * g_FarTone.z);
    // Roads are the bright soil of the map: nothing grows there.
    float soil = saturate((c.r - c.g) / max(c.r, .05f) * 4) * (1 - smoothstep(.32f, .48f, before));
    c = lerp(c, dot(c, eye) * float3(1.04f, 1.12f, .34f), saturate(-dry * 1.4f) * soil * g_FarEdge.z);
    c *= before / max(dot(c, eye), 1e-4f) * tone;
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

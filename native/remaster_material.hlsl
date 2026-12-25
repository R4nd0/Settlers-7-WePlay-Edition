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

float4 g_RemasterRelief : register(c221);    // height range in cm of rock, stone, ground; sun shadow. w 0: no relief
float4 g_RemasterSteps  : register(c222);    // samples along the view, toward the sun (at most 32); slope gain of rock, stone

static float3 s_Bump = 0;      // world space, added to the normal
static float  s_Albedo = 1;
static float  s_Cavity = 1;    // ambient light only
static float3 s_Sky = 0;
static float  s_Sun = 1;       // own shadow of the relief
static float  s_Deep = 0;      // how far relief is on: it also tilts the normals further, so the light follows the shapes
static float  s_Pit = 1;       // ambient light, darker in its joints

float3 RemasterBump(float3 n)
{
    return normalize(n + s_Bump - n * dot(n, s_Bump));
}

void RemasterSurface(float4 d, float3 bump)
{
    s_Bump = bump * (g_RemasterRock.x * (1 + .35f * s_Deep));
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

// The game projects its rock textures from the side the smoothed normal points to. On a large
// triangle the surface can lie almost along that direction, and the texture is drawn out into
// streaks. A side loses its share as the surface turns edge on to it, slowly, or the triangles
// would show; the sides the surface really faces take over. Where a side fits it keeps its
// share. p: any world position.
float3 RemasterSides(float3 weight, float3 p)
{
    float3 g = cross(ddx(p), ddy(p));
    g = abs(g) / max(sqrt(dot(g, g)), 1e-20f);
    float3 fits = smoothstep(.05f, .6f, g), own = weight * fits;
    own += (1 - dot(own, 1)) * g * g;
    return lerp(weight, own / dot(own, 1), g_RemasterRock.x > 0);
}

// Relief. The normal maps hold slopes, not heights: the height along a line is the sum of
// the slopes on it. One line runs along the view and gives the point really seen, a second
// one from there toward the sun gives its shadow. Lengths are world units (cm); screen
// derivatives turn them into texture steps, whatever way the texture lies on the surface.
struct RemasterFrame
{
    float3 n, v, px, py;       // surface, to the eye, one pixel right and down
    float3 gram;
    float3 sun;
    float  range, fade, gain;
};

// reach: longest way in the texture. Small stones and shared textures get a flatter relief,
// or the way would leave their part of the texture.
RemasterFrame RemasterFrameOf(float3 normal, float3 view, float3 px, float3 py, float3 sun, float2 uv, float range, float gain, float reach)
{
    RemasterFrame f;
    f.n = normalize(normal); f.v = normalize(view);
    f.px = px; f.py = py;
    f.gram = float3(dot(f.px, f.px), dot(f.px, f.py), dot(f.py, f.py));
    f.sun = sun; f.gain = gain;
    // Gone where a pixel is as large as the relief, and where the surface is seen from its edge.
    float pixel = sqrt(min(f.gram.x, f.gram.z));
    f.range = min(range, reach * pixel / max(sqrt(length(ddx(uv)) * length(ddy(uv))), 1e-7f));
    f.fade = saturate(1.6f - 1.6f * pixel / max(f.range, 1e-3f)) * saturate(dot(f.n, f.v) * 2.8f - .6f);
    return f;
}

RemasterFrame RemasterStart(float3 normal, float3 view, float3 sun, float2 uv, float range, float gain, float reach)
{
    return RemasterFrameOf(normal, view, -ddx(view), -ddy(view), sun, uv, range, gain, reach);
}
// Ground: its view turns with every slope, so the pixel is measured by the texture, 4 m per repeat.
RemasterFrame RemasterStartGround(float3 view, float3 sun, float2 uv, float range)
{
    return RemasterFrameOf(float3(0, 0, 1), view, float3(ddx(uv) * 400, 0), float3(ddy(uv) * 400, 0), sun, uv, range, 3, .05f);
}

// A way in the world as a share of the pixel steps.
float2 RemasterWay(RemasterFrame f, float3 way)
{
    float2 d = float2(dot(way, f.px), dot(way, f.py));
    return float2(f.gram.z * d.x - f.gram.y * d.y, f.gram.x * d.y - f.gram.y * d.x) / max(f.gram.x * f.gram.z - f.gram.y * f.gram.y, 1e-6f);
}

float2 RemasterSlope(sampler2D from, float2 uv, float step)
{
    float2 s = tex2Dgrad(from, uv, float2(step, 0), float2(0, step)).ag * 2 - 1;
    return s / sqrt(max(.1f, 1 - dot(s, s)));
}

// Slope of the surface at one place. own: repeats of the own detail texture, 0 without.
float2 RemasterRough(sampler2D from, float2 uv, float step, float own)
{
    float2 s = RemasterSlope(from, uv, step);
    [branch] if (own > 0) s += (tex2Dgrad(g_RemasterDetail, uv * own, float2(step * own, 0), float2(0, step * own)).xy * 2 - 1) * g_RemasterRock.x;
    return s;
}

// Returns the way to the visible point in pixel steps; sets s_Sun and s_Pit.
// moved 0: shadow only, for cut-out textures.
float2 RemasterRelief(sampler2D from, float2 uv, float own, float3 t, float3 b, RemasterFrame f, float moved)
{
    float2 tx = ddx(uv), ty = ddy(uv), found = 0;
    [branch] if (f.fade > 0)
    {
        int k;
        float step = sqrt(max(length(tx) * length(ty), 1e-12f)), part = 2 / g_RemasterSteps.x;
        float3 way = (f.v - f.n * dot(f.n, f.v)) * (f.range / max(dot(f.n, f.v), .35f));
        float2 pixels = RemasterWay(f, way), along = tx * pixels.x + ty * pixels.y, rise = float2(dot(t, way), dot(b, way)) * (part * f.gain);
        // Heights count from their mean on this line, so the surface as a whole stays in its place.
        float height = 0, mean = 0;
        [loop] for (k = 0; k < 32; ++k)
        {
            if (k >= g_RemasterSteps.x) break;
            height += dot(RemasterRough(from, uv + along * (1 - (k + .5f) * part), step, own), rise);
            mean += height / g_RemasterSteps.x;
        }
        // The first height above the ray is the one seen.
        float place = -1, last = -mean - f.range;
        height = -mean;
        [loop] for (k = 0; k < 32; ++k)
        {
            if (k >= g_RemasterSteps.x) break;
            height += dot(RemasterRough(from, uv + along * (1 - (k + .5f) * part), step, own), rise);
            float ray = 1 - (k + 1) * part, over = height - f.range * ray;
            if (over >= 0) { place = ray + part * saturate(over / max(over - last, 1e-4f)); break; }
            last = over;
        }
        place *= f.fade;
        s_Deep = f.fade;
        s_Pit = 1 + .7f * clamp(place, -1, .5f);
        found = pixels * (place * moved);
        uv += along * (place * moved);

        // The sun. Steps grow, so that the contact stays sharp.
        float up = dot(f.n, f.sun);
        [branch] if (up > .05f)
        {
            float3 to = (f.sun - f.n * up) * (1.5f * f.range / max(up, .3f));
            float2 q = RemasterWay(f, to), go = tx * q.x + ty * q.y, climb = float2(dot(t, to), dot(b, to)) * f.gain;
            float before = 0, cover = 0;
            height = 0;
            [loop] for (k = 0; k < 32; ++k)
            {
                if (k >= g_RemasterSteps.y) break;
                float now = (k + 1) / g_RemasterSteps.y;
                now *= now;
                height -= dot(RemasterRough(from, uv + go * ((now + before) / 2), step, own), climb) * (now - before);
                cover = max(cover, (height - 1.5f * f.range * now) / (f.range * (.2f + .6f * now)));
                before = now;
            }
            s_Sun = 1 - saturate(cover) * f.fade * g_RemasterRelief.w;
        }
    }
    return found;
}

float3 RemasterAmbient(float3 n) { return GetAmbientLight(RemasterBump(n)) * (s_Albedo * s_Cavity * s_Pit); }
float3 RemasterAmbient() { return GetAmbientLight(); }
float3 RemasterDiffuse(float3 l, float3 n) { return GetDiffuseLight(l, n); }
float3 RemasterDiffuse(float3 n) { return GetDiffuseLight(RemasterBump(n)) * (s_Albedo * s_Sun * (s_Pit * .5f + .5f)); }

#ifdef REMASTER_STONE
// Merchant carts, carriages and ships. They share their programs with every house, so the picture itself
// tells them: four places of the base texture that hold the same plain colours in every size of the file.
// No other of the 3061 textures of the game comes nearer than twice the limit (docs/REMASTER-MATERIALS.md).
static float s_Craft = 0;         // 0 on everything else and far away: nothing below changes a bit then
static float s_CraftIron = 0, s_CraftSail = 0, s_CraftTone = 1;
static float3 s_CraftView = float3(0, 0, 1), s_CraftNormal = float3(0, 0, 1);
static float3 s_CraftSmooth = 0;  // the surface without its normal map

float CraftIs(float4 place, float3 colour) { return dot(abs(place - float4(colour, 1)), 1); }
// seen 0: the program of the game knows neither the view nor a mask.
void RemasterCraft(float2 uv, float3 view, float3 normal, float seen)
{
    float2 dx = ddx(uv), dy = ddy(uv);
    float pixel = max(length(ddx(view)), length(ddy(view)));  // cm in the world
    if (seen == 0) pixel = max(length(dx), length(dy)) * 1000;
    float near = (1 - smoothstep(2.2f, 5, pixel)) * (g_RemasterRelief.w > 0) * saturate(g_RemasterStone.x * 4);
    [branch] if (near > 0)
    {
        float4 a = tex2Dlod(g_BaseMap, float4(.9766f, .3203f, 0, 0)), b = tex2Dlod(g_BaseMap, float4(.7891f, .3516f, 0, 0));
        float4 c = tex2Dlod(g_BaseMap, float4(.2422f, .9297f, 0, 0)), d = tex2Dlod(g_BaseMap, float4(.5391f, .8984f, 0, 0));
        const float3 Brown = float3(.349f, .227f, .098f);
        float cart = max(max(CraftIs(a, Brown), CraftIs(b, Brown)), CraftIs(c, Brown)) < .055f;
        float ship = max(max(CraftIs(a, 0), CraftIs(b, 0)), dot(d, 1)) < .035f && CraftIs(c, float3(.71f, .66f, .53f)) < .35f;
        [branch] if (cart + ship > 0)
        {
            const float3 Grey = float3(.299f, .587f, .114f);
            float4 here = tex2Dgrad(g_BaseMap, uv, dx, dy);
            float wide = max(max(length(dx), length(dy)) * 5, .0035f), tone = dot(here.rgb, Grey), most = max(here.r, max(here.g, here.b));
            float2 sx = float2(wide, 0), sy = float2(0, wide);
            float left = dot(tex2Dgrad(g_BaseMap, uv - sx, sx, sy).rgb, Grey), right = dot(tex2Dgrad(g_BaseMap, uv + sx, sx, sy).rgb, Grey);
            float up = dot(tex2Dgrad(g_BaseMap, uv - sy, sx, sy).rgb, Grey), down = dot(tex2Dgrad(g_BaseMap, uv + sy, sx, sy).rgb, Grey);
            float around = (left + right + up + down) * .25f, colourful = (most - min(here.r, min(here.g, here.b))) / (most + .02f);
            s_Craft = near;
            s_CraftSmooth = normalize(normal);
            if (seen > 0) s_CraftIron = saturate(tex2Dgrad(g_MaskMap, uv, dx, dy).g * 3 - .25f);
            s_CraftSail = ship * smoothstep(.42f, .6f, tone) * (1 - smoothstep(.35f, .5f, colourful)) * (1 - s_CraftIron);
            float iron = saturate(1 - colourful * 5) * smoothstep(.12f, .25f, tone) * (1 - s_CraftSail);
            s_CraftIron = max(s_CraftIron, iron * .6f);
            // The painted grain, a little clearer. Bright sheet and cloth stay calm.
            float drawn = clamp((tone + .05f) / (around + .05f), .6f, 1.45f);
            // Finer grain along the painted one: the boards run where the picture changes least.
            float across = abs(left - right), along = abs(up - down), way = saturate((across - along) / (across + along + .02f) * 2 + .5f);
            float2 at = uv * 26;
            float2 lie = float2(at.x * .11f, at.y), stand = float2(at.y * .11f + .5f, at.x);
            float2 lx = float2(dx.x * .11f, dx.y) * 26, ly = float2(dy.x * .11f, dy.y) * 26, tx = float2(dx.y * .11f, dx.x) * 26, ty = float2(dy.y * .11f, dy.x) * 26;
            float grain = lerp(tex2Dgrad(g_RemasterDetail, lie, lx, ly).z, tex2Dgrad(g_RemasterDetail, stand, tx, ty).z, way) - .5f;
            grain *= abs(way * 2 - 1) * (1 - smoothstep(.85f, .98f, colourful));  // no clear direction, painted cloth: none
            float2 thread = abs(frac(uv * 210) * 2 - 1);
            float weave = (max(thread.x, thread.y) - .67f) * saturate(1.4f - 420 * max(length(dx), length(dy)) * 1.6f);
            float wood = (1 - s_CraftIron) * (1 - s_CraftSail);
            s_CraftTone = lerp(1, lerp(1, drawn, .55f * wood + .3f) * (1 + grain * .75f * wood + weave * .22f * s_CraftSail), near);
        }
    }
}
// Wood gets a dull shine in long strokes, iron a horizon and a narrow light, sails let the sun through.
float3 CraftLight(float3 c, float3 view, float3 n, float3 a, float3 s, float shadow)
{
    float3 light = g_PSSunDirection.xyz, h = normalize(view + light), r = reflect(-view, n);
    float edge = pow(1 - saturate(dot(view, n)), 4), lit = saturate(dot(n, light) * 3) * shadow;
    float3 sun = g_PSSunDiffuseColor.rgb, sky = a / max(s_Albedo, .1f);
    float wood = (1 - s_CraftIron) * (1 - s_CraftSail);
    float band = smoothstep(-.12f, .1f, r.z) * (1 - .55f * smoothstep(.2f, .8f, r.z));
    float3 iron = lerp(1, c / max(max(c.r, max(c.g, c.b)), .05f), .55f) * (sky * (.10f + .55f * band * (.35f + edge)) + sun * lit * .55f * pow(saturate(dot(n, h)), 60));
    float3 plank = sun * lit * (.10f + .4f * edge) * pow(saturate(dot(n, h)), 14) + sky * edge * .10f;
    float back = saturate(-dot(s_CraftSmooth, light)) * saturate(dot(-view, light) * .5f + .5f);
    float3 sail = c * sun * float3(1, .86f, .62f) * (.45f * back);
    return (iron * s_CraftIron + plank * wood + sail * s_CraftSail) * s_Craft;
}

// Stronger relief from the shipped normal map: its slope grows, the surface itself stays.
float3 RemasterNormal(float2 uv, float3 t, float3 b, float3 n)
{
    float3 r = GetWorldSpaceNormal(uv, t, b, n), g = normalize(n);
    return normalize(r + (r - g * dot(r, g)) * (g_RemasterStone.x * (1 + .8f * s_Deep + .7f * s_Craft)));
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
    s_CraftView = view; s_CraftNormal = n;
    s_Sky = GetAmbientLight(reflect(-view, n)) * (gloss * (.15f + edge)) * g_RemasterStone.z;
    return lerp(old, now, g_RemasterStone.y) * s_Sun;
}
float3 RemasterSpecular(float i, float e, float3 l, float3 v, float3 n, float3 c) { return GetSpecularLight(i, e, l, v, n, c); }
float3 RemasterSpecular(float i, float e, float3 v, float3 n) { return RemasterSpecular(i, e, g_PSSunDirection.xyz, v, n); }

float3 RemasterColor(float3 c, float3 o, float3 a, float3 d, float3 s) { return GetColor(c * s_CraftTone, o, a, d, s); }
float3 RemasterColor(float3 c, float3 o, float3 a, float3 d, float3 s, float3 shadow)
{
    // The original keeps a third of the sun's highlight in full shadow.
    float3 craft = 0;
    [branch] if (s_Craft > 0) craft = CraftLight(c, s_CraftView, s_CraftNormal, a, s, shadow.r);
    float3 lit = (c * s_CraftTone + o) * (a + d * shadow) + craft;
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
float3 RemasterTerrainDiffuse(float3 l, float3 n, float m) { return GetDiffuseLight(l, RemasterBump(n)) * (m * s_Sun * (s_Pit * .5f + .5f)); }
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
// Earth and paving have real heights. Tiles of 32 m lie along the world axes. Returns the way in tiles.
float RemasterEarthHeight(float2 tile, float2 dx, float2 dy, float paved)
{
    float h = tex2Dgrad(g_RemasterSoil, tile * 4, dx * 4, dy * 4).a * 5 - 2.5f;
    // Joints of paving are painted darker than its stones.
    [branch] if (paved > 0) h = h * .15f + clamp((dot(tex2Dgrad(g_DetailDiffuseMap, tile * 8, dx * 8, dy * 8).rgb, .333f) - .5f) * 5, -1, 1);
    return clamp(h, -1, 1);
}
float2 RemasterEarthRelief(float2 tile, float2 dx, float2 dy, float3 view, float paved)
{
    float range = g_RemasterRelief.z, pixel = sqrt(length(dx) * length(dy)) * 3200, up = normalize(view).z, found = 0;
    float fade = saturate(1.6f - 1.6f * pixel / max(range, 1e-3f)) * saturate(up * 5 - .6f);
    float2 way = normalize(view).xy / max(up, .35f) * range / 3200;
    [branch] if (fade > 0)
    {
        int k; float place = -1, last = -1, part = 2 / g_RemasterSteps.x;
        [loop] for (k = 0; k < 32; ++k)
        {
            if (k >= g_RemasterSteps.x) break;
            float ray = 1 - (k + 1) * part, over = RemasterEarthHeight(tile + way * ray, dx, dy, paved) - ray;
            if (over >= 0) { place = ray + part * saturate(over / max(over - last, 1e-4f)); break; }
            last = over;
        }
        found = place * fade;
        float start = RemasterEarthHeight(tile + way * found, dx, dy, paved);
        float2 to = g_PSSunDirection.xy / max(g_PSSunDirection.z, .3f) * range / 3200;
        float cover = 0;
        [loop] for (k = 0; k < 32; ++k)
        {
            if (k >= g_RemasterSteps.y) break;
            float now = (k + 1) / g_RemasterSteps.y;
            now *= now * 1.5f;
            cover = max(cover, (RemasterEarthHeight(tile + way * found + to * now, dx, dy, paved) - start - now) / (.15f + .4f * now));
        }
        s_Sun = 1 - saturate(cover) * fade * g_RemasterRelief.w;
    }
    return way * found;
}

// detail: 8 repeats per tile. colour: place in the ground colour map.
void RemasterGround(inout float4 coord, float2 colour, float2 place, float3 view)
{
    float2 tile = coord.zw / 8, dx = ddx(tile), dy = ddy(tile), cx = ddx(colour);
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
        else {
            [branch] if (g_RemasterRelief.w > 0 && !soft && view.z > 0)
            {
                float2 way = RemasterEarthRelief(tile, dx, dy, view, paved);
                tile += way; coord.zw += way * 8;
            }
            d = RemasterLayer(g_RemasterSoil, tile, dx, dy); k = g_RemasterEarth * (soft ? g_RemasterGround.z : paved ? .85f : 1); }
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
// The game's opacity goes above 1, and its own parallax scales with it.
float RemasterAlpha(float2 uv)
{
    float full = GetAlpha(uv), a = saturate(full);
    return clamp(full + (s_Height > 0 ? s_Height : s_Height * .35f) * 4 * a * (1 - a), 0, max(full, 1));
}
#undef g_HighPassFactor
#define g_HighPassFactor (PSConstant1.y * s_Gain)
#define GetBaseColor RemasterBase
#define GetAlpha RemasterAlpha
#define GetTerrainDiffuseLight RemasterTerrainDiffuse
#endif
#define GetAmbientLight RemasterAmbient
#define GetDiffuseLight RemasterDiffuse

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
    // The game's rock is painted: broad planes of light and shade. Fine cracks at full strength broke them up into an even dark
    // net, so the drawing stays below the painting: a surface from near, large shapes from afar.
    s_Bump = bump * (g_RemasterRock.x * (.55f + .2f * s_Deep));
    // Tilted normals catch less light on average; the slope share gives that back.
    s_Albedo = max(0, 1 + .011f * g_RemasterRock.x + (d.z - .5f) * .7f * g_RemasterRock.y);
    s_Cavity = max(0, 1 + (d.w - .5f) * g_RemasterRock.z);  // mean 1: no darker rock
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
// the slopes on it. Short lines to all sides give the height of a place above those round it,
// a longer one toward the sun gives its shadow. Lengths are world units (cm); screen
// derivatives turn them into texture steps, whatever way the texture lies on the surface.
struct RemasterFrame
{
    float3 n, v, px, py;       // surface, to the eye, one pixel right and down
    float3 gram;
    float3 sun;
    float  range, fade, gain, shade;   // shade: strength of the relief's own shadows
};

// reach: longest way in the texture. Small stones and shared textures get a flatter relief,
// or the way would leave their part of the texture.
RemasterFrame RemasterFrameOf(float3 normal, float3 view, float3 px, float3 py, float3 sun, float2 uv, float range, float gain, float reach)
{
    RemasterFrame f;
    f.n = normalize(normal); f.v = normalize(view);
    f.px = px; f.py = py;
    f.gram = float3(dot(f.px, f.px), dot(f.px, f.py), dot(f.py, f.py));
    f.sun = sun; f.gain = gain; f.shade = 1;
    // Gone where a pixel is as large as the relief, and where the surface is seen from its edge.
    float pixel = sqrt(min(f.gram.x, f.gram.z));
    f.range = min(range, reach * pixel / max(sqrt(length(ddx(uv)) * length(ddy(uv))), 1e-7f));
    f.fade = saturate(1.6f - 1.6f * pixel / max(f.range, 1e-3f)) * saturate(dot(f.n, f.v) * 2.8f - .6f);
    // A picture drawn out over the surface has no true heights: whole up to 2 : 1, gone at 4 : 1.
    float2 tx = ddx(uv), ty = ddy(uv);
    float3 along = px * ty.y - py * tx.y, across = py * tx.x - px * ty.x;
    f.fade *= 1 - smoothstep(1.25f, 2.1f, (dot(along, along) + dot(across, across)) / max(2 * length(cross(along, across)), 1e-12f));
    return f;
}

RemasterFrame RemasterStart(float3 normal, float3 view, float3 sun, float2 uv, float range, float gain, float reach)
{
    return RemasterFrameOf(normal, view, -ddx(view), -ddy(view), sun, uv, range, gain, reach);
}
// Ground: its view turns with every slope, so the pixel is measured by the texture, 4 m per repeat.
RemasterFrame RemasterStartGround(float3 view, float3 sun, float2 uv, float range)
{
    // The same layers hold single light pebbles in soil. As high as paving stones they had black shadows, and those came and
    // went with the distance. So the shape is flat, its shadow weak and gone before it is as small as a pixel.
    RemasterFrame f = RemasterFrameOf(float3(0, 0, 1), view, float3(ddx(uv) * 400, 0), float3(ddy(uv) * 400, 0), sun, uv, range, 1.4f, .05f);
    f.fade *= 1 - smoothstep(.12f, .55f, sqrt(min(f.gram.x, f.gram.z)) / max(f.range, 1e-3f));
    f.shade = .45f;
    return f;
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
// moved 0: light only. For rock, whose shape comes from its triangles, and for cut-out textures.
//
// The height of a place is its height above the places round it, always the same ones. It was the height
// above the mean of the line of sight: that line turns with the camera, so every height changed
// with it, and near rock crept and swelled under a turning view.
float2 RemasterRelief(sampler2D from, float2 uv, float own, float3 t, float3 b, RemasterFrame f, float moved)
{
    float2 tx = ddx(uv), ty = ddy(uv), found = 0;
    [branch] if (f.fade > 0)
    {
        int k;
        if (own > 0) f.shade *= .5f;  // rock: see RemasterSurface
        float step = sqrt(max(length(tx) * length(ty), 1e-12f)), place = 0;
        const float4 Rings[8] = { float4(1, 0, .35f, 0), float4(-1, 0, .35f, 0), float4(0, 1, .35f, 0), float4(0, -1, .35f, 0), float4(1, 0, 1, 0), float4(-1, 0, 1, 0), float4(0, 1, 1, 0), float4(0, -1, 1, 0) };
        [unroll] for (k = 0; k < 8; ++k)
        {
            // Four ways along the axes of the texture, a near and a far ring.
            float3 to = (t * Rings[k].x + b * Rings[k].y) * (Rings[k].z * f.range);
            float2 q = RemasterWay(f, to), go = tx * q.x + ty * q.y;
            place -= dot(RemasterRough(from, uv + go * .5f, max(step, length(go) * .5f), own), float2(dot(t, to), dot(b, to))) * (f.gain / 8);
        }
        place = clamp(place / f.range, -1, .5f) * f.fade;
        s_Deep = f.fade;
        s_Pit = 1 + .7f * f.shade * place;
        [branch] if (moved > 0)
        {
            found = RemasterWay(f, (f.v - f.n * dot(f.n, f.v)) * (f.range / max(dot(f.n, f.v), .35f))) * (place * moved);
            uv += tx * found.x + ty * found.y;
        }

        // The sun. Steps grow, so that the contact stays sharp.
        float up = dot(f.n, f.sun);
        [branch] if (up > .05f)
        {
            float3 to = (f.sun - f.n * up) * (1.5f * f.range / max(up, .3f));
            float2 q = RemasterWay(f, to), go = tx * q.x + ty * q.y, climb = float2(dot(t, to), dot(b, to)) * f.gain;
            float before = 0, cover = 0, height = 0;
            [loop] for (k = 0; k < 32; ++k)
            {
                if (k >= g_RemasterSteps.y) break;
                float now = (k + 1) / g_RemasterSteps.y;
                now *= now;
                height -= dot(RemasterRough(from, uv + go * ((now + before) / 2), max(step, length(go) * (now - before)), own), climb) * (now - before);
                cover = max(cover, (height - 1.5f * f.range * now) / (f.range * (.2f + .6f * now)));
                before = now;
            }
            s_Sun = 1 - saturate(cover) * f.fade * f.shade * g_RemasterRelief.w;
        }
    }
    return found;
}

float3 RemasterAmbient(float3 n) { return GetAmbientLight(RemasterBump(n)) * (s_Albedo * s_Cavity * s_Pit); }
float3 RemasterAmbient() { return GetAmbientLight(); }
// Sunlit snow goes far above white and the game cuts it off: one flat patch, which any shade that comes later
// turns into flat grey. A soft shoulder keeps the forms in it. The same lines stand in remaster_farground.hlsl.
float3 RemasterWhite(float3 c, float share)
{
    return lerp(c, min(c, .84f) + .16f * (1 - exp(-max(0, c - .84f) / .2f)), share);
}
// Snow on the ground: bright and without a colour. Sand and stone keep their own light.
float RemasterPale(float3 c)
{
    float most = max(c.r, max(c.g, c.b));
    return smoothstep(.72f, .84f, min(c.r, min(c.g, c.b)) / max(most, .01f)) * smoothstep(.7f, .9f, most);
}

// Snow on rock. The cracks and stains of the rock below do not show through it: they looked like dirt. It
// lies in soft drifts of its own instead. amount: the share the game gives its cover here, cover: its colour.
static float s_Snow = 0;
void RemasterSnow(float amount, float3 cover, float2 uv, float3 t, float3 b)
{
    s_Snow = saturate(amount * 1.4f) * smoothstep(.5f, .7f, min(cover.r, min(cover.g, cover.b))) * (g_RemasterRock.x > 0);
    float2 d = tex2Dbias(g_RemasterDetail, float4(uv * .37f, 0, 3)).xy * 2 - 1;
    s_Bump = lerp(s_Bump, (t * d.x + b * d.y) * (g_RemasterRock.x * 1.1f), s_Snow * .9f);
    s_Albedo = lerp(s_Albedo, 1, s_Snow * .9f);
    s_Cavity = lerp(s_Cavity, 1, s_Snow * .9f);
}

float3 RemasterDiffuse(float3 l, float3 n) { return GetDiffuseLight(l, n); }
#ifdef REMASTER_ROCK
// Cast shadows on rock are a little deeper than the game's, so that their outline stands against the relief: s_Shade.
static float s_Shade = 1;
float3 RemasterDiffuse(float3 n)
{
    s_Shade = 1 - .24f * saturate(GetDiffuseLight(n).g * 4) * (g_RemasterRock.x > 0) * (1 - .6f * s_Snow);  // only where the sun would shine
    return GetDiffuseLight(RemasterBump(n)) * (s_Albedo * s_Sun * (s_Pit * .5f + .5f));
}
// The rock programs ask for the light first, then for the shadow, and put them together themselves; the fog comes last.
float3 RemasterShadow(float4 place, sampler2D map)
{
    float3 shadow = GetShadowFactor(place, map);
    s_Shade = lerp(s_Shade, 1, saturate(shadow.g));
    return shadow;
}
#else
float3 RemasterDiffuse(float3 n) { return GetDiffuseLight(RemasterBump(n)) * (s_Albedo * s_Sun * (s_Pit * .5f + .5f)); }
#endif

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

// surfaces: begin (the programs of units.py take everything down to the end mark too)
// Own drawn surfaces (docs/REMASTER-MATERIALS.md, "Surfaces"). A class map made on the player's PC says
// what is painted where: stone, plaster, wood... The base picture itself tells which one it is: its smallest
// level is the same whatever size the game has loaded. An unknown picture changes nothing.
sampler2D g_SurfaceClass : register(s13);  // A8L8: table, then the class maps (material_classes.py); no levels
sampler2D g_SurfaceDraw  : register(s14);  // 4 x 4 squares: slope, tone, height; mean .5 (surfaces.py)
float4 g_Surface : register(c223);         // tone, slope, light, 1 / height of the class picture. x 0: off

static float  s_Class = 0;         // number of the class, 0 none
static float  s_ClassAmount = 0;   // faded with the distance and at the borders of a class
static float3 s_ClassTone = 1;
static float2 s_ClassSlope = 0;    // along tangent and binormal
static float  s_ClassGloss = 1;

// Tone, slope and broad patches per class; gloss: how much the drawn tone changes the highlight.
static const float4 SurfaceLook[16] = {
    float4(0, 0, 0, 0), float4(.28f, .55f, .24f, .8f), float4(.27f, .55f, .24f, .4f), float4(.36f, .70f, .24f, .7f),
    float4(.26f, .46f, .28f, 1), float4(.32f, .60f, .26f, .3f), float4(.18f, .32f, .20f, 1.4f), float4(.22f, .55f, .10f, .2f),
    float4(0, 0, 0, 0), float4(.40f, .75f, .10f, .2f), float4(.22f, .45f, .14f, .5f), float4(.42f, .85f, .14f, .3f),
    float4(.28f, .55f, .12f, .8f), float4(.15f, .3f, .1f, .5f), float4(.15f, .3f, .1f, .5f), float4(.15f, .3f, .1f, .5f)};

float4 SurfaceEntry(float x, float y) { return tex2Dlod(g_SurfaceClass, float4((x + .5f) / 2048, (y + .5f) * g_Surface.w, 0, 0)) * 255; }

static float  s_ClassKeep = 0;     // the middle scale: 0.1 to 3 m, stays at the normal playing distance and beyond
static float  s_ClassPixel = 0;    // metres per pixel
static float  s_ClassMetres = 1;   // metres per width of the picture
static float  s_ClassPaint = 1;    // the picture here against its surroundings
static float  s_ClassHollow = 0;   // a joint or a hollow
static float  s_ClassGrey = 0;     // wood the sun has bleached
static const float3 Grey = float3(.299f, .587f, .114f);

// Tone, warmth and tilt from piece to piece (stone, tile, plank); joints and worn edges.
static const float4 SurfacePiece[8] = {
    float4(0, 0, 0, 0), float4(.18f, .09f, .10f, 1.2f), float4(0, 0, 0, 1.2f), float4(.18f, .09f, .07f, 1.05f),
    float4(.12f, .07f, .10f, 1), float4(.13f, .08f, .07f, 1.5f), float4(.06f, .03f, .03f, .9f), float4(.12f, .07f, .05f, .9f)};

float4 SurfaceSquare(float kind, float2 at, float2 dx, float2 dy)  // 448 of 512 texels repeat, the rest is their wrapped edge
{
    float slot = kind < 8 ? kind - 1 : kind - 2;
    return tex2Dgrad(g_SurfaceDraw, float2(fmod(slot, 4) * .25f, floor(slot / 4) / 3) + float2(.015625f, .0208333f) + frac(at) * float2(.21875f, .2916667f),
                     dx * float2(.21875f, .2916667f), dy * float2(.21875f, .2916667f)) * 2 - 1;
}
// The game paints cloth in player colours black and mixes the colour in by the mask. Forms are measured on what is seen:
// the black below would count as a deep hollow and darken the colour a second time.
static float4 s_SurfacePlayer = 0;  // the player's colour, 1 in programs that mix one in
float3 SurfacePlayer(float3 colour) { s_SurfacePlayer = float4(colour, 1); return colour; }
float3 SurfacePaint(float2 uv, float2 dx, float2 dy)
{
    float3 paint = tex2Dgrad(g_BaseMap, uv, dx, dy).rgb;
    if (s_SurfacePlayer.a > 0) paint = lerp(paint, s_SurfacePlayer.rgb, tex2Dgrad(g_MaskMap, uv, dx, dy).r);
    return paint;
}
float SurfaceLuma(float2 uv, float2 dx, float2 dy) { return dot(SurfacePaint(uv, dx, dy), Grey); }
// Mean brightness around a place, w across.
float SurfaceAround(float2 uv, float w)
{
    float2 dx = float2(w * .8f, 0), dy = float2(0, w * .8f);
    return (SurfaceLuma(uv + float2(w, w * .4f), dx, dy) + SurfaceLuma(uv + float2(-w * .4f, w), dx, dy) + SurfaceLuma(uv - float2(w, w * .4f), dx, dy) + SurfaceLuma(uv + float2(w * .4f, -w), dx, dy)) * .25f;
}

// props: here (remaster_material_props.hlsl)

// d: derivatives of the coordinates before any relief moved them. share: of the picture at this place.
void RemasterSurfaces(float2 uv, float4 d, float share)
{
    [branch] if (g_Surface.x > 0)
    {
        float3 a = tex2Dlod(g_BaseMap, float4(13.5f / 16, 6.5f / 16, 0, 15)).rgb, b = tex2Dlod(g_BaseMap, float4(10.5f / 16, 11.5f / 16, 0, 15)).rgb;
        float3 c = tex2Dlod(g_BaseMap, float4(1.5f / 16, 1.5f / 16, 0, 15)).rgb, e = tex2Dlod(g_BaseMap, float4(3.5f / 16, 7.5f / 16, 0, 15)).rgb;
        float4 k = floor(float4(a.r, b.r, c.r, e.b) * 31.875f + .01f);
        float4 found = SurfaceEntry(k.x * 32 + k.y, k.z * 32 + k.w);
        [branch] if (found.r > .5f && abs(found.a - (a.g + b.g + c.g + e.r) * 63.75f) < 5)
        {
            float4 corner = SurfaceEntry(1024 + found.r, 0) * 32, size = SurfaceEntry(1024 + found.r, 1);
            float side = size.r * 32, metres = exp2(size.a / 16 - 4);
            float pixel = sqrt(max(dot(d.xy, d.xy), dot(d.zw, d.zw))) * metres;
            // Metres per pixel, not the level of the model: the fine drawing goes first, the middle scale last.
            float near = 1 - smoothstep(.05f, .13f, pixel), keep = 1 - smoothstep(.16f, .45f, pixel);
            [branch] if (keep > 0)
            {
                // Four cells: the nearest ones close by, spread over the pixel from afar.
                float2 cell = frac(uv) * side, part = frac(cell - .5f), low = .5f, high = side - .5f;
                float spread = pixel * side / metres, reach = max(.5f, .3f * spread);
                part = lerp(part, .5f, saturate(spread - 1));
                float2 one_ = corner.ra + floor(clamp(cell - reach, low, high)), two_ = corner.ra + floor(clamp(cell + reach, low, high));
                float2 c0 = SurfaceEntry(one_.x, one_.y).ra, c1 = SurfaceEntry(two_.x, one_.y).ra, c2 = SurfaceEntry(one_.x, two_.y).ra, c3 = SurfaceEntry(two_.x, two_.y).ra;
                float2 mid = corner.ra + floor(clamp(cell, low, high));
                float id = SurfaceEntry(mid.x, mid.y).r, kind = floor(id / 16 + .01f);
                [branch] if (kind > .5f)
                {
                    float4 ids = float4(c0.x, c1.x, c2.x, c3.x), pieces = float4(c0.y, c1.y, c2.y, c3.y) / 127 - 1.007874f;
                    float4 weight = float4((1 - part.x) * (1 - part.y), part.x * (1 - part.y), (1 - part.x) * part.y, part.x * part.y) * (abs(floor(ids / 16 + .01f) - kind) < .5f);
                    float sure = dot(weight, 1);
                    weight /= max(sure, .01f);
                    float piece = dot(weight, pieces);
                    float4 drawn = weight * saturate(abs(pieces) * 60 - .1f);  // 0 where nothing is parted
                    // At the border of a class both sides step back a little.
                    sure = share * (1 - .7f * s_Craft) * smoothstep(.2f, .9f, sure);
                    s_Class = kind; s_ClassPixel = pixel; s_ClassMetres = metres;
                    s_ClassAmount = near * sure;
                    s_ClassKeep = keep * sure;

                    float4 own = SurfacePiece[min(kind, 7)];
                    // The game's picture as crisp as the pixel allows, and its forms of 3 to 30 pixels clearer.
                    float3 paint = SurfacePaint(uv, d.xy, d.zw);
                    float plain = dot(paint, Grey), crisp = SurfaceLuma(uv, d.xy * .6f, d.zw * .6f);
                    float small = SurfaceAround(uv, max(pixel * 2.5f, .03f) / metres), large = SurfaceAround(uv, clamp(pixel * 8, .12f, .55f) / metres);
                    float fine = clamp(log((crisp + .05f) / (small + .05f)), -.6f, .3f), middle = clamp(log((small + .05f) / (large + .05f)), -.6f, .3f);
                    s_ClassPaint = clamp((plain + .05f) / (large + .05f), .5f, 1.6f);
                    // Hollows and worn edges from the normal map, two pixels wide.
                    float ridge = 0;
#ifndef SURFACES_WITHOUT_NORMAL_MAP
                    float w = max(pixel * 1.6f, .025f) / metres; float2 wx = float2(w, 0), wy = float2(0, w);
                    ridge = tex2Dgrad(g_NormalMap, uv + wx, wx, wy).a - tex2Dgrad(g_NormalMap, uv - wx, wx, wy).a - tex2Dgrad(g_NormalMap, uv + wy, wx, wy).g + tex2Dgrad(g_NormalMap, uv - wy, wx, wy).g;
                    ridge = clamp(ridge * 1.15f, -.42f, .22f);
#endif
                    float all = s_ClassKeep * g_Surface.x;
                    // Marble, white cornices, columns: stone without pieces. Grain and hollows, no patches.
                    float smooth_ = kind < 1.5f ? 1 - saturate(dot(drawn, 1)) : 0;
                    float near_ = 1 - smoothstep(.008f, .035f, pixel), far_ = 1 - .52f * near_;  // from near the joints are wide enough
                    // Light stones and ledges lie on dark ground in the picture: against it they must not become lamps.
                    float light_ = max(smooth_, smoothstep(.35f, .75f, plain));
                    middle *= middle > 0 ? 1 - .85f * light_ : 1 - .6f * smooth_;
                    float shape = (fine * .7f + middle * .95f + ridge * 1.15f) * far_;
                    // White stone most of all; the ochre of the castle keeps its edges.
                    float pale = smoothstep(.30f, .60f, plain) * smoothstep(.68f, .84f, min(paint.r, min(paint.g, paint.b)) / max(max(paint.r, max(paint.g, paint.b)), .01f));
                    // So does the rose stone of the trade office, which has more blue than ochre, less than pink plaster; red tiles half.
                    float rose = (kind < 2.5f ? 1 : kind > 3.5f && kind < 4.5f ? .5f : 0) * smoothstep(.20f, .34f, plain) * smoothstep(.64f, .74f, paint.b / max(paint.g, .01f)) * (1 - smoothstep(.84f, .94f, paint.b / max(paint.g, .01f))) * smoothstep(1.16f, 1.28f, paint.r / max(paint.g, .01f)) * (1 - smoothstep(1.5f, 1.75f, paint.r / max(paint.g, .01f)));
                    pale = max(pale, rose);
                    shape *= shape > 0 ? 1 - .75f * max(smooth_, pale) : 1 - .25f * near_;
                    // Folds that suit brown canvas look like dirt on pale cloth.
                    float calm = kind > 6.5f && kind < 7.5f ? 1 - .65f * smoothstep(.25f, .55f, plain) : 1;
                    shape *= calm;
                    // The painter has drawn the shade of joints, boards and grain already. All of it again looked etched.
                    shape = .5f * shape / (1 + .8f * abs(shape));
                    // Plaster is smooth paint: spots on it read as dirt.
                    float even = kind > 1.5f && kind < 2.5f ? .45f : 1;
                    shape *= even;
                    float tone = shape * own.w - (kind > 2.5f && kind < 4.5f ? lerp(kind < 3.5f ? .06f : .14f, .02f, saturate(plain * 1.6f)) - .08f * rose : kind < 1.5f ? .02f + .04f * max(smooth_, pale) + .05f * rose : kind < 2.5f ? .01f + .06f * rose : .01f);
                    s_ClassHollow = saturate(-(fine + middle * .5f + ridge) * 3 - .25f);
                    float3 warm = float3(1, .15f, -.9f) * (dot(drawn, cos(pieces * 9.4f)) * own.y);
                    // Every stone and tile lies a little differently and takes the light its own way.
                    float2 slope = float2(dot(drawn, sin(pieces * 17)), dot(drawn, cos(pieces * 23))) * (own.z * s_ClassKeep * g_Surface.y);
                    s_ClassGloss = max(0, 1 + piece * .5f * own.w * s_ClassKeep) * (kind > 1.5f && kind < 2.5f ? 1 - .6f * s_ClassKeep : 1);

                    float turn = (id - kind * 16) * .3926991f, co, si;
                    sincos(turn, si, co);
                    float2x2 way = float2x2(co, si, -si, co);
                    float scale = metres / 2;  // squares of 2 m
                    float2 at = mul(way, uv) * scale, dx = mul(way, d.xy) * scale, dy = mul(way, d.zw) * scale;
                    float4 look = SurfaceLook[kind];
                    // The same drawing larger: patches that are seen from farther away and hide the repeat.
                    float4 two = SurfaceSquare(kind, at * .29f + .37f, dx * .29f, dy * .29f);
                    float patch_ = two.z * (1 - .85f * smooth_);
                    tone += patch_ * look.z * even;
                    // Several tiles together are light or dark; the single one differs less.
                    tone += piece * own.x * (kind > 3.5f && kind < 4.5f ? saturate(.8f + two.z) : 1);
                    warm += float3(.05f, .015f, -.04f) * patch_;
                    s_ClassTone = clamp(crisp + .02f, .7f * (plain + .02f), 1.35f * (plain + .02f)) / (plain + .02f);
                    s_ClassTone = lerp(1, s_ClassTone, all);
                    // Straw in the sun is burnt out to white in the game; calmer and warmer its stalks can be seen.
                    if (kind > 4.5f && kind < 5.5f) s_ClassTone *= lerp(1, float3(.92f, .87f, .75f), all);
                    [branch] if (near > 0)
                    {
                        float4 one = SurfaceSquare(kind, at, dx, dy);
                        // In a painted joint our own drawing steps back.
                        float open = saturate(1 + fine * 2.5f), some = near * open;
                        tone += one.z * look.x * some * even;
                        float2 s = one.xy + two.xy * .35f;
                        slope += float2(co * s.x + si * s.y, co * s.y - si * s.x) * (look.y * open * s_ClassAmount * g_Surface.y * lerp(1, even, .7f));
                        s_ClassGloss = max(0, s_ClassGloss + one.z * look.w * s_ClassAmount * g_Surface.z);
                    }
                    [branch] if (kind > 5.5f)  // small objects have more of their own
                    {
                        float3 own_tone = 1; float2 own_slope = 0; float own_gloss = 1;
                        PropMiddle(kind, at * 2, dx * 2, dy * 2, piece, own_tone, own_slope, own_gloss);
                        s_ClassTone *= lerp(1, own_tone, all * calm);
                        slope += float2(co * own_slope.x + si * own_slope.y, co * own_slope.y - si * own_slope.x) * (s_ClassKeep * g_Surface.y * calm);
                        s_ClassGloss *= lerp(1, own_gloss, s_ClassKeep);
                    }
                    s_ClassSlope = slope;
                    s_ClassTone *= exp(clamp(tone, -1, .6f) * all) * (1 + warm * all);
                }
            }
        }
    }
}

// Age, by where a face looks: moss and bleached wood on top, streaks of rain down the walls.
void SurfaceAge(float2 uv, float3 t, float3 b, float3 n)
{
    float all = s_ClassKeep * g_Surface.x, top = smoothstep(.35f, .8f, n.z), wall = 1 - smoothstep(.25f, .6f, abs(n.z));
    float2 up = normalize(float2(t.z, b.z) + 1e-4f), at = uv * s_ClassMetres;  // up the wall in the picture
    float2 lie = float2(dot(at, up), dot(at, float2(up.y, -up.x)));
    float size = s_ClassPixel * .5f;
    // The drawing of boards, 14 m long and 5 m wide: soft stripes from top to bottom.
    float stripe = SurfaceSquare(3, lie * float2(.07f, .2f), float2(size * .2f, 0), float2(0, size * .2f)).z;
    float patch_ = SurfaceSquare(2, at * .11f + .2f, float2(size * .11f, 0), float2(0, size * .11f)).z;
    float stone = s_Class < 1.5f || (s_Class > 3.5f && s_Class < 4.5f), board = (s_Class > 2.5f && s_Class < 3.5f) || (s_Class > 10.5f && s_Class < 11.5f), soft = s_Class < 4.5f;
    s_ClassTone *= 1 + float3(1, .97f, .85f) * (stripe * wall * soft * .17f * all);
    // Olive, in the joints of faces the sun does not reach.
    float shade = 1 - smoothstep(.05f, .5f, dot(n, g_PSSunDirection.xyz));
    float moss = saturate(patch_ * 1.5f + .4f) * smoothstep(-.1f, .5f, n.z) * s_ClassHollow * (.15f + .85f * shade) * (stone + board * .6f) * .5f * all;
    s_ClassTone *= lerp(1, float3(.88f, .92f, .64f), moss);
    // Only a breath of bleach: the red brown of sunlit boards is what makes roofs and palisades glow in the game.
    s_ClassGrey = board * top * (s_Class < 3.5f ? .05f + .08f * patch_ : .08f + .10f * patch_) * all;
    s_ClassTone *= lerp(1, float3(1.10f, 1.02f, .90f), all * (s_Class > 2.5f && s_Class < 3.5f));
}
float3 SurfaceColour(float3 c)
{
    c *= s_ClassTone;
    // The game paints stone, plaster, wood and tiles in stronger colours than lit ones have. Strong colours step back most;
    // cloth, straw, metal and the colours of the players stay.
    float high = max(c.r, max(c.g, c.b)), rich = (high - min(c.r, min(c.g, c.b))) / max(high, .02f);
    float calm = (s_Class < 4.5f || (s_Class > 10.5f && s_Class < 11.5f)) * s_ClassKeep * g_Surface.x;
    c = lerp(c, dot(c, Grey), calm * (.10f + .16f * smoothstep(.25f, .75f, rich)));
    return lerp(c, dot(c, Grey) * float3(1.05f, .97f, .86f), s_ClassGrey);
}

// Light that only this class has, added to the lit colour. c albedo, a light of the sky.
float3 SurfaceLight(float3 c, float3 view, float3 n, float3 a, float shadow)
{
    float3 light = g_PSSunDirection.xyz, sun = g_PSSunDiffuseColor.rgb, h = normalize(view + light), out_ = 0;
    float edge = pow(1 - saturate(dot(view, n)), 4), lit = saturate(dot(n, light) * 3) * shadow, half_ = saturate(dot(n, h));
    if (s_Class == 6)  // forged metal: a horizon and a narrow light in its own colour
    {
        float up = reflect(-view, n).z, band = smoothstep(-.12f, .1f, up) * (1 - .55f * smoothstep(.2f, .8f, up));
        out_ = lerp(1, c / max(max(c.r, max(c.g, c.b)), .05f), .6f) * (a * (.05f + .32f * band * (.35f + edge)) + sun * (lit * .40f * pow(half_, 36)));
    }
    if (s_Class == 7)  // canvas: the sun shines through from behind, in the cloth's own warm colour
        out_ = c * lerp(1, c, .5f) * sun * float3(1, .88f, .66f) * (.42f * saturate(-dot(n, light)) * (.55f + .5f * saturate(dot(-view, light) * .5f + .5f)));
    if (s_Class == 4) out_ = sun * (lit * .10f * pow(half_, 24)) + a * (edge * .08f);  // glazed a little
    if (s_Class == 5) out_ = c * sun * (lit * .22f * pow(half_, 9));                   // straw: a silky shine
    if (s_Class == 11 || s_Class == 3) out_ = a * c * (.20f * edge);                   // dry wood: a pale edge
    if (s_Class == 12) out_ = sun * (lit * .10f * pow(half_, 12));                     // leather
    return out_ * (s_ClassKeep * g_Surface.z);
}

// Light stone in the sun goes far above white and the game cuts it off: joints and grain are lost. A soft shoulder
// for the light alone; the drawing is taken out before and put back after. Stone and plaster only.
float3 SurfaceLit(float3 c)
{
    [branch] if (s_ClassKeep > 0 && s_Class < 2.5f)
    {
        float drawn = max(.3f, s_ClassPaint * dot(s_ClassTone, Grey));
        float3 b = c / drawn, over = max(0, b - .86f);
        b = (min(b, .86f) + .13f * (1 - exp(-over / .13f))) * drawn;
        over = max(0, b - .88f);
        b = min(b, .88f) + .09f * (1 - exp(-over / .09f));
        return lerp(saturate(c), b, s_ClassKeep * g_Surface.x);
    }
    return saturate(c);
}
// surfaces: end

// Stronger relief from the shipped normal map: its slope grows, the surface itself stays.
float3 RemasterNormal(float2 uv, float3 t, float3 b, float3 n)
{
    float3 r = GetWorldSpaceNormal(uv, t, b, n), g = normalize(n);
    r += (r - g * dot(r, g)) * (g_RemasterStone.x * (1 + .8f * s_Deep + .7f * s_Craft));
    [branch] if (s_ClassKeep > 0) { r = normalize(r) + t * s_ClassSlope.x + b * s_ClassSlope.y; SurfaceAge(uv, normalize(t), normalize(b), g); }
    return normalize(r);
}
float3 RemasterNormal(float2 uv, float3 t, float3 b, float3 n, float3 m) { return GetWorldSpaceNormal(uv, t, b, n, m); }

// The mask is both amount and smoothness. A smoother point gets a smaller and
// brighter highlight; normals that change within a pixel widen it again, so
// it cannot sparkle. Sun side only.
float3 RemasterSpecular(float intensity, float exponent, float3 light, float3 view, float3 n)
{
    float3 old = GetSpecularLight(intensity, exponent, light, view, n);
    float gloss = saturate(intensity * s_ClassGloss);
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

static float s_GlassShadow = 0;
float3 RemasterColor(float3 c, float3 o, float3 a, float3 d, float3 s) { s_GlassShadow = s.r; c = SurfaceColour(c) * s_CraftTone; return s_ClassKeep > 0 ? SurfaceLit((c + o) * (a + d * s)) : GetColor(c, o, a, d, s); }
float3 RemasterColor(float3 c, float3 o, float3 a, float3 d, float3 s, float3 shadow)
{
    // The original keeps a third of the sun's highlight in full shadow.
    float3 craft = 0;
    [branch] if (s_Craft > 0) craft = CraftLight(c, s_CraftView, s_CraftNormal, a, s, shadow.r);
    [branch] if (s_ClassKeep > 0) { c = SurfaceColour(c); craft += SurfaceLight(c, s_CraftView, s_CraftNormal, a, shadow.r); }
    float3 lit = (c * s_CraftTone + o) * (a + d * shadow) + craft;
    return SurfaceLit(lit + s * lerp(shadow + .333f, shadow, g_RemasterStone.y) + s_Sky * a);
}
// Window glass mirrors the sky; every pane lies a little differently. A lit window stays as it is.
static float  s_Glass = 0;
static float3 s_GlassNormal = 0, s_GlassView = 0;
void RemasterGlass(float2 uv, float3 t, float3 b, float3 n, float3 view)
{
    [branch] if (g_Surface.x > 0)
    {
        float4 mask = tex2D(g_MaskMap, uv);
        s_Glass = mask.g * saturate(1 - mask.r * g_WindowLight.x) * g_Surface.z;
        s_GlassView = normalize(view);
        float2 wave = float2(sin(uv.x * 61 + 2 * sin(uv.y * 47)), sin(uv.y * 53 + 2 * sin(uv.x * 67)));
        s_GlassNormal = normalize(normalize(n) + (normalize(t) * wave.x + normalize(b) * wave.y) * .045f);
    }
}
float3 RemasterGlassFog(float4 fog, float3 c)
{
    [branch] if (s_Glass > 0)
    {
        float3 r = reflect(-s_GlassView, s_GlassNormal);
        float mirror = .10f + .75f * pow(1 - saturate(dot(s_GlassView, s_GlassNormal)), 3);
        float3 sky = GetAmbientLight(r) * (.7f + .5f * saturate(r.z));
        float3 sun = g_PSSunDiffuseColor.rgb * (.55f * pow(saturate(dot(r, g_PSSunDirection.xyz)), 90) * s_GlassShadow);
        c = saturate(lerp(c, sky, s_Glass * mirror) + sun * s_Glass);
    }
    return ApplySimpleFog(fog, c);
}
#define GetWorldSpaceNormal RemasterNormal
#define GetSpecularLight RemasterSpecular
#define ApplySimpleFog RemasterGlassFog
#define GetColor RemasterColor
#endif
#ifdef REMASTER_ROCK
float3 RemasterBright(float4 fog, float3 c)
{
    c *= s_Shade;
    // Bare rock in full sun: red and green would be cut off before blue, a pale green stripe. The colour stays, only the
    // brightest channel goes through the shoulder.
    float most = max(max(c.r, max(c.g, c.b)), .01f);
    float3 bare = c * (RemasterWhite(most, 1).r / most);
    return ApplySimpleFog(fog, lerp(lerp(c, bare, g_RemasterRock.x > 0), RemasterWhite(c, 1), s_Snow));
}
#define ApplySimpleFog RemasterBright
#define GetShadowFactor RemasterShadow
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
    // Joints of paving are painted darker than its stones. The same layers hold single light pebbles in soil: at full
    // height those stood 16 cm out of the ground, each with a black shadow.
    [branch] if (paved > 0)
    {
        float drawn = (dot(tex2Dgrad(g_DetailDiffuseMap, tile * 8, dx * 8, dy * 8).rgb, .333f) - .5f) * 5;
        h = h * .15f + .35f * drawn / (1 + .6f * abs(drawn));
    }
    return clamp(h, -1, 1);
}
float2 RemasterEarthRelief(float2 tile, float2 dx, float2 dy, float3 view, float paved)
{
    float range = g_RemasterRelief.z, pixel = sqrt(length(dx) * length(dy)) * 3200, up = normalize(view).z, found = 0;
    // Gone before a shadow is as small as a pixel: as single dark dots they came and went with the distance.
    float fade = (1 - smoothstep(.12f, .55f, pixel / max(range, 1e-3f))) * saturate(up * 5 - .6f);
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
            cover = max(cover, (RemasterEarthHeight(tile + way * found + to * now, dx, dy, paved) - start - now) / (.35f + .8f * now));
        }
        s_Sun = 1 - saturate(cover) * fade * g_RemasterRelief.w * .6f;
    }
    return way * found;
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
// 0 up to 40 m, 1 from 150 m, where the layers begin to end: until then everything that the base ground does not have is
// gone but the fine detail, namely the mean of the detail picture and the highlight.
static float s_Away = 0;

// Every layer is laid on from above, so a steep flank draws its picture out into long smears. There it is taken from the two
// sides as well, by the shares of the slope; the height of a place is the camera's less that of the view.
float4 g_FarEdge : register(c199);   // zw and the zw of the next one: height from the depth, as in remaster_farground.hlsl
float4 g_FarMap  : register(c203);
static float  s_Steep = 0;
static float3 s_Side = 0;      // the game's own detail on the flank
static float3 s_SideBump = 0;
float4 RemasterSide(sampler2D own, float2 uv, float2 dx, float2 dy, float share, inout float3 game)
{
    [branch] if (share <= .01f) return 0;
    game += (tex2Dgrad(g_DetailDiffuseMap, uv * 8, dx * 8, dy * 8).rgb - .5f) * share;
    // Drawn out no longer, the flank needs forms of its own: the same picture 32 m wide as hollows and ribs.
    return (RemasterLayer(own, uv, dx, dy) * 1.5f + (tex2Dgrad(own, uv + .37f, dx, dy) - .5f) * 3) * share;
}
float4 RemasterFlank(sampler2D own, float3 at, float3 dx, float3 dy, float3 n)
{
    float3 share = pow(max(0, abs(n) - .2f), 3); share /= max(dot(share, 1), 1e-4f);
    // Slopes of a picture are (-dh/du, +dh/dv): u and v lie along two world axes, z downwards.
    float4 x = RemasterSide(own, at.yz, dx.yz, dy.yz, share.x, s_Side), y = RemasterSide(own, at.xz, dx.xz, dy.xz, share.y, s_Side), z = RemasterSide(own, at.xy, dx.xy, dy.xy, share.z, s_Side);
    s_SideBump = float3(y.x + z.x, x.x - z.y, x.y + y.y);
    return x + y + z;
}

// detail: 8 repeats per tile. colour: place in the ground colour map.
// view: 0 in the near programs, whose normals lie in the frame of the ground; they tell the depth instead.
void RemasterGround(inout float4 coord, float2 colour, float2 place, float3 view, float depth)
{
    s_Away = saturate((length(view) - 4000) / 11000) * g_SeasonBare.w;
    float2 tile = coord.zw / 8, dx = ddx(tile), dy = ddy(tile), cx = ddx(colour);
    bool framed = view.z == 0;
    float2 map = coord.xy * g_FarMap.y * 100;
    float down = framed ? -(g_FarEdge.z * depth + g_FarEdge.w * map.x + g_FarMap.z * map.y + g_FarMap.w) : view.z - g_SeasonGrass.w;
    float3 at = float3(tile, down / 3200), ax = ddx(at), ay = ddy(at), up;
    if (framed)
    {
        // No map of normals there: the slope of the surface itself. at.z runs downwards.
        up = cross(ax, ay) * float3(1, 1, -1); up = up / max(length(up), 1e-20f) * (up.z < 0 ? -1 : 1);
    }
    else up = normalize(GetWorldSpaceNormal(coord.xy));
    s_Steep = (framed ? g_FarEdge.z != 0 : view.z > 0 && g_SeasonGrass.w > 0) ? 1 - smoothstep(.70f, .88f, up.z) : 0;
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
        [branch] if (s_Steep > .01f)
        {
            float4 side = 0;
            [branch] if (grass) side = RemasterFlank(g_RemasterGrass, at, ax, ay, up); else side = RemasterFlank(g_RemasterSoil, at, ax, ay, up);
            d = lerp(d, side, s_Steep);
            if (soft) k = lerp(k, g_RemasterEarth * .6f, s_Steep);
        }
        RemasterApply(d, k, grass);
        if (framed) s_SideBump = float3(dot(s_SideBump, normalize(float3(1, 0, 0) - up * up.x)), dot(s_SideBump, normalize(float3(0, 1, 0) - up * up.y)), dot(s_SideBump, up));
        s_Bump = lerp(s_Bump, s_SideBump * k.x, s_Steep);
        s_Shift = float2(d.x, -d.y) * (k.w * scale);
    }
}

float4 RemasterBase(float2 uv, float3 modifier)
{
    float4 c = GetBaseColor(uv + s_Shift, g_SeasonBare.w > 0 ? .5f : modifier);
    c.rgb += SeasonTint(c.rgb) * g_SeasonBare.w;
    float3 mean = tex2Dlod(g_DetailDiffuseMap, float4(.5f, .5f, 0, 12)).rgb - .5f;
    float3 side = (s_Side - mean * s_Away) * (PSConstant1.y * s_Gain * s_Steep * 1.4f);
    s_Gain *= 1 - s_Steep;
    return float4(RemasterTone(c.rgb) + side - mean * (PSConstant1.y * s_Gain * s_Away), c.a);
}
float3 RemasterTerrainSpecular(float i, float e, float3 l, float3 v, float3 n, float m) { return GetTerrainSpecularLight(i, e, l, v, n, m) * (1 - s_Away); }
// Between two materials the higher parts win; 0 and 1 stay. High parts gain more than low
// parts lose: thinner layers everywhere would uncover the bare colour map below.
// The game's opacity goes above 1, and its own parallax scales with it.
float RemasterAlpha(float2 uv)
{
    float full = GetAlpha(uv), a = saturate(full);
    return clamp(full + (s_Height > 0 ? s_Height : s_Height * .35f) * 4 * a * (1 - a), 0, max(full, 1));
}
float3 RemasterGroundFog(float4 fog, float3 c) { return ApplySimpleFog(fog, RemasterWhite(c, RemasterPale(c) * (g_RemasterEarth.x > 0))); }
#define ApplySimpleFog RemasterGroundFog
#undef g_HighPassFactor
#define g_HighPassFactor (PSConstant1.y * s_Gain)
#define GetBaseColor RemasterBase
#define GetAlpha RemasterAlpha
#define GetTerrainSpecularLight RemasterTerrainSpecular
#define GetTerrainDiffuseLight RemasterTerrainDiffuse
#endif
#define GetAmbientLight RemasterAmbient
#define GetDiffuseLight RemasterDiffuse

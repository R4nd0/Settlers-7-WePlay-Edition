// Remaster water (docs/REMASTER-WATER.md). Own code only.
//
// tools/remaster/water.py compiles this for the river, lake and map border
// water of the game. The inputs are what the game's own vertex programs hand
// over; the constants and textures below c216 and s12 are the game's.
// Lengths are centimetres, z is up.
// MORE compiles the additions (ocean, shores, rapids), STRONG their strong look, OCEAN the
// ocean's own inputs. Without them the programs are the plain river and border.
#ifndef MORE
#define MORE 0
#endif
#ifndef STRONG
#define STRONG 0
#endif
#ifndef OCEAN
#define OCEAN 0
#endif
sampler2D   g_Waves     : register(s0);   // the game's river normals, foam grain in alpha
#if OCEAN
sampler2D   g_Copy      : register(s4);   // the ocean binds both elsewhere
sampler2D   g_Distance  : register(s0);
#else
sampler2D   g_Copy      : register(s1);   // the game's half size scene copy
sampler2D   g_Distance  : register(s4);   // distance along the camera axis / far distance
#endif
#if MORE && !OCEAN
samplerCUBE g_Around    : register(s5);   // the game's own picture of the sky for its river
#endif
sampler2D   g_Shore     : register(s7);   // water depth of the map; alpha: border mask
sampler2D   g_Detail    : register(s13);  // own: xy slope, z foam, w light net
sampler2D   g_Scene     : register(s14);  // full size scene copy of this frame

sampler2D   g_Shadow    : register(s15);  // the game's shadow of this frame, red 1 = shade; lent for the draw, g_Mode.z says so

float4 g_Camera      : register(c0);      // near plane size, near, far
float4 g_Screen      : register(c1);
float4 g_Eye         : register(c3);
float4 g_Sun         : register(c5);
float4 g_SunLight    : register(c6);      // colour of the map's sun or moon
float4 g_SunSpecular : register(c7);
float4 g_Sky[6]      : register(c12);     // ambient cube, [4] from above
float4 g_Haze        : register(c22);
float4 g_BorderWater : register(c32);     // -, reflectiveness, density, plane height
float4 g_BorderColor : register(c33);
float2 g_BorderScale : register(c34);
float4 g_World       : register(c75);
float4 g_Timer       : register(c80);     // milliseconds
float4 g_ViewProjection[4] : register(c218);  // columns, from the host
float4 g_Look        : register(c222);    // clearness, foam, reflection, waves
float4 g_Mode        : register(c223);    // x: 1 = full size scene copy bound, y: 0 = calm, 1 = strong look
#if MORE
float4 g_More        : register(c180);    // x: seconds, y: 1 = this frame has an ocean
float4 g_SeaFog      : register(c181);    // the ocean's colour, density (per metre)
float4 g_SeaLevel    : register(c182);    // x: height
float4 g_Feet[16]    : register(c160);    // where falling water lands: two ends of a line; lowest and highest point, 1
#endif

struct RiverIn
{
    float4 color      : COLOR0;
    float4 screen     : TEXCOORD0;
    float3 world      : TEXCOORD1;
    float4 texcoord   : TEXCOORD3;
    float3 flow       : TEXCOORD5;
    float4 misc       : TEXCOORD6;        // alpha test, reflectiveness, density, plane height
    float3 scattering : TEXCOORD7;
    float4 extinction : TEXCOORD8;
};
struct BorderIn
{
    float4 screen     : TEXCOORD0;
    float3 world      : TEXCOORD1;
    float2 texcoord   : TEXCOORD3;
    float3 scattering : TEXCOORD4;
    float4 extinction : TEXCOORD5;
    float2 mask       : TEXCOORD6;
};

float3 Project(float3 p)                  // screen position, distance along the axis
{
    float4 c = g_ViewProjection[0] * p.x + g_ViewProjection[1] * p.y + g_ViewProjection[2] * p.z + g_ViewProjection[3];
    return float3(c.xy / c.w * float2(.5f, -.5f) + .5f, c.w);
}
float SceneDistance(float2 uv) { return tex2Dlod(g_Distance, float4(uv + g_Screen.zw * .5f, 0, 0)).r * g_Camera.w; }
float3 SceneColor(float2 uv) { return g_Mode.x > 0 ? tex2Dlod(g_Scene, float4(uv, 0, 0)).rgb : tex2Dlod(g_Copy, float4(uv, 0, 0)).rgb; }

float Fade(float x) { return exp(-x * x); }  // rules of distance: no place where they start or end

float3 Sky(float z)
{
    return lerp(g_Haze.rgb, g_Sky[4].rgb, saturate(z * 1.2f));
}

// The banks as the mirrored ray meets them; nothing met: the sky.
float3 Reflection(float3 p, float3 r, float noise)
{
    float3 sky = Sky(r.z);
    float t = 60, last = 0, hit = 0, near = 0, far = 0;
    [unroll] for (int n = 0; n < 10; ++n)
    {
        float3 q = Project(p + r * t);
        float d = SceneDistance(q.xy), behind = q.z - d;
        if (hit < .5f && behind > 0 && behind < t * .7f + 80) { hit = 1; near = last; far = t; }
        last = t; t *= 1.55f;
    }
    [unroll] for (int k = 0; k < 4; ++k)
    {
        float middle = (near + far) * .5f;
        float3 q = Project(p + r * middle);
        if (q.z > SceneDistance(q.xy)) far = middle; else near = middle;
    }
    float2 uv = Project(p + r * far).xy;
    float2 edge = saturate(min(uv, 1 - uv) * 12);
    return lerp(sky, SceneColor(uv), hit * edge.x * edge.y * saturate(2 - far / 2200));
}

#if MORE
#if !OCEAN
// Night: the river's own light as the game draws it, from its normals, its direction of the light and its picture of the
// sky. rgb: glints where a wave leans to the moon, and the lane of its mirror; w: how much of the sky it shows.
#define CALM_ 1.6f   // longer, calmer glints than single pixels
float4 Moonlit(float2 at, float3 flow, float shore, float3 v, float2 dx, float2 dy, out float3 sky)
{
    float2 t = at / 1024, base = g_Timer.xy / 50000;
    float turn = frac(g_Timer.x / 600), back = turn - 1;
    dx *= CALM_ / 1024.0f; dy *= CALM_ / 1024.0f;
    float4 a = tex2Dgrad(g_Waves, t + base + flow.xy * .25f * turn, dx, dy), b = tex2Dgrad(g_Waves, t * 1.25f - base + flow.xy * .085f * turn, dx, dy);
    float4 c = tex2Dgrad(g_Waves, t + base + flow.xy * .25f * back, dx, dy), d = tex2Dgrad(g_Waves, t * 1.25f - base + flow.xy * .085f * back, dx, dy), e = tex2Dgrad(g_Waves, t * .5f + base * float2(-.5f, .5f), dx, dy);
    float3 n = lerp(a.xyz + b.xyz, c.xyz + d.xyz, turn) + e.xyz;
    float foam = lerp(a.a * b.a, c.a * d.a, turn) * e.a, torn = saturate(foam - .05f);
    foam = saturate((torn * torn * 500 + pow(1 - shore, 6) * foam * 34) * flow.z);  // white water, silver under the moon
    n = normalize(n * 2 - 3);
    sky = texCUBElod(g_Around, float4(n - 2 * dot(n, v) * v, 0)).rgb;
    float share = dot(v, normalize(n * float3(.9f, .9f, 1))); share = 1 - clamp(share * share * 1.4f, .78f, .96f);
    float lean = dot(n.xy, g_Sun.xy), lane = saturate(dot(n, normalize(g_Sun.xyz - v))); lean *= lean;
    return float4(g_SunSpecular.rgb * float3(1.5f, 1.45f, 1.1f) * (saturate(lean * lean * 290 * g_Sun.z) + pow(lane, 96) * .5f) + foam * float3(.52f, .57f, .68f), share);
}
#endif

// Rings of single drops: one per cell and beat, each time at another place; xy slope, z height. Only while the game draws rain.
float3 Drops(float2 at, float cell, float beat)
{
    float2 p = at / cell, c = floor(p), k = frac(c / 64) * 64;
    float turn = beat + frac(sin(dot(k, float2(12.99f, 78.23f))) * 437.58f), t = frac(turn), n = fmod(floor(turn), 64);
    float2 o = p - c - .3f - .4f * frac(sin(float2(dot(k, float2(26.65f, 11.13f)), dot(k, float2(9.17f, 41.71f))) + n * 7.31f) * 437.58f);
    float r = length(o), away = r - t * .32f;
    float wave = cos(away * 48) * saturate(1 - abs(away) * 9) * (1 - t) * saturate(r * 30);
    return float3(o / max(r, 1e-3f), 1) * wave;
}

// Falling water lands here: x foam, y mist, zw slope of the rings that run away from it.
float4 Foot(float2 at, float plane_, float time, out float2 way)
{
    float4 sum = 0;
    way = 0;  // along the fall, and away from it
    [unroll] for (int n = 0; n < 8; ++n)
    {
        float4 line_ = g_Feet[n * 2], place = g_Feet[n * 2 + 1];
        float2 ab = line_.zw - line_.xy, p = at - line_.xy;
        float size_ = max(length(ab), 1), t = dot(p, ab) / (size_ * size_), k = saturate(t);
        float2 out_ = p - ab * k; float d = length(out_);
        float here = place.z * saturate((plane_ - place.x + 60) / 60) * saturate((place.y - plane_) / 150 - .3f);
        float size = here * exp(-d * d / 176000);
        // Round the ends the threads fan out: there the direction counts, not the place.
        way = size > sum.x ? float2(k * size_ + n * 137 + dot(out_, ab) / (max(d, 1) * size_) * 260, d) : way;
        sum.x = max(sum.x, size); sum.y = max(sum.y, here * exp(-d / 560));
        sum.zw += out_ / max(d, 20) * (cos(d / 30 - time * 5) * size * saturate(d / 60));
    }
    return sum;
}
#endif

// Shade on shallow water, where the game has it: its mask at the bed under this point. A soft edge that the waves bend instead of
// the hard one of the mask. What stands before the bed (rocks, banks) has its own shade and does not count.
float Shade(float2 uv, float own, float2 at, float range, float time)
{
    float2 wide = float2(g_Camera.z / g_Camera.x, g_Camera.z / g_Camera.y) / max(range, 1);
    float2 bend = (tex2Dlod(g_Detail, float4(at / 420 - time * .02f, 0, 1)).xy - .5f) * 70;
    float sum = 0, all = 0;
    [unroll] for (int n = 0; n < 8; ++n)
    {
        float2 o; sincos(n * 2.4f, o.x, o.y);
        float2 q = uv + (o * sqrt((n + .3f) / 8) * 45 + bend) * wide;
        float w = saturate(2 - abs(SceneDistance(q) / own - 1) * 12) + .001f;
        sum += w * tex2Dlod(g_Shadow, float4(q, 0, 0)).r; all += w;
    }
    return sum / all;
}

float4 Water(float4 screen, float3 world, float3 deep, float reflectiveness, float density, float plane_, float3 flow, float shore, float3 crest)
{
    float2 uv = screen.xy / screen.w;
    float3 view = world - g_Eye.xyz;      // to the surface, one unit of axis distance is view / screen.w
    float range = length(view);
    float3 v = view / range;
#if MORE
    float time = g_More.x * .55f;         // one slow clock for all water: no seam between river and ocean, calm at rest
#else
    float time = g_Timer.x * .001f;
#endif
    float2 at = world.xy;
    // How much of a clear day the map's sun or moon gives: about 0 at night, .1 in rain, 1 in sunshine.
    float day = dot(g_SunLight.rgb, float3(.3f, .59f, .11f));
    // Rain and a covered sky, about .73: the land is grey, so the water has no blue sky to show. 0 in sunshine and at night.
    float grey = saturate((1 - day) / .26f);
    day = smoothstep(.2f, .7f, day);
    grey = grey * grey * (3 - 2 * grey) * day;
#if MORE && !OCEAN
    // Dusk: as weak as a covered sky, but its light is red (red over blue .46, sunshine .17, rain and night below 0). The sky over the
    // river is still blue. Not on the sea: without the grey it turned to a glaring blue.
    float evening = smoothstep(.25f, .42f, (g_SunLight.r - g_SunLight.b) / max(g_SunLight.r, .01f));
    grey *= 1 - evening;
#endif

#if MORE
#if !OCEAN
    // At the brink of a fall the river's own mesh goes down like a wall. Pictures laid out by the place on the
    // map have one point there for the whole height and became straight lines.
    float3 face = cross(ddx(world), ddy(world)); face /= max(length(face), 1e-4f);
    float cliff = smoothstep(.45f, .8f, 1 - abs(face.z));
#endif
    // What stands around the point: height of the scene above the surface. Ground that rises to a bank and
    // things that stand in the water (pillars, rocks, hulls) differ in the depth the map itself has there.
    float close = 0, ring = 45 + screen.w * .003f, solid = 0;
    float2 away = 0;
    [unroll] for (int i = 0; i < 14; ++i)
    {
        float2 o; sincos(i < 8 ? i * .7854f + .4f : i * 1.0472f + .1f, o.x, o.y);
        float3 q = float3(at + o * ring * (i < 8 ? (i % 2 ? 1 : 2.1f) : 3.7f), world.z), s = Project(q);
        float height = g_Eye.z + (q.z - g_Eye.z) * SceneDistance(s.xy) / s.z - plane_;
        float there = saturate(height / 30 + 1) * saturate(3 - height / 60);
        if (i < 8) close += there * (i % 2 ? .16f : .09f);
#if !OCEAN
        there *= saturate(tex2Dlod(g_Shore, float4(q.xy / g_World.xy, 0, 0)).r * 60 - .4f);
#endif
        there *= i < 8 ? (i % 2 ? .13f : .075f) : .045f;
        solid += there; away -= o * there;
    }
    away /= max(length(away), 1e-3f);
#endif

    // Waves: two calm sizes everywhere, a finer one that follows the current.
    float rush = saturate(flow.z * 2);
    float alive = smoothstep(.03f, .14f, flow.z);  // the map gives lakes, ponds and swamps no current: no foam there
    float phase = frac(time / 3 + tex2D(g_Detail, at / 9000).z), back = phase - 1;
    float2 push = flow.xy * 420;
    float4 a = tex2D(g_Detail, at / 1900 + frac(time * float2(.011f, .017f)));
    float4 b = tex2D(g_Detail, at.yx / 800 + frac(time * float2(-.031f, .023f)));
    float4 c = lerp(tex2D(g_Detail, (at - push * phase) / 520 + .3f), tex2D(g_Detail, (at - push * back) / 520 + .3f), phase);
    float2 slope = (a.xy - .5f) * 1.0f + (b.yx - .5f) * .8f + (c.xy - .5f) * (.6f + rush);
#if MORE
    // Swell and ripples in turned directions and sizes that share no period: no pattern from afar.
    // Every rule of distance fades over the whole range the camera travels: no place where it starts or ends is seen.
    float near_ = Fade(range / 17500);
    float close_ = Fade(range / 36000);             // small swell gives way to the long one with distance
    float blur = 2.2f * (1 - close_);               // and loses its grain: no glimmer from afar
    float4 s1 = tex2Dbias(g_Detail, float4(float2(dot(at, float2(.83f, .56f)), dot(at, float2(-.56f, .83f))) / 7300 + time * float2(.0042f, .0061f), 0, blur));
    float4 s2 = tex2D(g_Detail, float2(dot(at, float2(.39f, -.92f)), dot(at, float2(.92f, .39f))) / 3170 + time * float2(-.0083f, .0067f));
    float gust = tex2D(g_Detail, at / 41000 + time * .0007f).z * .6f + tex2D(g_Detail, at.yx / 23700 - time * .0009f).z * .4f;
    // A river ends in the ocean: near its level the river takes the ocean's waves and colour.
    float sea = OCEAN ? 1 : g_More.y * saturate(1.6f - abs(world.z - g_SeaLevel.x) / 110);
    float4 s3 = tex2Dbias(g_Detail, float4(float2(dot(at, float2(.98f, -.21f)), dot(at, float2(.21f, .98f))) / 19700 + time * float2(-.0016f, .0023f), 0, blur));
    float2 swell = (float2(dot(s1.xy - .5f, float2(.83f, -.56f)), dot(s1.xy - .5f, float2(.56f, .83f))) * (.45f + .65f * close_)
                  + float2(dot(s2.xy - .5f, float2(.39f, .92f)), dot(s2.xy - .5f, float2(-.92f, .39f))) * .9f * close_
                  + float2(dot(s3.xy - .5f, float2(.98f, .21f)), dot(s3.xy - .5f, float2(-.21f, .98f))) * .8f) * (.3f + gust * 1.3f);
    float2 ripple = (tex2D(g_Detail, at / 263 + slope * .04f + time * float2(.071f, -.052f)).xy - .5f) * near_ * (.5f + gust * .7f) * lerp(1, .6f, sea);
    slope = lerp(slope, swell * 1.05f + slope * (.12f + .4f * near_) * (.6f + gust * .6f), sea) + ripple * (STRONG ? lerp(1.2f, .55f, sea) : .3f) + crest.xy * .8f * near_;
    deep = lerp(deep, g_SeaFog.rgb / max(g_SeaFog.w, .01f) * float3(.70f, .66f, .92f), sea);
    density = lerp(density, .15f, sea);
    alive = max(alive, sea);
    // Rings run away from what stands in moving water or rocks on the sea; the swell of the current piles up before
    // it and leaves a torn trail behind. Still water stays still.
    float stir = max(sea * .75f, saturate(alive * (.35f + rush))) * near_;
    float rings = saturate(solid * 7) * saturate(1.5f - solid * 1.7f) * stir;
    slope += away * cos(solid * 34 + time * 3) * rings * (STRONG ? .5f : .3f);
    float drops = 0;
    [branch] if (g_More.w > .01f)
    {
        float near_rain = Fade(range / 6000);
        float3 sum = Drops(at, 118, time * 2.3f) + Drops(at.yx + 57, 171, time * 1.9f).yxz + Drops(at + 211, 83, time * 2.8f) * .7f;
        sum *= saturate(g_More.w * 1.4f) * near_rain * (STRONG ? 1 : .7f);
        slope += sum.xy * 1.6f; drops = sum.z;
    }
#if !OCEAN
    float2 down = flow.xy / max(flow.z, 1e-3f);
    float lee = 0;
    [unroll] for (int w = 1; w < 5; ++w)
    {
        float3 q = float3(at - down * w * w * 34 - down * ring, world.z), s = Project(q);
        float height = g_Eye.z + (q.z - g_Eye.z) * SceneDistance(s.xy) / s.z - plane_;
        lee = max(lee, saturate(height / 30 + 1) * saturate(3 - height / 60) * saturate(tex2Dlod(g_Shore, float4(q.xy / g_World.xy, 0, 0)).r * 60 - .4f) * (1.1f - w * .22f));
    }
    lee *= stir * (1 - sea);
#endif
    float4 foot = 0;
    float2 way = 0;
    [branch] if (g_More.z > 0) foot = Foot(at, plane_, time, way) * float4(1, 1, .28f, .28f);
    slope += foot.zw * near_;
#if !OCEAN
    slope *= 1 - cliff;
#endif
    float2 large = lerp(slope, swell * 1.05f + crest.xy * .5f * near_, .7f * sea);  // what the sky share follows
#endif
    // Water that the map paints dark, as in swamps, stays dark and quiet: no turquoise lift, less sky.
    float light = dot(deep, float3(.3f, .59f, .11f)), lift = smoothstep(.13f, .2f, light);
#if MORE
    lift = max(lift, sea);
#endif
    float2 rough = slope * g_Look.w;
    slope = rough * lerp(.6f, 1, lift);
    float3 normal = normalize(float3(-slope * .5f, 1));

    // Bed below: exact point of the ray, and the one the bent ray meets.
    float straight = SceneDistance(uv);
    float depth = max(0, plane_ - (g_Eye.z + view.z * straight / screen.w));
    float2 bent = Project(float3(at - slope * min(depth, 160) * .38f, world.z)).xy;
    float met = SceneDistance(bent);
    if (met < screen.w) { bent = uv; met = straight; }
    float path = max(0, met - screen.w) / screen.w * range;
    float below = max(0, plane_ - (g_Eye.z + view.z * met / screen.w));
    float3 bed = SceneColor(bent);

#if MORE && !OCEAN
    // The colour follows the depth of the map in a circle of twelve metres, not the bed under the pixel: a crest hides
    // the deep behind it, so the pixel's own depth jumps there and drew a hard line across the river, and a thin
    // brown one where the crest nears the surface. Banks, where the circle is mostly land, keep their true depth.
    float even = 0;
    [unroll] for (int e = 0; e < 14; ++e)
    {
        float2 o; sincos(e * 2.4f, o.x, o.y);
        even += tex2Dlod(g_Shore, float4((at + o * sqrt((e + .5f) / 14) * 1200) / g_World.xy, 0, 0)).r / 14;
    }
    even *= 2000;                                  // the map stores twenty metres in one byte
    float same = min(max(even, 1) * pow(max(below, 1) / max(even, 1), .1f), below * 4 + 60);  // a breath of the relief stays
    float tone = lerp(below, same, smoothstep(40, 130, even) * saturate(below / 8));
    path *= tone / max(below, 1);
#else
    float tone = below;
#endif

    // Light net on the bed, strongest in shallow water.
#if MORE
    // At its place on the ground, along the light: two nets, bright where both have a line, soft with depth.
    float2 floor_ = at + view.xy * max(0, met - screen.w) / screen.w + g_Sun.xy / max(g_Sun.z, .3f) * below;
    float soft = saturate(below / 260) * 2 + (1 - Fade(range / 14000)) * 1.5f;
    float n1 = tex2Dbias(g_Detail, float4(floor_ / 430 + slope * .035f + frac(time * float2(.013f, .008f)), 0, soft)).w;
    float n2 = tex2Dbias(g_Detail, float4(floor_.yx / 570 - slope * .03f - frac(time * float2(.009f, .012f)), 0, soft)).w;
    float net = min(n1, n2) * 1.25f + n1 * n2 * .6f - .12f;  // lines brighter, the rest a little darker: the ground keeps its tone
    bed *= 1 + day * net * (1 - .7f * g_More.w) * float3(1.05f, 1, .86f) * (STRONG ? 1.9f : 1.4f) * saturate(below / 30) * saturate(1.5f - below / 260) * Fade(range / 8500);
#else
    float net = tex2D(g_Detail, at / 420 + slope * .05f + frac(time * float2(.02f, .013f))).w * tex2D(g_Detail, at.yx / 610 - frac(time * float2(.017f, .021f))).w;
    bed *= 1 + day * net * 2.4f * saturate(below / 40) * saturate(1.6f - below / 160);
#endif

    // Colour of the water body: red goes first, the game's own colour remains.
    // The first half metre stays clear, so banks and sandbars keep their own warm colour.
#if MORE
    float strong = STRONG;
#else
    float strong = g_Mode.y;
#endif
    strong *= lift;
    float clear_ = saturate(tone / 230);
#if MORE
    // A flat bay takes a tone of the water from half a metre on, so it runs into the deep river without a hard border.
    clear_ = (1 - exp(-tone / 160)) * lerp(1, .6f + .4f * saturate(tone / 150), strong);
#else
    clear_ *= lerp(1, saturate(tone / 150), strong);
#endif
    float reach = (1000 - density * 990) * 1.5f * g_Look.x;
    float3 through = exp(-(path * .6f + tone * .6f) * clear_ / reach * lerp(float3(1.6f, 1.02f, .86f), float3(2.1f, .95f, .85f), strong));
#if MORE
    through *= 1 - lerp(.42f, .22f, sea) * lift * smoothstep(10, 70, tone);
#endif
    float3 shallow = lerp(deep, light * float3(.74f, 1.08f, 1.14f), .3f) * 1.15f;
    float3 body = lerp(shallow, deep * float3(.8f, .8f, .88f), saturate(tone / (reach * 1.3f)));
    // Strong: the same hue, lifted toward a muted green where light still reaches the bed. A full turquoise stood out of
    // the game's autumn colours like a tropical sea.
    float3 own = deep / max(light, 1e-3f);
    float3 lagoon = lerp(own, float3(.62f, 1.05f, 1.05f), .35f) * (light * .95f + .05f * day);
    float3 open_ = deep * float3(.8f, .95f, 1.02f) + light * float3(.0f, .02f, .08f);
    body = lerp(body, lerp(lagoon, open_, smoothstep(.15f, 1.7f, tone / reach)), strong);
    body *= (1 + dot(slope, -g_Sun.xy) * (MORE ? 1.6f : .35f)) * lerp(.65f, 1, lift) * lerp(.7f, 1, day);
#if MORE
    // From the bank outward: warm and clear, a green tone over sand, then the colour of the deep.
    float shelf = saturate(tone / 55) * saturate(1.6f - tone / 190) * lift * day * (1 - sea * .6f);
    body = lerp(body, light * float3(.62f, 1.02f, 1.10f), shelf * (STRONG ? .5f : .25f));
#if OCEAN
    float lee = 0;
#endif
    body = lerp(body, light * float3(.95f, 1.3f, 1.3f) + .05f * day, saturate(foot.y * foot.y * .7f + lee * .25f) * lift);  // full of air
#endif
    body = lerp(body, dot(body, float3(.3f, .59f, .11f)) * float3(.41f, .52f, .63f), grey * .93f);
#if MORE
    // At night the depth is dark and slightly blue, the bed does not shine through as by day.
    body = lerp(dot(body, float3(.3f, .59f, .11f)) * float3(.45f, .7f, 1.2f), body, day);
    through *= lerp(.45f, 1, day);
#if !OCEAN
    through *= 1 - .4f * evening;  // red light on the bed: the river looked like dry stones
#endif
#endif
    float3 color = lerp(body, bed, through);

    // Mirror.
#if MORE
    // Calmer with distance: there a mirrored edge, a line of light or a spark is smaller than a pixel and only blinks.
    float calm_ = Fade(range / 9500);
    float3 flat_ = normalize(float3(normal.xy * .2f, normal.z));
#else
    float3 flat_ = normalize(float3(normal.xy * .2f, normal.z));
#endif
    float3 r = reflect(v, flat_); r.z = abs(r.z);
#if MORE
    // The share of the sky follows the large waves: with the fine ones it flickered more than the original.
    float facing = saturate(-dot(v, normalize(float3(-large * g_Look.w * .5f, 1))));
#else
    float facing = saturate(-dot(v, normal));
#endif
    float mirror = saturate((.05f + .75f * pow(1 - facing, 4)) * reflectiveness * 1.5f * g_Look.z);
    // Strong: more sky at every angle, in broad slow patches as passing clouds give. Both follow
    // only the large waves: with the fine ones the sky share flickered more than the original.
    float broadside = saturate(-dot(v, normalize(float3(normal.xy * .4f, normal.z))));
    float cloud = tex2Dbias(g_Detail, float4((at + v.xy / (.35f - v.z) * 1500) / 26000 + time * .0011f, 0, 3.5f)).z;
    float broad = saturate((.09f + .75f * pow(1 - broadside, 3)) * reflectiveness * 1.5f * g_Look.z) * (.72f + .56f * smoothstep(.1f, .9f, cloud));
#if MORE
    // The open sea shows them wide and faint: from afar they would be a pattern.
    float veil = tex2Dbias(g_Detail, float4(float2(dot(at, float2(.6f, .8f)), dot(at, float2(-.8f, .6f))) / 91000 + time * .0006f, 0, 2.5f)).z;
    broad = lerp(broad, min(mirror * 1.15f + .05f, .62f) * (.8f + .25f * smoothstep(.2f, .8f, veil) + .12f * smoothstep(.2f, .8f, cloud)), sea);
#endif
    mirror = lerp(mirror, broad, strong * day) * lerp(.35f, 1, lift) * lerp(.6f, 1, day);
    #if MORE
    float3 image = lerp(Sky(r.z), Reflection(world, r, 0), .3f + .7f * calm_);  // far banks and masts: more sky than picture
#else
    float3 image = Reflection(world, r, 0);
#endif
    image = lerp(image, dot(image, float3(.3f, .59f, .11f)) * float3(.53f, .62f, .73f), grey * .93f);
    color = lerp(color, image, saturate(mirror) * saturate(depth / 12));

#if MORE && !OCEAN
    // The evening sky lies on the river at every angle, more where a wave leans away: a cool band between red banks.
    color = lerp(color, g_Sky[4].rgb * float3(1.0f, 1.12f, 1.08f), evening * reflectiveness * (.38f + .5f * (1 - broadside)) * saturate(depth / 12));
#endif

    // Sun glitter: broad sheen and small sparks, both only where the sun mirrors.
    float3 h = normalize(g_Sun.xyz - v);
    float sheen = pow(saturate(dot(normal, h)), 90) * .35f;
    float3 fine = normalize(float3(normal.xy * 2.2f, normal.z));
    float spark = pow(saturate(dot(fine, h)), 350) * 1.1f;
#if MORE
    spark *= lerp(1, .16f * Fade(range / 8500), sea);
#endif
    color += (sheen * (1 + strong * .8f) + spark * Fade(range / 15000)) * g_SunSpecular.rgb * g_Look.z * saturate(depth / 20);
    // Weak light, a moon above all. As in the original: a pale sheen of the clouded night sky in
    // broad patches, and glints where a wave leans toward the light, from wherever one looks.
    float3 moon = lerp(dot(g_SunSpecular.rgb, float3(.3f, .59f, .11f)), g_SunSpecular.rgb, .4f);
    float dusk = (1 - day) * lerp(.35f, 1, lift) * saturate(reflectiveness * 1.4f) * saturate(depth / 20);
    float2 grain_ = tex2D(g_Detail, at.yx / 215 + rough * .06f + frac(time * float2(.037f, -.029f))).xy - .5f;
    float lean = saturate(dot(-(rough * .55f + grain_ * 1.5f), g_Sun.xy) * 1.35f), ripple_ = Fade(range / 28000);
#if !MORE
    color = lerp(color, min(moon * 2.4f, .6f), dusk * lerp(.19f, .08f, 1 - Fade(range / 20000)) * (.55f + .9f * smoothstep(.25f, .7f, cloud)));
#elif OCEAN
    // The open sea at night is a dark blue one looks into; only toward the horizon it takes the sky, without the edges of clouds.
    color *= lerp(1, float3(.55f, .62f, .8f), 1 - day);
    color = lerp(color, min(moon * 2.4f, .6f) * float3(.22f, .42f, .95f), dusk * (.03f + .3f * (1 - facing) * (1 - facing)) * (.85f + .3f * cloud));
#endif
#if MORE
#if OCEAN
    color += smoothstep(.3f, .8f, lean) * smoothstep(.45f, .75f, a.z * .6f + b.z * .4f) * .45f * dusk * ripple_ * moon * g_Look.z;
#else
    float2 dx = ddx(at), dy = ddy(at);
    [branch] if (day < .99f)
    {
        float3 around; float4 glow = Moonlit(at, flow, shore, v, dx, dy, around);
        float much = (1 - day) * reflectiveness * saturate(depth / 20);
        color = lerp(color, min(around, .36f) * float3(.92f, 1.02f, 1.2f), saturate(glow.w * much * 3));
        color += glow.rgb * much * saturate(1.5f - range / 20000);
    }
#endif
#else
    color += smoothstep(.24f, .72f, lean) * smoothstep(.38f, .72f, a.z * .6f + b.z * .4f) * 1.1f * dusk * ripple_ * moon * g_Look.z;
#endif

    // Foam where anything meets the surface: height of the scene around the point.
#if !MORE
    float close = 0, ring = 45 + screen.w * .003f;
    [unroll] for (int i = 0; i < 8; ++i)
    {
        float2 o; sincos(i * .7854f + .4f, o.x, o.y);
        float3 q = float3(at + o * ring * (i % 2 ? 1 : 2.1f), world.z), s = Project(q);
        float height = g_Eye.z + (q.z - g_Eye.z) * SceneDistance(s.xy) / s.z - plane_;
        close += saturate(height / 30 + 1) * saturate(3 - height / 60) * (i % 2 ? .16f : .09f);
    }
#endif
    close = saturate(close + saturate(1 - depth / 22) * .5f);
    float swash = .5f + .5f * sin(time * 1.1f + a.z * 9 + b.z * 4);
    float lather = lerp(c.z, b.z, .4f);
    float rim = smoothstep(1.02f - close * (.62f + .22f * swash), 1.35f - close * .6f, lather + .28f);
#if MORE
    float step_ = min(fwidth(depth), 60);         // depth from one pixel to the next: a foam line narrower than a pixel is no line but a dotted edge
    rim *= saturate(1.4f - step_ / 26);
#endif
    // White water only where the surface itself falls (rapids, cascades).
    float3 tilt = cross(ddx(world), ddy(world));
    float steep = saturate(1 - abs(tilt.z) / max(length(tilt), 1e-4f));
#if MORE
    // Foam where a fall lands: threads that run outward, away from it, and thin out.
    float splash = 0, drawn = 1;
    [branch] if (foot.x > .01f)
    {
        float out1 = tex2Dlod(g_Detail, float4(way.x / 240, (way.y - time * 130) / 700, 0, range / 2600)).z, out2 = tex2Dlod(g_Detail, float4(way.x / 105 + .3f, (way.y - time * 200) / 430, 0, range / 1500)).z;
        splash = smoothstep(.72f - foot.x * .5f, 1.3f - foot.x * .4f, out1 * .5f + out2 * .4f + lather * .3f) * saturate(foot.x * 2.5f) * (STRONG ? .95f : .7f);
        drawn = lerp(1, .62f + .62f * (out1 * .45f + out2 * .55f), saturate(foot.x * 2.5f));  // threads stay visible inside the white
    }
#endif
#if OCEAN
    float white = 0, fall = 0;
#if MORE
    white = splash;
#endif
#else
    float4 g1 = tex2D(g_Waves, (at - push * phase) / 1024), g2 = tex2D(g_Waves, (at - push * back) / 1024 + .37f);
    float grain = lerp(g1.a, g2.a, phase);
    float white = smoothstep(.02f, .25f, steep) * (.2f + .6f * smoothstep(.3f, .95f, lather + grain * .5f)) + pow(1 - shore, 6) * grain * flow.z * .6f;
    float fall = smoothstep(.02f, .25f, steep);
#if MORE
    // Rapids: strands torn by the current, dark water between them, more of both where it is steep.
    // Drawn out along the current by the mean of several places on one line.
    float strand = 0;
    [unroll] for (int s = 0; s < 4; ++s)
        strand += lerp(tex2D(g_Detail, (at + down * s * 44 - push * 1.9f * phase) / 330 + .13f).z, tex2D(g_Detail, (at + down * s * 44 - push * 1.9f * back) / 330 + .61f).z, phase) / 4;
    strand = saturate((strand - .5f) * 1.7f + .5f);
    float torn = smoothstep(.6f, 1.5f, strand * .85f + grain * .6f + fall * .15f);
    // On the wall the threads are laid out by its height. The sheets of the fall hang before it.
    torn = lerp(torn, smoothstep(.5f, .8f, tex2Dlod(g_Detail, float4((at.x + at.y * .7f) / 330, world.z / 1700 + time * .3f, 0, max(log2(range / 900), 0))).z), cliff);
    white = lerp(white, torn * .8f, fall) + torn * saturate(rush * 1.4f - .7f) * .45f;
    // Trail behind pillars and rocks; churned water where a fall lands.
    white += lee * smoothstep(.55f, 1.05f, strand * .6f + lather * .5f) * (STRONG ? .75f : .45f);
    white = max(white * (1 - foot.x * .35f), splash);
#endif
#endif
    float foam = saturate(rim * .6f * (1 - fall) * alive + white) * g_Look.y * lerp(MORE ? .85f : .4f, 1, day);
    float3 lit = saturate(g_Sky[4].rgb * .75f + g_SunSpecular.rgb * .45f);
    lit = lerp(dot(lit, float3(.3f, .59f, .11f)) * float3(.97f, 1, 1.01f), lit, .25f);
#if MORE
    lit = lerp(dot(g_SunSpecular.rgb, float3(.3f, .59f, .11f)) * float3(1.15f, 1.35f, 1.7f), lit, day);  // silver with a breath of blue
#endif
#if MORE
    lit *= lerp(1, float3(1.02f, 1, .97f), day);  // shade cools it later on: white water starts a breath warm
    // Shore: lines of foam run up the beach and thin out; the last centimetres are wet ground.
    float slow = tex2D(g_Detail, at / 5300 + time * .003f).z, size = lerp(.4f, 1, sea);
    float beat = depth / (62 * size) + time * .13f + slow * 2.6f, wide = fwidth(depth) / (62 * size);
    float saw = frac(beat), line_ = smoothstep(.45f, .93f, saw) * (1 - smoothstep(.93f, 1, saw));
    float reach_ = saturate(1.25f - depth / (165 * size)) * saturate(depth / (9 * size)) * saturate(1.4f - wide * 1.5f);
    float lace = smoothstep(.95f, 1.45f, lather + line_ * .62f + b.z * .25f);
    foam = saturate(foam * lerp(1, .8f, sea) + (lace * .8f + line_ * lather * .3f) * reach_ * (.55f + .45f * calm_) * (STRONG ? 1 : .55f) * g_Look.y * lerp(.55f, 1, sea) * alive * lerp(.5f, 1, day));
#if STRONG
    // White caps on the open sea: few, small, in the gusts.
    float cap = smoothstep(1.02f, 1.3f, a.z * .55f + c.z * .4f + s2.z * .35f) * smoothstep(.5f, .75f, gust) * near_ * sea * saturate(depth / 250 - .4f);
    foam = saturate(foam + cap * .5f * day * calm_ * calm_);
#endif
    // White water in the shade, below a fall and where the river itself falls: the scene without water tells how much light the place has.
    float churned = max(saturate(foot.x * 2.5f), fall);
    [branch] if (churned > .01f)
    {
        float2 wide_ = float2(g_Camera.z / g_Camera.x, g_Camera.z / g_Camera.y) * 110 / max(range, 1);
        float3 around = (SceneColor(uv + wide_ * float2(1, .4f)) + SceneColor(uv - wide_ * float2(1, .4f)) + SceneColor(uv + wide_ * float2(-.4f, 1)) + SceneColor(uv - wide_ * float2(-.4f, 1))) / 4;
        float3 y = float3(.3f, .59f, .11f);
        lit *= lerp(1, .77f, churned * (1 - smoothstep(.20f, .38f, dot(around, y) / max(dot(lit, y), .1f))));
    }
    color = lerp(color, lit * (.88f + .24f * lather) * drawn, foam * .85f);
    color *= 1 + drops * .3f;
    color += lit * max(0, drops) * lerp(.10f, .22f, day);  // the crest of a ring takes light from the sky
    // Spray that hangs over the place, in slow swaths.
    float swath = tex2Dbias(g_Detail, float4(at / 1300 + time * float2(.05f, .035f), 0, 3)).z * .6f + tex2Dbias(g_Detail, float4(at.yx / 700 - time * float2(.06f, -.04f), 0, 3)).z * .4f;
    color = lerp(color, lit * .97f, saturate(foot.y * smoothstep(.2f, .8f, swath) * (STRONG ? .5f : .3f)) * lerp(.5f, 1, day));
    float run = (5 + 4.5f * sin(time * .8f + slow * 9)) * lerp(.55f, 1.5f, sea) + 1.5f;
    float wet = 1 - smoothstep(run * .35f, run + 2, depth), damp = smoothstep(0, run * .6f, depth);  // dry ground runs into wet
    float3 ground = SceneColor(uv);
    color = lerp(color, lerp(ground, ground * float3(.74f, .72f, .71f) + Sky(r.z) * mirror * .25f, damp), wet * saturate(1.6f - step_ / 3));  // seen as a strip only from near: thinner it is a dark line
    // Where the bank is steep or far the wet strip is narrower than a pixel: there the water sets in over the first pixels.
    // Only beside a bank: a crest under water has the same jump in depth and showed as a thin line of ground.
#if !OCEAN
    color = lerp(color, ground, cliff * .8f);     // the wall behind a fall is thin, as in the original
#endif
    color = lerp(ground, color, smoothstep(0, 1, depth / (step_ * 5 * saturate(close * 4) + 1)));
#else
    color = lerp(color, lit, foam * .85f);
    // Still water ends in a soft wet edge.
    color *= 1 - .22f * (1 - alive) * smoothstep(0, 4, depth) * (1 - smoothstep(4, 13, depth));
#endif
#if MORE
    // Last of all: the program has no registers left for it before. Only where the ground can still be made out: over the deep
    // sea the mask says shade everywhere.
    [branch] if (g_Mode.z > 0)
    {
        float2 there = screen.xy / screen.w + 1e-5f;   // read anew: kept from above it would cost a register all the way
        float own = SceneDistance(there), under = max(0, plane_ - (g_Eye.z + (world.z - g_Eye.z) * own / screen.w));
        float shade = Shade(there, own, world.xy, screen.w, g_More.x) * smoothstep(5, 60, under) * (1 - smoothstep(500, 1300, under));
        color *= 1 - shade * (.36f + .25f * smoothstep(.25f, .7f, dot(color, float3(.3f, .59f, .11f))));
    }
#endif
    return float4(color, 1);
}

float4 River(RiverIn i) : COLOR
{
    clip(i.misc.x);
    float shore = saturate(tex2D(g_Shore, i.world.xy / g_World.xy).r * 4);
    float3 color = Water(i.screen, i.world, i.color.rgb * .5f, i.misc.y, i.misc.z, i.misc.w, i.flow, shore, 0).rgb;
    color = lerp(i.scattering + color * i.extinction.xyz, color, i.extinction.w);
    return float4(color, 1);
}

float4 Border(BorderIn i) : COLOR
{
    float alpha = tex2D(g_Shore, i.mask * g_BorderScale).a;
    clip(alpha - .1f);
    float3 color = Water(i.screen, i.world, g_BorderColor.rgb * .5f, g_BorderWater.y, g_BorderWater.z, g_BorderWater.w, 0, 1, 0).rgb;
    color = lerp(i.scattering + color * i.extinction.xyz, color, i.extinction.w);
    return float4(color, alpha);
}

#if MORE
struct OceanIn
{
    float4 screen     : TEXCOORD3;
    float3 view       : TEXCOORD4;        // eye to surface
    float3 scattering : TEXCOORD6;
    float4 extinction : TEXCOORD7;
    float3 normal     : NORMAL;           // of the game's moving grid
};

#if OCEAN
float4 Ocean(OceanIn i) : COLOR
{
    float3 world = i.view + g_Eye.xyz, crest = i.normal * (i.normal.z < 0 ? -1 : 1);
    float3 color = Water(i.screen, world, 0, .75f, 0, world.z, 0, 1, float3(-crest.xy / max(crest.z, .3f), 0)).rgb;
    color = lerp(i.scattering + color * i.extinction.xyz, color, i.extinction.w);
    // Haze over the open sea: toward its end the sea takes the colour of the sky right above the horizon in the
    // same direction, from the copy of the scene, so there is no edge in any weather. The game's sea ends a third of a
    // degree below the horizon or at the far plane, so the haze goes by the angle, not by a fixed distance.
    float range = length(i.view), dip = -i.view.z / range, end_ = max(.0065f, -i.view.z / (g_Camera.w * .95f));
    float haze_ = (1 - smoothstep(end_ * 1.15f, end_ * 4.5f, dip)) * smoothstep(30000, 100000, range) * g_Mode.x;
    [branch] if (haze_ > 0)
    {
        // No sky to be seen (land up to the top, or the horizon is above the picture): the game's own haze colour.
        float2 way = i.view.xy / max(length(i.view.xy), 1) * 1200000;
        float3 above = g_Haze.rgb;
        [unroll] for (int n = 2; n >= 0; --n)
        {
            float3 q = Project(float3(g_Eye.xy + way, g_Eye.z + 8000 + 45000 * n)), sum = 0;
            float open = 0;
            [unroll] for (int k = -2; k <= 2; ++k)  // land in the way: a little higher, with a soft change
            {
                float2 at = float2(q.x + k * .008f, q.y);
                float free_ = SceneDistance(at) > g_Camera.w * .99f;
                sum += SceneColor(at) * free_; open += free_;
            }
            above = lerp(above, sum / max(open, 1), open / 5 * saturate(q.y * 25));
        }
        color = lerp(color, above, haze_);
    }
    return float4(color, 1);
}
#endif
#endif

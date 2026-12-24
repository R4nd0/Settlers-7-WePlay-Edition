// Remaster water (docs/REMASTER-WATER.md). Own code only.
//
// tools/remaster/water.py compiles this for the river, lake and map border
// water of the game. The inputs are what the game's own vertex programs hand
// over; the constants and textures below c216 and s12 are the game's.
// Lengths are centimetres, z is up.
#ifndef BORDER
#define BORDER 0
#endif
sampler2D   g_Waves     : register(s0);   // the game's river normals, foam grain in alpha
sampler2D   g_Copy      : register(s1);   // the game's half size scene copy
sampler2D   g_Distance  : register(s4);   // distance along the camera axis / far distance
sampler2D   g_Shore     : register(s7);   // water depth of the map; alpha: border mask
sampler2D   g_Detail    : register(s13);  // own: xy slope, z foam, w light net
sampler2D   g_Scene     : register(s14);  // full size scene copy of this frame

float4 g_Camera      : register(c0);      // near plane size, near, far
float4 g_Screen      : register(c1);
float4 g_Eye         : register(c3);
float4 g_Sun         : register(c5);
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

float4 Water(float4 screen, float3 world, float3 deep, float reflectiveness, float density, float plane_, float3 flow, float shore)
{
    float2 uv = screen.xy / screen.w;
    float3 view = world - g_Eye.xyz;      // to the surface, one unit of axis distance is view / screen.w
    float range = length(view);
    float3 v = view / range;
    float time = g_Timer.x * .001f;
    float2 at = world.xy;

    // Waves: two calm sizes everywhere, a finer one that follows the current.
    float rush = saturate(flow.z * 2);
    float phase = frac(time / 3 + tex2D(g_Detail, at / 9000).z), back = phase - 1;
    float2 push = flow.xy * 420;
    float4 a = tex2D(g_Detail, at / 1900 + frac(time * float2(.011f, .017f)));
    float4 b = tex2D(g_Detail, at.yx / 800 + frac(time * float2(-.031f, .023f)));
    float4 c = lerp(tex2D(g_Detail, (at - push * phase) / 520 + .3f), tex2D(g_Detail, (at - push * back) / 520 + .3f), phase);
    float2 slope = (a.xy - .5f) * 1.0f + (b.yx - .5f) * .8f + (c.xy - .5f) * (.6f + rush);
    slope *= g_Look.w;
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

    // Light net on the bed, strongest in shallow water.
    float net = tex2D(g_Detail, at / 420 + slope * .05f + frac(time * float2(.02f, .013f))).w * tex2D(g_Detail, at.yx / 610 - frac(time * float2(.017f, .021f))).w;
    bed *= 1 + net * 2.4f * saturate(below / 40) * saturate(1.6f - below / 160);

    // Colour of the water body: red goes first, the game's own colour remains.
    // The first half metre stays clear, so banks and sandbars keep their own warm colour.
    float strong = g_Mode.y;
    float clear_ = saturate(below / 230);
    clear_ *= lerp(1, saturate(below / 150), strong);
    float reach = (1000 - density * 990) * 1.5f * g_Look.x;
    float3 through = exp(-(path * .6f + below * .6f) * clear_ / reach * lerp(float3(1.6f, 1.02f, .86f), float3(2.1f, .95f, .85f), strong));
    float light = dot(deep, float3(.3f, .59f, .11f));
    float3 shallow = lerp(deep, light * float3(.74f, 1.08f, 1.14f), .3f) * 1.15f;
    float3 body = lerp(shallow, deep * float3(.8f, .8f, .88f), saturate(below / (reach * 1.3f)));
    // Strong: the same hue, lifted to turquoise green where light still reaches the bed.
    float3 own = deep / max(light, 1e-3f);
    float3 lagoon = lerp(own, float3(.42f, 1.18f, 1.12f), .6f) * (light * 1.1f + .13f);
    float3 open_ = deep * float3(.8f, .95f, 1.02f) + light * float3(.0f, .06f, .2f);
    body = lerp(body, lerp(lagoon, open_, smoothstep(.15f, 1.7f, below / reach)), strong);
    body *= 1 + dot(slope, -g_Sun.xy) * .35f;
    float3 color = lerp(body, bed, through);

    // Mirror.
    float3 flat_ = normalize(float3(normal.xy * .2f, normal.z));
    float3 r = reflect(v, flat_); r.z = abs(r.z);
    float facing = saturate(-dot(v, normal));
    float mirror = saturate((.05f + .75f * pow(1 - facing, 4)) * reflectiveness * 1.5f * g_Look.z);
    // Strong: more sky at every angle, in broad slow patches as passing clouds give. Both follow
    // only the large waves: with the fine ones the sky share flickered more than the original.
    float broadside = saturate(-dot(v, normalize(float3(normal.xy * .4f, normal.z))));
    float cloud = tex2Dbias(g_Detail, float4((at + v.xy / max(-v.z, .25f) * 5000) / 26000 + time * .0011f, 0, 3.5f)).z;
    float broad = saturate((.13f + .85f * pow(1 - broadside, 3)) * reflectiveness * 1.5f * g_Look.z) * (.5f + smoothstep(.2f, .7f, cloud));
    mirror = lerp(mirror, broad, strong);
    color = lerp(color, Reflection(world, r, 0), saturate(mirror) * saturate(depth / 12));

    // Sun glitter: broad sheen and small sparks, both only where the sun mirrors.
    float3 h = normalize(g_Sun.xyz - v);
    float sheen = pow(saturate(dot(normal, h)), 90) * .35f;
    float3 fine = normalize(float3(normal.xy * 2.2f, normal.z));
    float spark = pow(saturate(dot(fine, h)), 350) * 1.1f;
    color += (sheen * (1 + strong * .8f) + spark * saturate(1.5f - range / 14000)) * g_SunSpecular.rgb * g_Look.z * saturate(depth / 20);

    // Foam where anything meets the surface: height of the scene around the point.
    float close = 0, ring = 45 + screen.w * .003f;
    [unroll] for (int i = 0; i < 8; ++i)
    {
        float2 o; sincos(i * .7854f + .4f, o.x, o.y);
        float3 q = float3(at + o * ring * (i % 2 ? 1 : 2.1f), world.z), s = Project(q);
        float height = g_Eye.z + (q.z - g_Eye.z) * SceneDistance(s.xy) / s.z - plane_;
        close += saturate(height / 30 + 1) * saturate(3 - height / 60) * (i % 2 ? .16f : .09f);
    }
    close = saturate(close + saturate(1 - depth / 22) * .5f);
    float swash = .5f + .5f * sin(time * 1.1f + a.z * 9 + b.z * 4);
    float lather = lerp(c.z, b.z, .4f);
    float rim = smoothstep(1.02f - close * (.62f + .22f * swash), 1.35f - close * .6f, lather + .28f);
    // White water only where the surface itself falls (rapids, cascades).
    float3 tilt = cross(ddx(world), ddy(world));
    float steep = saturate(1 - abs(tilt.z) / max(length(tilt), 1e-4f));
    float4 g1 = tex2D(g_Waves, (at - push * phase) / 1024), g2 = tex2D(g_Waves, (at - push * back) / 1024 + .37f);
    float grain = lerp(g1.a, g2.a, phase);
    float white = smoothstep(.02f, .25f, steep) * (.2f + .6f * smoothstep(.3f, .95f, lather + grain * .5f)) + pow(1 - shore, 6) * grain * flow.z * .6f;
    float fall = smoothstep(.02f, .25f, steep), foam = saturate(rim * .6f * (1 - fall) + white) * g_Look.y;
    float3 lit = saturate(g_Sky[4].rgb * .75f + g_SunSpecular.rgb * .45f);
    lit = lerp(dot(lit, float3(.3f, .59f, .11f)) * float3(.97f, 1, 1.01f), lit, .25f);
    color = lerp(color, lit, foam * .85f);
    return float4(color, 1);
}

float4 River(RiverIn i) : COLOR
{
    clip(i.misc.x);
    float shore = saturate(tex2D(g_Shore, i.world.xy / g_World.xy).r * 4);
    float3 color = Water(i.screen, i.world, i.color.rgb * .5f, i.misc.y, i.misc.z, i.misc.w, i.flow, shore).rgb;
    color = lerp(i.scattering + color * i.extinction.xyz, color, i.extinction.w);
    return float4(color, 1);
}

float4 Border(BorderIn i) : COLOR
{
    float alpha = tex2D(g_Shore, i.mask * g_BorderScale).a;
    clip(alpha - .1f);
    float3 color = Water(i.screen, i.world, g_BorderColor.rgb * .5f, g_BorderWater.y, g_BorderWater.z, g_BorderWater.w, 0, 1).rgb;
    color = lerp(i.scattering + color * i.extinction.xyz, color, i.extinction.w);
    return float4(color, alpha);
}

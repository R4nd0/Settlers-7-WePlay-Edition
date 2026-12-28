// Remaster falling water, basins and lava (docs/REMASTER-WATER.md). Own code only.
//
// tools/remaster/water.py appends this to the shader source in the player's own archive:
// with FALLS or BASIN to the one of the models, with LAVA to the one of the water.
// Names without "Remaster" are declared there. Lengths are centimetres, z is up.
#ifndef STRONG
#define STRONG 0
#endif
sampler2D g_RemasterDetail : register(s13);   // own: xy slope, z foam, w light net
float4 g_RemasterCamera    : register(c0);    // near plane size, near, far
float4 g_RemasterMore      : register(c180);  // x: seconds, y: 1 = this frame has an ocean, w: rain

// How much of a clear day the map's sun or moon gives, as in the river.
#ifndef LAVA
float RemasterDay() { return smoothstep(.2f, .7f, dot(g_PSSunDiffuseColor.rgb, float3(.3f, .59f, .11f))); }
#endif

#ifdef FALLS
float4 g_RemasterEye       : register(c3);
float4 g_RemasterFeet[16]  : register(c160);  // as in the river: where falls land

// Fine threads (x), fibres (y) and spray (z) of falling water, times finer than the sheet's own scale. Noise is drawn
// out along the fall by the mean of several places on one line. a, d: what a pixel covers across and along.
float3 Threads(float2 fast, float2 slow, float2 rush, float a, float d, float2 times, float low)
{
    fast *= times; slow *= times; rush *= times; a *= times.x; d *= times.y;
    float pixel = log2(max(max(a * 4.3f, d) * 512, 1)), finer = log2(max(max(a * 9.1f, d) * 512, 1));
    float sway = (tex2Dlod(g_RemasterDetail, float4(slow * float2(.6f, 1), 0, max(pixel - 1, 0))).x - .5f) * .035f;
    float reach = times.y > 1.5f ? .046f : .078f;   // one wide sheet draws longer lines than many narrow ones over each other
    float3 sum = 0;
    [unroll] for (int s = 0; s < 4; ++s)
    {
        sum.x += tex2Dlod(g_RemasterDetail, float4(fast.x * 4.3f + sway, fast.y + s * reach, 0, pixel)).z / 4;
        sum.y += tex2Dlod(g_RemasterDetail, float4(rush.x * 9.1f + .61f - sway, rush.y + s * reach * .82f, 0, finer)).z / 4;
    }
    [branch] if (low > 0)
        sum.z = tex2Dlod(g_RemasterDetail, float4(slow * float2(2.3f, 2) + float2(sway * 2, 0), 0, pixel + 1.5f)).z * .6f + tex2Dlod(g_RemasterDetail, float4(fast * float2(3.1f, 3) + .4f, 0, pixel + 1.2f)).z * .4f;
    return sum;
}

// The game scrolls the same coordinate at two speeds, each by a part of 1. Sums of whole multiples of
// both stay free of a jump: 2 * fast - slow runs one and a half times as fast.
float4 Falls(PSWaterfallIn i) : COLOR
{
    float2 fast = i.m_TexCoord.xy, slow = i.m_TexCoord.zw, rush = float2(fast.x, 2 * fast.y - slow.y);
    float3 n = normalize(i.m_Normal), t = normalize(i.m_Tangent), v = normalize(i.m_View.xyz);

    // Where the game's colour leaves nothing of the sheet, nothing is worked out.
    float shape = tex2D(g_BaseMap, fast).r + tex2D(g_BaseMap, slow).g - i.m_WaterParameter.y;
    float2 across = float2(ddx(fast.x), ddy(fast.x)), along = float2(ddx(fast.y), ddy(fast.y));
    [branch] if (shape < -.2f || i.m_WaterParameter.x <= 0) return 0;

    // How far down: 1 at the top of the fall, 0 where it lands.
    float2 at = g_RemasterEye.xy - i.m_View.xy;
    float high = 1;
    [loop] for (int k = 0; k < min(g_RemasterMore.z, 8); ++k)
    {
        float4 ends = g_RemasterFeet[k * 2], place = g_RemasterFeet[k * 2 + 1];
        float2 ab = ends.zw - ends.xy, p = at - ends.xy;
        float away = length(p - ab * saturate(dot(p, ab) / max(dot(ab, ab), 1)));
        high = min(high, saturate((i.m_View.w - place.x) / max(place.y - place.x, 1)) + saturate(away / 300 - 1.5f));
    }
    float low = 1 - smoothstep(.05f, .5f, high);

    // The game's own strands in three speeds. Edges and gaps of the sheet stay where its colour puts them.
    float third = tex2Dlod(g_BaseMap, float4(rush.x * 1.7f + .37f, rush.y, 0, log2(max(max(length(across) * 1.7f, length(along)) * 512, 1)))).r;
    // A fall is built of several overlapping sheets, each with its own size. Where one is stretched the strands are taken
    // finer, so length and width go on where two sheets meet. size: centimetres of fall per unit of the texture.
    float3 px = ddx(i.m_View.xyz), py = ddy(i.m_View.xyz);
    float size = length(py * across.x - px * across.y) / max(abs(across.x * along.y - across.y * along.x), 1e-9f);
    float stretch = smoothstep(.3f, .7f, log2(max(size, 1) / 1250));
    float a_ = length(across), d_ = length(along);
    float3 threads = 0;
    [branch] if (stretch < 1) threads = Threads(fast, slow, rush, a_, d_, float2(1, 1), low) * (1 - stretch);
    [branch] if (stretch > 0) threads += Threads(fast, slow, rush, a_, d_, float2(1.35f, 3), low) * stretch;
    float contrast = lerp(1.7f, 1.25f, stretch) / sqrt(1 - 2 * stretch * (1 - stretch));   // the mean of two pictures is flatter than one
    float thread = (threads.x - .5f) * contrast, fibre = (threads.y - .5f) * contrast;
    // and the game's strands once more in small, torn patches in place of combed lines.
    float torn = tex2Dlod(g_BaseMap, float4(fast.x * 2.6f + .19f, fast.y * 2, 0, log2(max(max(a_ * 2.6f, d_ * 2) * 512, 1)))).r - .3f;
    float inside = saturate(shape * 2.6f + .1f);
    float dense = shape * .95f + ((third - .25f) * .35f + thread * .24f + fibre * (STRONG ? .2f : .13f) + .22f) * inside;
    // Lower down the threads tear and turn into spray: soft puffs that fall more slowly.
    dense = lerp(dense, dense * .55f + threads.z * .5f * inside, low * .75f);
    float cover = smoothstep(-.08f, .84f, dense) * i.m_WaterParameter.x;

    // No hard line where the sheet meets rock or water.
    float2 uv = i.m_ScreenCoord.xy / i.m_ScreenCoord.w;
    float gap = tex2D(g_DepthMap, uv).r * g_RemasterCamera.w - i.m_ScreenCoord.w;
    float soft = smoothstep(0, 60, gap);
    cover *= soft;

    // Light: broad folds of the sheet, bright on the sun's side, a little clearer in the gaps.
    float bend = (third - .4f) * .5f + thread * .5f;
    float3 m = normalize(n + t * bend + float3(0, 0, .35f));
    float sun = dot(g_PSSunDirection.xyz, m), through = saturate(dot(g_PSSunDirection.xyz, -v)) * .25f;
    float3 ambient = GetAmbientLight(m);
    float3 light = g_PSSunDiffuseColor.rgb * (saturate(sun * .5f + .5f) * .85f + through);   // spray hands light round to its far side
    // White water stays white: of a blue sun, moon or sky (a fall in the shade of a clear day) it takes
    // the strength and only a breath of the colour.
    float3 all_ = ambient * 1.05f + light;
    float strength = dot(all_, float3(.3f, .59f, .11f));
    float blue = saturate(max((g_PSSunDiffuseColor.b - g_PSSunDiffuseColor.r) * 3, (all_.b - all_.r) * 3 / max(strength, .05f)));
    float evening = smoothstep(.25f, .42f, (g_PSSunDiffuseColor.r - g_PSSunDiffuseColor.b) / max(g_PSSunDiffuseColor.r, .01f));  // as in the river
    all_ = lerp(all_, strength * lerp(float3(.93f, .98f, 1), float3(1.005f, 1, .985f), RemasterDay()), max(blue, .8f - .5f * evening) * lerp(.45f, 1, RemasterDay()));   // under the moon it stays blue, at dusk a little of the red stays
    // The game's own shadow of the sun on what stands behind the sheet (1 = shade), the mean of a metre or two:
    // white water in the shade of a cliff is a neutral grey, not paper.
    float2 metre = 90 / max(i.m_ScreenCoord.w, 1) * g_RemasterCamera.z / g_RemasterCamera.xy;
    float shade = 0;
    [unroll] for (int q = 0; q < 4; ++q) shade += tex2Dlod(g_ShadowMap, float4(uv + metre * (q < 2 ? float2(q * 2 - 1, .4f) : float2(.4f, q * 2 - 5)), 0, 0)).r / 4;
    float white = saturate(smoothstep(.1f, .9f, dense) + low * .15f);
    float3 color = lerp(float3(.66f, .72f, .75f), float3(.95f, .96f, .96f), white);
    color = (color + i.m_ColorMark.rgb) * all_ * (lerp(1.75f, 1.16f, RemasterDay()) + .3f * evening);   // falling water is the brightest thing of the night, as in the original
    // Bright water bends softly toward white instead of being cut; the strands are drawn after that.
    color = min(color, .72f + .24f * (1 - exp(-max(color - .72f, 0) / .24f)));
    float drawn = thread * .34f * (1 - low * .5f) + fibre * .26f + (white - .6f) * .14f + torn * .5f * stretch;
    color = saturate(color * (1 + drawn) * lerp(1, .84f, shade));
#if STRONG
    float3 half_ = normalize(g_PSSunDirection.xyz + v);
    color += g_PSSunDiffuseColor.rgb * pow(saturate(dot(m, half_)), 24) * .16f * (1 - white * .5f) * (1 - .7f * blue);
#endif
#ifdef DEFERRED_FOG
    float3 scattering, extinction;
    float fog = ComputeVolumetricFog(i.m_View.xyz / 100);
    GetScattering(tex2D(g_DepthMap, uv).r, i.m_View.w, i.m_View.xyz, fog, g_PSSunFXDirection, scattering, extinction);
    color = lerp(scattering + extinction * color, color, fog);
#endif
    // Nothing but white water: a dark tint for wet rock behind the thin parts also fell on the sheets behind this one,
    // so a fall of many sheets turned grey and showed where a single one began.
    return float4(ApplySimpleFog(i.m_FogValues, color), saturate(cover * .88f));
}
#endif

#ifdef BASIN
// Rings of single drops: one per cell and beat, each time at another place; xy slope, z height. As in the river.
float3 RemasterDrops(float2 at, float cell, float beat)
{
    float2 p = at / cell, c = floor(p), k = frac(c / 64) * 64;
    float turn = beat + frac(sin(dot(k, float2(12.99f, 78.23f))) * 437.58f), t = frac(turn), n = fmod(floor(turn), 64);
    float2 o = p - c - .3f - .4f * frac(sin(float2(dot(k, float2(26.65f, 11.13f)), dot(k, float2(9.17f, 41.71f))) + n * 7.31f) * 437.58f);
    float r = length(o), away = r - t * .32f;
    float wave = cos(away * 48) * saturate(1 - abs(away) * 9) * (1 - t) * saturate(r * 30);
    return float3(o / max(r, 1e-3f), 1) * wave;
}
// Fountains and ponds inside models: the calm river in small. The surface is flat, blended over what lies below.
float4 Basin(PSWaterIn i) : COLOR
{
    float2 at = i.m_TexCoord.xy * 150, uv = i.m_ScreenCoord.xy / i.m_ScreenCoord.w;
    float3 v = normalize(i.m_ViewDirection.xyz);
    float time = g_PSTimer;
    float4 a = tex2D(g_RemasterDetail, at / 520 + frac(time * float2(.017f, .011f)));
    float4 b = tex2D(g_RemasterDetail, at.yx / 210 + frac(time * float2(-.041f, .029f)));
    float2 slope = (a.xy - .5f) * .7f + (b.yx - .5f) * .6f;
#if STRONG
    slope += (tex2D(g_RemasterDetail, at / 93 + frac(time * float2(.067f, -.053f))).xy - .5f) * .4f;
#endif
    float drops = 0;
    [branch] if (g_RemasterMore.w > .01f)
    {
        float3 sum = (RemasterDrops(at, 61, time * 1.3f) + RemasterDrops(at.yx + 57, 89, time * 1.05f).yxz) * saturate(g_RemasterMore.w * 1.4f) * (STRONG ? 1 : .7f);
        slope += sum.xy * 1.4f; drops = max(0, sum.z);
    }
    float3 n = normalize(float3(-slope * .42f, 1));

    // Water along the ray, in centimetres: clear at the rim, teal where it is deep.
    float distance_ = tex2D(g_DepthMap, uv).r, axis = max(i.m_ScreenCoord.w, 1);
    float path = max(0, distance_ * g_RemasterCamera.w - axis) / axis * length(i.m_ViewDirection.xyz), below = path * abs(v.z);
    float stay = exp(-path / 95);
    float3 ambient = GetAmbientLight(float3(0, 0, 1));
    float3 light = ambient + g_PSSunSpecularColor.rgb * saturate(g_PSSunDirection.z) * .35f;
    float3 body = lerp(float3(.13f, .43f, .50f), float3(.05f, .26f, .37f), saturate(below / 110)) * light * 1.2f;
    // Two slow nets of light, bright where both have a line; a green tone over the shelf of the rim.
    float n1 = tex2D(g_RemasterDetail, at / 240 + slope * .05f + frac(time * float2(.013f, .008f))).w, n2 = tex2D(g_RemasterDetail, at.yx / 310 - slope * .04f - frac(time * float2(.009f, .012f))).w;
    body += (min(n1, n2) * .75f + n1 * n2 * .4f) * light * (STRONG ? .5f : .35f) * RemasterDay() * saturate(below / 25) * stay;
    body = lerp(body, dot(light, float3(.3f, .59f, .11f)) * float3(.20f, .52f, .42f), saturate(below / 20) * saturate(1.5f - below / 60) * (STRONG ? .4f : .25f));

    float facing = saturate(dot(v, n));
    float mirror = (.05f + .7f * pow(1 - facing, 4)) * (STRONG ? 1.35f : 1);
    float3 r = reflect(-v, normalize(float3(n.xy * .35f, n.z)));
    float3 above = lerp(texCUBE(g_CubeMap, r).rgb, GetAmbientLight(r), .5f) * float3(.78f, .98f, 1.12f);
    above *= lerp(saturate(dot(ambient, float3(.3f, .59f, .11f)) * 1.3f), 1, RemasterDay());
    float3 h = normalize(g_PSSunDirection.xyz + v);
    float spark = pow(saturate(dot(normalize(float3(n.xy * 1.8f, n.z)), h)), 260);

    // Night: a broken silver path toward the side of the moon, as on the river.
    float2 side = normalize(g_PSSunDirection.xy + 1e-4f);
    float road = pow(saturate(dot(normalize(float3(-v.xy, max(v.z, .2f))), normalize(float3(side, .6f))) * .5f + .5f), 6);
    spark += road * smoothstep(.5f, .85f, a.z * .5f + b.z * .5f) * (1 - RemasterDay()) * .35f;

    // A thin line of foam that breathes where the water meets the stone.
    float lap = 5 + 2 * sin(time * 1.3f + a.z * 8);
    float foam = (1 - smoothstep(lap * .3f, lap, below)) * smoothstep(.35f, .8f, b.z * .7f + a.z * .4f) * .45f;

    float cover = 1 - stay * (1 - mirror);
    float3 color = (body * (1 - stay) * (1 - mirror) + above * mirror) / max(cover, .02f);
    float white = saturate(foam + spark * .8f + drops * .15f);
    color = lerp(color, float3(.95f, .97f, .98f) * saturate(light), white);
    cover = max(cover, white) * smoothstep(0, 3, below);
    color = saturate(color + i.m_ColorMark.rgb * .5f);
#ifdef DEFERRED_FOG
    float3 scattering, extinction;
    float fog = ComputeVolumetricFog(i.m_ViewDirection.xyz / 100);
    GetScattering(distance_, i.m_ViewDirection.w, i.m_ViewDirection.xyz, fog, g_PSSunFXDirection, scattering, extinction);
    color = lerp(scattering + extinction * color, color, fog);
#endif
    return float4(ApplySimpleFog(i.m_FogValues, color), saturate(cover));
}
#endif

#ifdef LAVA
sampler2D g_RemasterScene : register(s14);    // full size copy of this frame without water
float4 g_RemasterView[4]  : register(c218);   // columns
float4 g_RemasterMode     : register(c223);   // x: 1 = scene copy bound

float4 Lava(PSLavaIn i) : COLOR
{
    // The game cuts at 0. A rough rim reaches a little further out and thins out into the ground.
    float2 at = i.m_WSPosition.xy;
    float rough = tex2D(g_RemasterDetail, at / 410).z * .16f;
    float rim = i.m_Misc.x + .02f + rough * step(.5f, g_RemasterMode.x);
    clip(rim);
    float time = g_RemasterMore.x;

    // Slow flow in two phases, no jump where one ends: a full cycle takes 24 s.
    float2 push = i.m_FlowDirection.xy * 260 + float2(14, 9);
    float phase = frac(time / 24), back = frac(phase + .5f), mix_ = smoothstep(.25f, .75f, abs(phase * 2 - 1));
    float2 a = at - push * (phase - .5f), b = at - push * (back - .5f) + 137;
    float4 plate = lerp(tex2D(g_RemasterDetail, a / 1130), tex2D(g_RemasterDetail, b / 1130), mix_);
    float4 small = lerp(tex2D(g_RemasterDetail, a / 370 + .3f), tex2D(g_RemasterDetail, b / 370 + .3f), mix_);
    float3 rock = lerp(tex2D(g_LavaColor2Map, a / 2048).rgb, tex2D(g_LavaColor2Map, b / 2048).rgb, mix_);
    float4 game = lerp(tex2D(g_LavaColor1Map, a / 2048), tex2D(g_LavaColor1Map, b / 2048), mix_);

    // Cracks: plates of about three metres, finer ones inside where it is hot, and the game's own veins.
    // Bent a little, so that no straight edge shows. The heat around a crack is the same net from a
    // coarser mip. From afar the net is finer than a pixel: there its mean glow takes over.
    float4 wander = tex2Dbias(g_RemasterDetail, float4(at / 2600, 0, 2));
    float2 bend = (wander.xy - .5f) * 70, pa = (a + bend) / 2700, pb = (b + bend) / 2700;
    float big = lerp(tex2D(g_RemasterDetail, pa).w, tex2D(g_RemasterDetail, pb).w, mix_);
    float halo = lerp(tex2Dbias(g_RemasterDetail, float4(pa, 0, 3)).w, tex2Dbias(g_RemasterDetail, float4(pb, 0, 3)).w, mix_);
    float breath = .85f + .15f * sin(time * .55f + wander.z * 7), away = saturate(length(fwidth(at)) / 60 - .3f);
    float crack = saturate(big * big * 1.5f + plate.w * plate.w * .5f * small.z * (.3f + halo * 1.4f) + game.a * game.a * .35f + away * (halo * .9f + .12f)) * breath;
    float heat = saturate(halo * 1.35f + crack * .3f - .16f + away * .2f) * breath;
    float3 fire = float3(.58f, .050f, .007f) * heat + float3(1.0f, .31f, .030f) * smoothstep(.18f, .85f, crack) + float3(.40f, .42f, .18f) * smoothstep(.7f, 1, crack);

    // Dark crust with light from above on its folds.
    float relief = saturate(.62f + (plate.x - .5f) * 1.3f + (small.y - .5f) * (STRONG ? 1.1f : .7f));
    float3 crust = rock * .42f * (.45f + relief) + float3(.012f, .010f, .010f);
    float3 color = crust * (1 - saturate(crack) * .8f) + fire * (STRONG ? 1.1f : .95f);
    color = lerp(i.m_Scattering + color * i.m_Extinction.xyz, color, i.m_Extinction.w);
    color = ApplyPSSimpleFog(float4(i.m_WSPosition, 1), color);

    float4 c = g_RemasterView[0] * i.m_WSPosition.x + g_RemasterView[1] * i.m_WSPosition.y + g_RemasterView[2] * i.m_WSPosition.z + g_RemasterView[3];
    float3 ground = tex2Dlod(g_RemasterScene, float4(c.xy / c.w * float2(.5f, -.5f) + .5f, 0, 0)).rgb;
    float inside = smoothstep(0, .16f, rim);
    ground *= lerp(1, float3(.42f, .30f, .26f), saturate(inside * 1.6f));  // scorched
    return float4(lerp(color, lerp(ground, color, inside), g_RemasterMode.x), 1);
}
#endif

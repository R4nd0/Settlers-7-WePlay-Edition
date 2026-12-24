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
float4 g_RemasterMore      : register(c212);  // x: seconds, y: 1 = this frame has an ocean

#ifdef FALLS
// The game scrolls both coordinates by a part of 1: only whole multiples of y stay free of a jump.
float4 Falls(PSWaterfallIn i) : COLOR
{
    float2 fast = i.m_TexCoord.xy, slow = i.m_TexCoord.zw;
    float3 n = normalize(i.m_Normal), t = normalize(i.m_Tangent), v = normalize(i.m_View.xyz);

    // Strands: narrow across, long in the direction of fall; they sway and tear into lumps.
    float sway = (tex2D(g_RemasterDetail, slow * float2(.7f, 1)).x - .5f) * .09f;
    float4 wide = tex2D(g_RemasterDetail, float2(slow.x + sway, slow.y) * float2(1.7f, 1) + float2(.23f, 0));
    float4 thin = tex2D(g_RemasterDetail, float2(fast.x + sway * .6f, fast.y) * float2(5.3f, 1) + float2(.61f, 0));
    float4 lump = tex2D(g_RemasterDetail, fast * float2(2.9f, 2) + float2(.37f, 0));
    float strand = wide.z * .34f + thin.z * .42f + lump.z * .24f;
#if STRONG
    float4 spray = tex2D(g_RemasterDetail, float2(fast.x - sway, fast.y) * float2(9.7f, 3) + float2(.11f, 0));
    strand = strand * .84f + spray.z * .16f;
#endif
    // The game's own picture and its vertex colour keep the shape of the fall.
    float shape = tex2D(g_BaseMap, fast).r + tex2D(g_BaseMap, slow).g - i.m_WaterParameter.y;
    float body = saturate(shape * .75f + .2f), torn = saturate((strand - .5f) * 2.4f + .5f);
    float cover = smoothstep(.04f, .72f, body * (.62f + torn * .95f)) * i.m_WaterParameter.x;

    // No hard line where the sheet meets rock or water; there it breaks into foam.
    float2 uv = i.m_ScreenCoord.xy / i.m_ScreenCoord.w;
    float gap = tex2D(g_DepthMap, uv).r * g_RemasterCamera.w - i.m_ScreenCoord.w;
    float soft = smoothstep(0, 38, gap);
    cover *= soft;

    // Light: the sheet is round where a strand stands out, bright on the sun's side, clear in its hollows.
    float bend = (thin.x - .5f) * 1.5f + (wide.x - .5f) * .9f;
    float3 m = normalize(n + t * bend + float3(0, 0, .35f));
    float sun = dot(g_PSSunDirection.xyz, m), through = saturate(dot(g_PSSunDirection.xyz, -v)) * .25f;
    float3 ambient = GetAmbientLight(m);
    float3 light = g_PSSunDiffuseColor.rgb * (saturate(sun * .7f + .3f) * .85f + through);
    float white = smoothstep(.3f, .85f, torn * .75f + body * .3f);
    float3 color = lerp(float3(.44f, .58f, .64f), float3(.95f, .97f, .98f), white) * (.74f + .34f * strand);
    color = saturate((color + i.m_ColorMark.rgb) * (ambient * 1.05f + light));
#if STRONG
    float3 half_ = normalize(g_PSSunDirection.xyz + v);
    color += g_PSSunDiffuseColor.rgb * pow(saturate(dot(m, half_)), 24) * .22f * (1 - white * .5f);
#endif
#ifdef DEFERRED_FOG
    float3 scattering, extinction;
    float fog = ComputeVolumetricFog(i.m_View.xyz / 100);
    GetScattering(tex2D(g_DepthMap, uv).r, i.m_View.w, i.m_View.xyz, fog, g_PSSunFXDirection, scattering, extinction);
    color = lerp(scattering + extinction * color, color, fog);
#endif
    return float4(ApplySimpleFog(i.m_FogValues, color), saturate(cover * .94f));
}
#endif

#ifdef BASIN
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
    float3 n = normalize(float3(-slope * .42f, 1));

    // Water along the ray, in centimetres: clear at the rim, teal where it is deep.
    float distance_ = tex2D(g_DepthMap, uv).r, axis = max(i.m_ScreenCoord.w, 1);
    float path = max(0, distance_ * g_RemasterCamera.w - axis) / axis * length(i.m_ViewDirection.xyz), below = path * abs(v.z);
    float stay = exp(-path / 95);
    float3 ambient = GetAmbientLight(float3(0, 0, 1));
    float3 light = ambient + g_PSSunSpecularColor.rgb * saturate(g_PSSunDirection.z) * .35f;
    float3 body = lerp(float3(.16f, .34f, .36f), float3(.07f, .20f, .25f), saturate(below / 110)) * light * 1.15f;
    float net = tex2D(g_RemasterDetail, at / 240 + slope * .05f).w * tex2D(g_RemasterDetail, at.yx / 330 - frac(time * .017f)).w;
    body += net * light * .35f * saturate(below / 25) * stay;

    float facing = saturate(dot(v, n));
    float mirror = (.05f + .7f * pow(1 - facing, 4)) * (STRONG ? 1.35f : 1);
    float3 r = reflect(-v, normalize(float3(n.xy * .35f, n.z)));
    float3 above = lerp(texCUBE(g_CubeMap, r).rgb, GetAmbientLight(r), .5f);
    float3 h = normalize(g_PSSunDirection.xyz + v);
    float spark = pow(saturate(dot(normalize(float3(n.xy * 1.8f, n.z)), h)), 260);

    // A thin line of foam that breathes where the water meets the stone.
    float lap = 5 + 2 * sin(time * 1.3f + a.z * 8);
    float foam = (1 - smoothstep(lap * .3f, lap, below)) * smoothstep(.35f, .8f, b.z * .7f + a.z * .4f) * .45f;

    float cover = 1 - stay * (1 - mirror);
    float3 color = (body * (1 - stay) * (1 - mirror) + above * mirror) / max(cover, .02f);
    float white = saturate(foam + spark * .8f);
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
    float phase = frac(time / 24 + tex2D(g_RemasterDetail, at / 6100).z), back = frac(phase + .5f), mix_ = abs(phase * 2 - 1);
    float2 a = at - push * (phase - .5f), b = at - push * (back - .5f) + 137;
    float4 plate = lerp(tex2D(g_RemasterDetail, a / 1130), tex2D(g_RemasterDetail, b / 1130), mix_);
    float4 small = lerp(tex2D(g_RemasterDetail, a / 370 + .3f), tex2D(g_RemasterDetail, b / 370 + .3f), mix_);
    float3 rock = lerp(tex2D(g_LavaColor2Map, a / 2048).rgb, tex2D(g_LavaColor2Map, b / 2048).rgb, mix_);
    float4 game = lerp(tex2D(g_LavaColor1Map, a / 2048), tex2D(g_LavaColor1Map, b / 2048), mix_);

    // Glowing cracks: a thin white-yellow core, orange around, deep red as far as the heat reaches.
    float breath = .8f + .2f * sin(time * .55f + plate.z * 9 + small.z * 3);
    float heat = saturate(plate.z * .62f + small.z * .3f + game.a * .4f - .28f) * breath;
    float glow = smoothstep(.30f, .74f, heat), core = smoothstep(.62f, .95f, heat);
    float3 fire = float3(.55f, .045f, .008f) * glow + float3(1.05f, .34f, .035f) * glow * glow + float3(.7f, .62f, .26f) * core;

    // Dark crust with light from above on its folds.
    float relief = saturate(.62f + (plate.x - .5f) * 1.3f + (small.y - .5f) * (STRONG ? 1.1f : .7f));
    float3 crust = rock * lerp(.34f, .2f, plate.w) * (.45f + relief) + float3(.012f, .010f, .010f);
    float3 color = crust * (1 - glow * .8f) + fire * (STRONG ? 1.1f : .9f);
    color = lerp(i.m_Scattering + color * i.m_Extinction.xyz, color, i.m_Extinction.w);
    color = ApplyPSSimpleFog(float4(i.m_WSPosition, 1), color);

    float4 c = g_RemasterView[0] * i.m_WSPosition.x + g_RemasterView[1] * i.m_WSPosition.y + g_RemasterView[2] * i.m_WSPosition.z + g_RemasterView[3];
    float3 ground = tex2Dlod(g_RemasterScene, float4(c.xy / c.w * float2(.5f, -.5f) + .5f, 0, 0)).rgb;
    float inside = smoothstep(0, .16f, rim);
    ground *= lerp(1, float3(.42f, .30f, .26f), saturate(inside * 1.6f));  // scorched
    return float4(lerp(color, lerp(ground, color, inside), g_RemasterMode.x), 1);
}
#endif

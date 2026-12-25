// Remaster windows, glowing parts, cloth, building sites and ruins (docs/REMASTER-CLOTH.md). Own code only.
//
// tools/remaster/cloth.py compiles this on the player's PC behind the player's own shader
// source. Every program first runs the program of the game and mixes its own result into it.
// All strengths 0: the picture of the original program. Alpha and clipping stay the game's.
// CLOTH_SIMPLE: the cheaper level, fewer texture reads.
float4 g_ClothGlass : register(c188);  // whole effect, sky and sun in the glass, light from inside, soft light on the frame
float4 g_ClothCloth : register(c189);  // light through cloth, folds, weave, repeats of the weave per texture
float4 g_ClothSite  : register(c190);  // relief, crisp surface, embers, charcoal
float4 g_ClothGlow  : register(c191);  // glowing parts, their soft light

static const float3 s_ClothWeights = float3(.299f, .587f, .114f);

// Bright colours bend towards white late and keep their hue, instead of losing one channel after the other.
float3 ClothSoft(float3 c)
{
    float top = max(c.r, max(c.g, c.b));
    return c * (top > .8f ? (.8f + .2f * (1 - exp((.8f - top) * 5))) / top : 1);
}

float3 ClothDeep(float3 n, float3 surface, float strength)
{
    float3 g = normalize(surface);
    return normalize(n + (n - g * dot(n, g)) * strength);
}

float3 ClothCrisp(float2 uv, float3 base)
{
#ifndef CLOTH_SIMPLE
    base = max(0, base + (base - tex2Dbias(g_BaseMap, float4(uv, 0, 2.5f)).rgb) * g_ClothSite.y);
#endif
    return base;
}

// ---- Windows ----

float4 ClothWindow(PSWindowIn i) : COLOR
{
    float4 c = PSWindowMain(i);
    float2 uv = i.m_TexCoord.xy;
    float4 mask = tex2D(g_MaskMap, uv), base = tex2D(g_BaseMap, uv);
    float3 view = normalize(i.m_WSView), eye = normalize(i.m_TSView), surface = normalize(i.m_Normal);
    float3 n = GetWorldSpaceNormal(uv, i.m_Tangent, i.m_Binormal, i.m_Normal);
    float3 sun = GetShadowFactor(i.m_ShadowCoord, g_ShadowMap);
    float3 frame = GetColor(base.rgb, i.m_ColorMark.rgb, GetAmbientLight(n), GetDiffuseLight(n), sun);

    // The room: a near box and a deeper, darker one, both moving with the view.
    float2 slant = eye.xy / (abs(eye.z) + .45f);
    float3 room = tex2D(g_WindowMap, i.m_TexCoord.zw + slant * .12f).rgb;
    float2 lamp = i.m_TexCoord.zw + slant * .3f - .5f;
#ifndef CLOTH_SIMPLE
    room = room * .75f + tex2D(g_WindowMap, (i.m_TexCoord.zw - .5f) * 1.5f + .5f + slant * .3f).rgb * .3f;
#endif
    // Painted panes (church windows) colour the light; plain ones are light blue and do not.
    float high = max(base.r, max(base.g, base.b)), low = min(base.r, min(base.g, base.b));
    float painted = smoothstep(.45f, .75f, (high - low) / (high + .02f));
    float3 tint = lerp(1, base.rgb / (high + .05f), painted);
    float near = exp(-dot(lamp, lamp) * 7);
    float3 warm = lerp(float3(1.0f, .50f, .17f), float3(1.0f, .87f, .56f), near) * tint;
    float power = saturate(g_WindowLight.x * 1.5f) * mask.r;
    float3 light = warm * (.35f + 1.15f * near + 1.6f * dot(room, s_ClothWeights)) * g_ClothGlass.z;

    // What the glass mirrors. The camera looks down, so a true mirror would show the street only:
    // the sky is folded up from there, as a painter would do it.
    float3 pane = normalize(lerp(n, surface, .45f)), mirror = reflect(-view, pane);
    mirror.z = sqrt(mirror.z * mirror.z + .03f);
    float grazing = pow(1 - saturate(dot(view, pane)), 4), amount = .36f + .64f * grazing;
    float cloud = tex2D(g_MaskMap, uv * .3f + mirror.xy * .35f).b;
    float3 sky = GetAmbientLight(mirror) * lerp(float3(1.12f, 1.1f, 1.05f), float3(.72f, .95f, 1.3f), saturate(mirror.z * 1.3f)) * (.35f + 1.9f * cloud * cloud + .5f * cloud);
    float toward = saturate(dot(normalize(mirror), g_PSSunDirection.xyz));
    float3 glint = g_PSSunDiffuseColor.rgb * float3(1, .93f, .78f) * (pow(toward, 14) * .3f + pow(toward, 160) * 1.6f) * lerp(.15f, 1, sun);

    float3 inside = lerp(frame * .55f, room * (.45f + .4f * sun), .55f);
    inside = lerp(inside, light, saturate(power));
    float3 glass = inside * (1 - .6f * amount * g_ClothGlass.y) + (sky * amount * 1.45f + glint) * g_ClothGlass.y * lerp(1, tint, .7f);
    // Lead and bars are painted on the glass: they stay in front of everything it mirrors.
    float3 around = tex2Dbias(g_BaseMap, float4(uv, 0, 3)).rgb;
    glass *= clamp((dot(base.rgb, s_ClothWeights) + .02f) / (dot(around, s_ClothWeights) + .02f), .3f, 1.7f);
    // The mask holds about .5 on plain glass.
    float3 now = lerp(frame, ClothSoft(glass), saturate(mask.g * 1.8f));
#ifndef CLOTH_SIMPLE
    // Lit panes shine on the frame around them; the smaller levels of the mask are that soft light.
    float spill = tex2Dbias(g_MaskMap, float4(uv, 0, 2.5f)).r * .6f + tex2Dbias(g_MaskMap, float4(uv, 0, 4)).r * .4f;
    now += (base.rgb + .04f) * float3(1, .62f, .27f) * (spill * (1 - mask.r) * g_WindowLight.x * 1.8f * g_ClothGlass.w);
#endif
    now = ApplySimpleFog(i.m_FogValues, now);
    c.rgb = lerp(c.rgb, now, g_ClothGlass.x);
    return c;
}

// ---- Glowing parts ----

float3 ClothEmber(float heat)  // dark red, orange, yellow
{
    return float3(saturate(heat * 2.2f), saturate(heat * 1.7f - .28f), saturate(heat * 1.5f - .85f));
}

float4 ClothGlow(PSGlowIn i) : COLOR
{
    float4 c = PSGlowMain(i), base = tex2D(g_BaseMap, i.m_TexCoord);
    float mask = tex2D(g_MaskMap, i.m_TexCoord).r;
    float3 n = GetWorldSpaceNormal(i.m_TexCoord, i.m_Tangent, i.m_Binormal, i.m_Normal);
    // Only a colourful glowing point shines; some dark roofs carry a mask as well.
    float high = max(base.r, max(base.g, base.b)), low = min(base.r, min(base.g, base.b)), hot = saturate((high - low) * 2.5f);
    float core = .75f + .25f * abs(dot(normalize(i.m_View), n));
    float3 add = base.rgb * (.35f + base.rgb) * (mask * hot * core * 1.7f * g_ClothGlow.x);
#ifndef CLOTH_SIMPLE
    float4 wide = tex2Dbias(g_BaseMap, float4(i.m_TexCoord, 0, 3.5f));
    float spill = tex2Dbias(g_MaskMap, float4(i.m_TexCoord, 0, 3.5f)).r * (1 - mask);
    float3 far = wide.rgb / (max(wide.r, max(wide.g, wide.b)) + .05f);
    add += (base.rgb + .03f) * far * far * (spill * 1.6f * g_ClothGlow.y);
#endif
    // Fog weakens the light as it does the surface; its own colour is in the result already.
    add *= ApplySimpleFog(i.m_FogValues, 1) - ApplySimpleFog(i.m_FogValues, 0);
    float some = saturate(dot(add, 1000));
    c.rgb = lerp(c.rgb, ClothSoft(c.rgb + add), some);
    return c;
}

// ---- Cloth ----

// Threads over and under each other: x and y slope, z height, 0 on average. It fades before it could shimmer.
float3 ClothWeave(float2 uv)
{
#ifdef CLOTH_SIMPLE
    return 0;
#else
    float2 p = uv * g_ClothCloth.w, size = fwidth(p);
    float fade = saturate(1.25f - 3.2f * max(size.x, size.y));
    float2 s = sin(p * 6.2832f), t = cos(p * 6.2832f);
    float over = s.x * s.y;
    return float3(t.x * s.y, s.x * t.y, over + .3f * (t.x * t.x + t.y * t.y - 1)) * (fade * g_ClothCloth.z);
#endif
}

// albedo in its own colour, light on the side that is seen, and what passes through from the other.
float3 ClothLit(float3 albedo, float3 offset, float3 ambient, float3 n, float3 view, float3 sun, float3 weave, float3 specular)
{
    float facing = dot(g_PSSunDirection.xyz, n), toward = saturate(dot(-view, g_PSSunDirection.xyz));
    float front = saturate(facing), back = saturate(-facing);
    // Cloth is matt: light reaches a little around the edge of a fold.
    front = lerp(front, saturate(facing * .85f + .15f), g_ClothCloth.y);
    float through = back * (.55f + .5f * toward) * g_ClothCloth.x;
    float3 own = albedo * albedo / (dot(albedo, s_ClothWeights) + .06f);
    float3 result = (albedo + offset) * (ambient + g_PSSunDiffuseColor.rgb * front * sun);
    // A roof of cloth shades its own lower side in the shadow map; the light through it stays.
    result += lerp(albedo, own, .5f) * g_PSSunDiffuseColor.rgb * (through * lerp(.45f, 1, sun));
    return ClothSoft(max(0, result * (1 + weave.z * .12f)) + specular);
}

float4 ClothSheet(PSFabricIn i, float4 c)
{
    float4 base = tex2D(g_BaseMap, i.m_TexCoord);
    float3 view = normalize(i.m_View), weave = ClothWeave(i.m_TexCoord);
    float2 wind = (tex2D(g_FabricMap, i.m_FabricTexCoord.xy) * 2 - 1).xy * (tex2D(g_FabricMap, i.m_FabricTexCoord.zw) * 2 - 1).xy;
    float3 n = GetWorldSpaceNormal(i.m_TexCoord, i.m_Tangent, i.m_Binormal, i.m_Normal, float3(wind * g_PSFabric.xy, 0));
    n = ClothDeep(n, i.m_Normal, .9f * g_ClothCloth.y);
    n = normalize(n + (i.m_Tangent * weave.x + i.m_Binormal * weave.y) * .14f);
    n *= dot(normalize(i.m_Normal), view) < 0 ? -1 : 1;
    float3 sun = GetShadowFactor(i.m_ShadowCoord, g_ShadowMap), ambient = GetAmbientLight(n) * GetSSAO(i.m_ScreenCoord);
    float3 specular = GetSpecularLight(tex2D(g_MaskMap, i.m_TexCoord).g * g_Specular.x, g_Specular.y, g_PSSunDirection.xyz, view, n) * (sun + .333f);
    float3 now = ClothLit(base.rgb, i.m_ColorMark.rgb, ambient, n, view, sun, weave, specular);
    c.rgb = lerp(c.rgb, ApplySimpleFog(i.m_FogValues, now), saturate(dot(g_ClothCloth.xyz, 100)));
    return c;
}
float4 ClothFabric(PSFabricIn i) : COLOR { return ClothSheet(i, PSFabricMain(i)); }
float4 ClothFabricAlpha(PSFabricIn i) : COLOR { return ClothSheet(i, PSFabricAlphaMain(i)); }

float4 ClothFlag(PSFabricFlagIn i) : COLOR
{
    float4 c = PSFabricFlagMain(i), base = tex2D(g_BaseMap, i.m_TexCoord);
    float mask = tex2D(g_MaskMap, i.m_TexCoord).r;
    float3 to = float3(i.m_Tangent.w, i.m_Normal.w, i.m_Binormal.w), view = normalize(to), weave = ClothWeave(i.m_TexCoord);
    float2 wind = (tex2D(g_FabricMap, i.m_FabricTexCoord.xy) * 2 - 1).xy * (tex2D(g_FabricMap, i.m_FabricTexCoord.zw) * 2 - 1).xy;
    float2 slope = wind * (g_PSFabric.x * (1 + g_ClothCloth.y));
#ifndef CLOTH_SIMPLE
    // The folds are painted on the cloth. Their brightness is a height; light from the side then shows them.
    float2 texel = float2(1.5f / 512, 0);
    float3 at = float3(dot(base.rgb, 1), dot(tex2D(g_BaseMap, i.m_TexCoord + texel.xy).rgb, 1), dot(tex2D(g_BaseMap, i.m_TexCoord + texel.yx).rgb, 1));
    slope += clamp((at.x - at.yz) * 2.2f, -.6f, .6f) * (g_ClothCloth.y * mask);
#endif
    float3 n = GetFabricWorldSpaceNormal(i.m_Tangent.xyz, i.m_Binormal.xyz, i.m_Normal.xyz, float3(slope + weave.xy * .14f, -1));
#ifndef CLOTH_SIMPLE
    // The game moves the cloth but not its normals: the waves come from the moved surface itself.
    float3 wave = cross(ddx(to), ddy(to));
    float size = dot(wave, wave);
    wave = size > 1e-12f ? wave / sqrt(size) : n;
    n = normalize(n + wave * (dot(wave, n) < 0 ? -.8f : .8f) * g_ClothCloth.y);
#endif
    float3 albedo = ApplyPlayerColor(base.rgb, i.m_PlayerColor, mask);
    n *= dot(n, view) < 0 ? -1 : 1;
    float3 now = ClothLit(albedo, i.m_ColorMark.rgb, g_PSSkyColor.rgb * GetSSAO(i.m_ScreenCoord), n, view, 1, weave, 0);
    // The player's colour is information: light and folds change how bright it is, never its hue.
    now = ApplySimpleFog(i.m_FogValues, now);
    float bright = clamp((dot(now, s_ClothWeights) + .01f) / (dot(c.rgb, s_ClothWeights) + .01f), .6f, 1.4f);
    float near = (ApplySimpleFog(i.m_FogValues, 1) - ApplySimpleFog(i.m_FogValues, 0)).g;
    c.rgb *= lerp(1, bright, saturate(near) * saturate(dot(g_ClothCloth.xyz, 100)));
    return c;
}

// ---- Building sites and ruins ----

float4 ClothSite(PSConstructionSiteIn i) : COLOR
{
    float4 c = PSConstructionSiteMain(i);
    float3 n = ClothDeep(GetWorldSpaceNormal(i.m_TexCoord, i.m_Tangent, i.m_Binormal, i.m_Normal), i.m_Normal, g_ClothSite.x);
    float3 base = ClothCrisp(i.m_TexCoord, tex2D(g_BaseMap, i.m_TexCoord).rgb);
    float3 now = GetColor(base, i.m_ColorMark.rgb, GetAmbientLight(n) * GetSSAO(i.m_ScreenCoord), GetDiffuseLight(n), GetShadowFactor(i.m_ShadowCoord, g_ShadowMap));
    c.rgb = lerp(c.rgb, ApplySimpleFog(i.m_FogValues, now), saturate(dot(g_ClothSite, 100)));
    return c;
}

// z of the texture coordinate: how much this part still burns; w: soot.
float4 ClothRuin(PSRubbleIn i, float4 c, float tiling)
{
    float2 uv = i.m_TexCoord.xy, drift = fmod(g_PSTimer * s_RubbleSpeed, 1);
    float burn = i.m_TexCoord.z, move = tex2D(g_MaskMap, uv * 16 + drift).b, crack = tex2D(g_MaskMap, uv * tiling).r;
    float3 n = ClothDeep(GetWorldSpaceNormal(uv, i.m_Tangent, i.m_Binormal, i.m_Normal), i.m_Normal, g_ClothSite.x);
    float3 base = ClothCrisp(uv, tex2D(g_BaseMap, uv).rgb);
    float3 lit = base * (GetAmbientLight(n) * GetSSAO(i.m_ScreenCoord) + GetDiffuseLight(n) * GetShadowFactor(i.m_ShadowCoord, g_ShadowMap)) * i.m_TexCoord.w;
    // Charred beams keep their form instead of turning black.
    float3 coal = lerp(dot(lit, s_ClothWeights), lit, .35f) * float3(.30f, .26f, .24f) * g_ClothSite.w;
    // Ash settles where the wood looks up, patchy and pale; the clean cracks of the charcoal stay dark.
    float up = smoothstep(.45f, .9f, n.z), patch = saturate(move * 1.6f - .15f);
    coal = lerp(coal, dot(lit, s_ClothWeights) * .55f * float3(1, .97f, .93f) + .012f, up * patch * .55f * g_ClothSite.w);
    // Embers breathe: places far from each other are never bright together.
    float breath = 1 + .28f * sin(g_PSTimer * 1.9f + dot(floor(uv * 6), float2(2.4f, 5.1f)) + move * 5) * g_ClothSite.z;
    float heat = saturate(crack * move * 1.5f * breath);
    float3 fire = ClothEmber(heat);
#ifndef CLOTH_SIMPLE
    float soft = tex2Dbias(g_MaskMap, float4(uv * tiling, 0, 3)).r;
    fire += float3(.42f, .11f, .02f) * (soft * (.4f + .6f * move)) * (1 - heat);
#endif
    // What no longer burns keeps soot in its hollows: the darker the painted place, the deeper.
    float soot = saturate(1 - i.m_TexCoord.w) * (1 - smoothstep(.1f, .5f, dot(base, s_ClothWeights)));
    lit *= 1 - .35f * soot * g_ClothSite.w;
    float3 now = lerp(lit * (1 + heat * burn * .5f), ClothSoft(coal + lerp(heat * float3(1, 0, 0), fire, g_ClothSite.z)), burn);
    c.rgb = lerp(c.rgb, ApplySimpleFog(i.m_FogValues, now), saturate(dot(g_ClothSite, 100)));
    return c;
}
float4 ClothRubble(PSRubbleIn i) : COLOR { return ClothRuin(i, PSRubbleMain(i), s_RubbleTiling); }
float4 ClothRubbleAlpha(PSRubbleIn i) : COLOR { return ClothRuin(i, PSRubbleAlphaMain(i), 1); }

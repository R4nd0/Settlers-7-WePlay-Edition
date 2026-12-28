// Remaster effects: smoke, dust, fire, sky, rain, lightning (docs/REMASTER-EFFECTS.md). Own code only.
//
// tools/remaster/effects.py compiles one part of this (FX_PARTICLE, FX_SKY, FX_RAIN,
// FX_LIGHTNING) on the player's PC behind the player's own shader source. Every program
// first runs the program of the game. All strengths 0: the same result as the original.
float4 g_FxSun   : register(c192);  // direction to the sun as seen: right, up, to the viewer; w: 1 = full level
float4 g_FxDraw  : register(c193);  // size of one picture in the texture; z: 1 = added to the scene; w: 1 = added times its alpha
float4 g_FxLight : register(c194);  // light of sun and sky; w: strength of the rain
float4 g_FxPart  : register(c195);  // strength of smoke, fire, sky, lightning

float FxMost(float3 c) { return max(c.r, max(c.g, c.b)); }
// Everything above `knee` comes closer to white without reaching it, and loses colour on the way:
// bright smoke and clouds keep their form and stay white, not cream.
float3 FxShoulder(float3 c, float knee, float reach)
{
    float m = FxMost(c), k = knee + (1 - knee) * (1 - exp(-max(0, m - knee) / reach));
    return m > knee ? lerp(c * (k / m), k * float3(1, .985f, .95f), saturate((m - knee) * .9f)) : c;
}

#ifdef FX_PARTICLE
// Heat gives the colour: dark red, orange, yellow, nearly white. Overlapping flames add up and
// would clip to flat yellow, so the cooler parts hold back their green.
float3 FxFlame(float3 c)
{
    float most = FxMost(c), heat = saturate(most);
    float warm = saturate((c.r - c.b) / (most + .004f) * 1.7f - .3f) * step(c.g, c.r + .004f);
    float3 hot = most * float3(1, lerp(.26f, .90f, smoothstep(.2f, 1, heat)), lerp(.03f, .55f, heat * heat * heat));
    float3 lit = lerp(c, hot, .75f * g_FxPart.y) * (1 + .4f * g_FxPart.y * heat * heat);
    // The faint rim carries the glow around the flame: a little wider and orange instead of red.
    lit += c * float3(.35f, .55f, .2f) * (g_FxPart.y * saturate(1 - most * 2.5f));
    return lerp(c, lit, warm);
}

// colour, alpha: what the game's texture and particle colour give, without scene light.
// Returns the light on this point of the puff; alpha becomes the changed cover.
float3 FxSmoke(float2 uv, float4 texel, float3 colour, float3 sky, float3 sun, inout float cover, float particle)
{
    float2 du = ddx(uv), dv = ddy(uv), picture = max(g_FxDraw.xy, .01f), cell = floor(uv / picture) * picture;
    float2 way = du * g_FxSun.x - dv * g_FxSun.y;             // toward the sun, in texture coordinates
    way /= length(way / picture) + 1e-6f;
    float2 at = (uv - cell) / picture * 2 - 1;
    float across = saturate(length(g_FxSun.xy) * 1.25f);
    // The puff as a ball: sun side and far side.
    float side = dot(at, way / picture) * across + sqrt(saturate(1 - .8f * dot(at, at))) * g_FxSun.z;
    float lit = .54f + .5f * side * g_FxPart.x, detail = 0;
    [branch] if (g_FxSun.w > .5f)
    {
        // Less smoke toward the sun than here: this point is lit; more: it lies in the shade of the puff.
        float2 low = cell + picture * .02f, high = cell + picture * .98f, wide = way * .5f;
        float near = tex2Dgrad(g_BaseMap, clamp(uv + way * .09f, low, high), du * 2, dv * 2).a;
        float far = tex2Dgrad(g_BaseMap, clamp(uv + way * .22f, low, high), du * 3, dv * 3).a;
        lit += (texel.a - .6f * near - .4f * far) * 1.5f * g_FxPart.x * (.35f + .65f * across);
        // Finer billows out of the same picture; only where one picture fills the texture.
        float fine = tex2Dgrad(g_BaseMap, frac(uv * 2.3f + .37f), du * 2.3f, dv * 2.3f).a - .42f;
        detail = fine * step(.9f, min(picture.x, picture.y)) * g_FxPart.x;
        lit += detail * .35f;
    }
    lit = saturate(lit);
    // Colourful pictures are leaves or signs, small dark ones stones: they stay as they are.
    float most = FxMost(texel.rgb), least = min(texel.r, min(texel.g, texel.b));
    float grey = 1 - saturate((most - least) / (most + .02f) * 4 - .4f);
    grey *= max(step(.9f, min(picture.x, picture.y)), smoothstep(.7f, .95f, least));
    cover *= clamp(1 + detail * grey * (1 - .6f * texel.a), .8f, 1);
    float3 plain = sky + sun, form = sky * lerp(float3(.72f, .82f, 1.0f), 1.05f, lit) + sun * lerp(.3f, 1.75f, lit) * lerp(float3(.9f, .97f, 1.1f), float3(1.04f, 1, .95f), lit);
    // Against the sun the thin edge lights up.
    form += sun * g_FxPart.x * saturate(-g_FxSun.z) * 2.4f * texel.a * (1 - texel.a);
    float amount = grey * saturate(g_FxPart.x);
    float3 made = FxShoulder(colour * form, .72f, .7f), given = saturate(colour * plain);
    // Mist, and smoke under a moon or a blue sky: it carries the colour and density of the map's
    // haze. It keeps both and only takes the shade side; white and thinner it would open the view.
    const float3 Grey = float3(.2126f, .7152f, .0722f);
    // Green counts like blue: the turquoise mist of the haunted village went cream. Unclipped, a bright one hides its tint.
    float3 tint = colour * plain;
    float cool = saturate((max(tint.g, tint.b) - tint.r) / max(FxMost(tint), .004f) * 10 - .25f);
    made = lerp(made, given * clamp(dot(made, Grey) / max(dot(given, Grey), .004f), .85f, 1), cool);
    cover = lerp(cover, 1, cool);
    return lerp(colour * plain, made, amount);
}

// The fire of burning houses and volcanoes, the only added texture of 8 by 2 pictures: 256 by 128 texels, so one
// flame has 32 by 64 and each of them covers several pixels. Two filtered reads half a texel apart take the
// squares away. at: place in the picture, 0 to 1.
float4 FxFlameAt(float2 cell, float2 at, float2 picture, float2 dx, float2 dy)
{
    const float2 Texel = float2(1.0f / 32, 1.0f / 64);
    float2 low = clamp(at - Texel * float2(.42f, .30f), Texel, 1 - Texel), high = clamp(at + Texel * float2(.42f, .30f), Texel, 1 - Texel);
    return (tex2Dgrad(g_BaseMap, cell + low * picture, dx, dy) + tex2Dgrad(g_BaseMap, cell + high * picture, dx, dy)) * .5f;
}
float2 FxFold(float2 x) { return abs(frac(x * .5f) * 2 - 1); }
// The flame near the camera. The number of its picture is the clock: the game's own timing, and it stands still in a pause.
float4 FxFire(float4 uv, float2 picture, float next)
{
    float2 cell = floor(uv.xy / picture) * picture, at = (uv.xy - cell) / picture, dx = ddx(uv.xy), dy = ddy(uv.xy);
    float clock = cell.x / picture.x + cell.y / picture.y * 8 + next, up = 1 - at.y;
    // Tongues sway, more toward the tip, and the waves run upward.
    at.x += .034f * up * (sin(at.y * 15 + clock * 1.9f) + .4f * sin(at.y * 33 + clock * 3.1f + at.x * 5));
    float4 flame = FxFlameAt(cell, at, picture, dx, dy);
    [branch] if (next > 0) flame = lerp(flame, FxFlameAt(floor(uv.zw / picture) * picture, at, picture, dx, dy), next);
    // The same flame, narrower and rising, splits the wide tongues.
    float2 fine = float2(.06f, .25f) + float2(.88f, .5f) * FxFold(float2(at.x * 2.3f + .3f, at.y * 1.1f + clock * .13f));
    float thin = tex2Dgrad(g_BaseMap, cell + fine * picture, dx * 2, dy * 2).a;
    flame.rgb *= 1 + .65f * (1 - .6f * saturate(FxMost(flame.rgb))) * (thin * 2 - .8f);
    // Nothing touches the border of the picture.
    flame.a *= saturate(min(at.x, 1 - at.x) * 12 + .15f);
    return flame;
}

float4 FxParticle(PSParticleIn i, float4 c, float soft)
{
    float4 texel = lerp(tex2D(g_BaseMap, i.m_TexCoord0.xy), tex2D(g_BaseMap, i.m_TexCoord0.zw), i.m_TexCoord1.z), given = texel;
    // Texels per pixel; from one on the texture is fine enough.
    float2 wide = float2(length(float2(ddx(i.m_TexCoord0.x), ddy(i.m_TexCoord0.x))) * 256, length(float2(ddx(i.m_TexCoord0.y), ddy(i.m_TexCoord0.y))) * 128);
    float fire = saturate((1.1f - max(wide.x, wide.y)) * 3) * saturate(g_FxPart.y) * (g_FxSun.w > .5f && g_FxDraw.z > .5f && abs(g_FxDraw.x - .125f) + abs(g_FxDraw.y - .5f) < .01f);
    [branch] if (fire > 0)
    {
        texel = lerp(texel, FxFire(i.m_TexCoord0, g_FxDraw.xy, i.m_TexCoord1.z), fire);
        c.rgb += (texel.rgb - given.rgb) * i.m_Color.rgb * (g_UseSceneBrightness ? g_PSSkyColor.rgb * K_AMBIENT + g_PSSunDiffuseColor.rgb * K_DIFFUSE : 1) * i.m_FogTransmittance;
        c.a = lerp(c.a, i.m_Color.a * texel.a * soft, fire);
    }
    float3 colour = texel.rgb * i.m_Color.rgb, sky = g_PSSkyColor.rgb * K_AMBIENT, sun = g_PSSunDiffuseColor.rgb * K_DIFFUSE;
    float3 before = g_UseSceneBrightness ? colour * (sky + sun) : colour, after = before;
    float cover = 1;
    if (g_FxDraw.z > .5f) after = FxFlame(before);
    else
    {
        float3 smoke = FxSmoke(i.m_TexCoord0.xy, texel, colour, sky, sun, cover, i.m_Color.a);
        if (g_UseSceneBrightness) after = smoke;
        else cover = 1;
    }
    c.rgb += (after - before) * i.m_FogTransmittance;
    c.a *= cover;
    // Added light hides what lies behind it only as far as it is bright. The pictures of flames and their glow are black but
    // opaque around the fire: that rectangle counted as covered and stayed without the light of the later passes.
    [branch] if (g_FxDraw.w > .5f)
    {
        float3 light = saturate(c.rgb) * saturate(c.a);  // what the game adds; unchanged
        c.a = FxMost(light);
        c.rgb = light / max(c.a, 1e-4f);
    }
    return c;
}
float4 FxParticlePlain(PSParticleIn i) : COLOR { return FxParticle(i, PSParticleMain(i), 1); }
float4 FxParticleSoft(PSParticleIn i) : COLOR { return FxParticle(i, PSSoftParticleMain(i), GetSoftParticleContrast(i.m_TexCoord1)); }
#endif

#ifdef FX_SKY
// The game's cloud noise, `way` further, with three finer octaves that give the edges form;
// dx, dy: change of the first coordinate per pixel.
float FxCloud(float2 at, float2 way, float2 dx, float2 dy)
{
    at += way;
    return tex2Dgrad(g_Perlin1Map, at, dx, dy).r + tex2Dgrad(g_Perlin1Map, at * 2, dx * 2, dy * 2).g / 2 + tex2Dgrad(g_Perlin1Map, at * 4, dx * 4, dy * 4).b / 4 + tex2Dgrad(g_Perlin1Map, at * 8, dx * 8, dy * 8).a / 8;
}
float FxBillow(float2 at, float2 dx, float2 dy)
{
    // Folded noise: round heads with thin dark valleys.
    float a = abs(tex2Dgrad(g_Perlin1Map, at * 6.3f + .31f, dx * 6.3f, dy * 6.3f).g * 2 - 1);
    float b = abs(tex2Dgrad(g_Perlin1Map, at * 13.7f + .57f, dx * 13.7f, dy * 13.7f).b * 2 - 1);
    float c = abs(tex2Dgrad(g_Perlin1Map, at * 29.1f + .13f, dx * 29.1f, dy * 29.1f).a * 2 - 1);
    return .28f - (a * .55f + b * .3f + c * .15f);
}
half4 FxCloudCover(PSCloudCoverIn i) : COLOR
{
    float4 c = PSCloudCoverMain(i);
    // Form and deep blue belong to a strong sun. Under a covered, foggy or night sky they would open
    // the cover and make it brighter than the map wants.
    float part = g_FxPart.z * lerp(.25f, 1, smoothstep(.7f, 1, dot(g_PSSunDiffuseColor.rgb, float3(.2126f, .7152f, .0722f))));
    float2 screen = i.m_ScreenCoord.xy / i.m_ScreenCoord.w;
    float reach = length(i.m_Direction), weight = saturate((2000000.0f - reach) / 1500000.0f);
    float3 ray = i.m_Direction / reach, sky = tex2D(g_SkyMap, screen).rgb;
    float2 at = i.m_TexCoord0.xy, dx = ddx(at), dy = ddy(at);
    float shape = tex2D(g_Perlin1Map, at).r + tex2D(g_Perlin1Map, i.m_TexCoord0.zw).g / 2 + tex2D(g_Perlin1Map, i.m_TexCoord1.xy).b / 4 + tex2D(g_Perlin1Map, i.m_TexCoord1.zw).a / 8;
    float whole = shape + tex2D(g_Perlin2Map, i.m_TexCoord2.xy).r / 16 + tex2D(g_Perlin2Map, i.m_TexCoord2.zw).g / 32 + tex2D(g_Perlin2Map, i.m_TexCoord3.xy).b / 64 + tex2D(g_Perlin2Map, i.m_TexCoord3.zw).a / 128;
    float bright = tex2D(g_LightMap, screen).r, toward = saturate(dot(ray, g_PSSunFXDirection.xyz)), relief = 0, billow = 0;
    [branch] if (g_FxSun.w > .5f)
    {
        // Less cloud toward the sun: lit flank; more: shade.
        float2 way = g_PSSunFXDirection.xy / (length(g_PSSunFXDirection.xy) + 1e-4f);
        billow = FxBillow(at, dx, dy);
        relief = (shape - .5f * FxCloud(at, way * .006f, dx, dy) - .5f * FxCloud(at, way * .018f, dx, dy)) * 2.6f + (billow - FxBillow(at + way * .006f, dx, dy)) * .9f + billow * .6f;
        relief *= part;
    }
    float thick = saturate(whole + billow * .22f * part - (1 - g_CloudCover)), cover = 1 - pow(g_CloudSharpness, thick * 32);
    float light = saturate(bright * lerp(1, .92f, part) + relief - thick * .3f * part);
    float3 cloud = lerp(g_CloudDarkColor.rgb * lerp(1, .92f, part), g_CloudBrightColor.rgb, light);
    cloud *= lerp(1, lerp(float3(.94f, .98f, 1.05f), float3(1.03f, 1.01f, .98f), light), part);
    cloud = ApplyBackLighting(float4(cloud, cover), ray);
    // Thin edges glow around the sun.
    float glow = pow(toward, 6);
    cloud += g_PSSunDiffuseColor.rgb * (part * .55f * glow * cover * saturate(1 - thick * 2));
    // Blue gets deeper overhead and away from the sun, warmer around it.
    float high = saturate(ray.z * 2.2f);
    sky *= lerp(1, float3(.80f, .91f, 1.03f), part * high * (1 - glow));
    sky += g_PSSunDiffuseColor.rgb * float3(.16f, .10f, .03f) * (part * pow(toward, 12));
    // Next to the sun the game's glare stays.
    float3 made = FxShoulder(lerp(sky, cloud, cover * weight), .88f, .6f);
    made = lerp(made, max(made, c.rgb), smoothstep(.93f, .995f, toward));
    c.rgb = lerp(c.rgb, made, saturate(part));
    return c;
}
#endif

#ifdef FX_RAIN
// The game draws one layer of pure white lines. Here they take part of the scene's light, and
// two finer layers stand behind the first. g_RainStrength is a threshold: 1 = no rain.
half4 FxRainCone(PSRainConeIn i) : COLOR
{
    half4 c = PSRainConeMain(i);
    float2 at = i.m_TexCoords, dx = ddx(at), dy = ddy(at);
    float front = saturate(c.a), back = 0;
    [branch] if (g_FxSun.w > .5f)
    {
        float2 one = float2(2, 1.5f), two = float2(3.3f, 2.2f);
        // The whole footprint: half of it hops from line to line and the ground behind flickers. The averaged
        // lines of the small pictures are pale, so they are raised over their own mean.
        float limit = g_RainStrength * .3f, near = tex2Dgrad(g_BaseMap, at * one + float2(.37f, 0), dx * one, dy * one).g, far = tex2Dgrad(g_BaseMap, at * two + float2(.71f, .4f), dx * two, dy * two).g;
        back = (saturate(near * 1.6f - .35f - limit) * .9f + saturate(far * 1.8f - .4f - limit) * .5f) * saturate((1 - g_RainStrength) * 4);
    }
    float3 light = lerp(1, FxShoulder(g_FxLight.rgb * float3(.95f, 1, 1.08f), .75f, .5f), .45f);
    c.rgb = lerp(c.rgb, light, g_FxLight.w);
    c.a = lerp(c.a, 1 - (1 - saturate(front * 1.15f)) * (1 - saturate(back)), g_FxLight.w);
    return c;
}
float3 FxDrop(float3 colour) { return lerp(colour, colour * lerp(1, FxShoulder(g_FxLight.rgb * float3(.95f, 1, 1.08f), .75f, .5f), .45f), g_FxLight.w); }
half4 FxRainDrops(PSRainDropsIn i) : COLOR { half4 c = PSRainDropsMain(i); c.rgb = FxDrop(c.rgb); return c; }
half4 FxRainRings(PSRainRingsIn i) : COLOR { half4 c = PSRainRingsMain(i); c.rgb = FxDrop(c.rgb); return c; }
#endif

#ifdef FX_LIGHTNING
// The mesh of a bolt has no coordinate across it: only its colour and strength can change here.
// g_FadeOut goes from 1 to 0: a strike is white at first, cools to blue and flares up again twice.
float FxStrike() { return saturate(g_FadeOut) * (.8f + .2f * cos(g_FadeOut * 19)) / (.8f + .2f * cos(19.0f)); }
half4 FxBolt(PSLightningIn i) : COLOR { half4 c = PSLightningMain(i); return lerp(c, half4(lerp(float3(.52f, .62f, 1), float3(.97f, .98f, 1), smoothstep(.15f, .7f, g_FadeOut)), saturate(FxStrike())), g_FxPart.w); }
half4 FxBoltGlow(PSLightningIn i) : COLOR { half4 c = PSLightningPostMain(i); return lerp(c, half4(lerp(float3(.42f, .50f, 1.25f), float3(.66f, .78f, 1.35f), smoothstep(.15f, .7f, g_FadeOut)), saturate(FxStrike())), g_FxPart.w); }
half4 FxCloudFlash(PSCloudPostIn i) : COLOR
{
    half4 c = PSCloudPostMain(i);
    float2 at = i.m_TexCoords * 2 - 1;
    float fall = saturate(1 - dot(at, at)), fine = tex2D(g_NoiseMap, i.m_TexCoords * 3).r, noise = tex2D(g_NoiseMap, i.m_TexCoords).r;
    float flash = noise * (.6f + .8f * fine) * fall;
    return lerp(c, half4(lerp(float3(.30f, .36f, .72f), float3(.85f, .9f, 1), flash) * .7f, saturate(flash * fall * 1.2f) * saturate(FxStrike())), g_FxPart.w);
}
#endif

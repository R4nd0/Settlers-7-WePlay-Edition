// Remaster sky: even gradient, lower end, glow of the sun (docs/REMASTER-EFFECTS.md). Own code only.
//
// Part FX_SKY, behind remaster_fx.hlsl, whose FxCloudCover gives the clouds their form.
// The game draws its sky dome into a picture of half the size with 8 bits: its gradients have steps. The dome
// ends in a hard line below the horizon, seen on maps whose far land leaves a gap.
// g_FxPart.z = 0: the same result as the original program.

// The dome's picture without its steps: the mean of a small disc. The game's sampler repeats the picture,
// so a read beyond its edge would bring the other side.
float3 FxDomeAt(float2 at) { return tex2Dlod(g_SkyMap, float4(clamp(at, .002f, .998f), 0, 0)).rgb; }
float3 FxDome(float2 at)
{
    const float2 ring[8] = {{1, 0}, {.7071f, .7071f}, {0, 1}, {-.7071f, .7071f}, {-1, 0}, {-.7071f, -.7071f}, {0, -1}, {.7071f, -.7071f}};
    float3 sum = FxDomeAt(at) * .16f;
    [unroll] for (int n = 0; n < 8; ++n)
        sum += FxDomeAt(at + ring[n] * (1.1f / 256)) * .065f + FxDomeAt(at + ring[n].yx * float2(.9239f, 1.0824f) * (2.4f / 256)) * .04f;
    return sum;
}

half4 FxSkyCover(PSCloudCoverIn i) : COLOR
{
    float4 c = FxCloudCover(i);
    float2 screen = i.m_ScreenCoord.xy / i.m_ScreenCoord.w;
    float reach = length(i.m_Direction), high = i.m_Direction.z / reach, strength = saturate(g_FxPart.z);
    float toward = saturate(dot(i.m_Direction / reach, g_PSSunFXDirection.xyz));
    // How much of the sky the clouds leave open here: the numbers of the game's own program.
    float shape = tex2D(g_Perlin1Map, i.m_TexCoord0.xy).r + tex2D(g_Perlin1Map, i.m_TexCoord0.zw).g / 2 + tex2D(g_Perlin1Map, i.m_TexCoord1.xy).b / 4 + tex2D(g_Perlin1Map, i.m_TexCoord1.zw).a / 8
        + tex2D(g_Perlin2Map, i.m_TexCoord2.xy).r / 16 + tex2D(g_Perlin2Map, i.m_TexCoord2.zw).g / 32 + tex2D(g_Perlin2Map, i.m_TexCoord3.xy).b / 64 + tex2D(g_Perlin2Map, i.m_TexCoord3.zw).a / 128;
    float open = lerp(1, pow(g_CloudSharpness, saturate(shape - (1 - g_CloudCover)) * 32), saturate((2000000.0f - reach) / 1500000.0f));
    // The sun's own disc is as small as the points and stays as it is.
    c.rgb += (FxDome(screen) - tex2D(g_SkyMap, screen).rgb) * (strength * open * (1 - smoothstep(.985f, .998f, toward)));
    // The sun is warm: its light spreads low over the horizon, wide and faint. Moon and covered sky have none.
    float3 sun = g_PSSunDiffuseColor.rgb;
    float warm = saturate((sun.r - sun.b) * 2.5f) * strength, low = 1 - smoothstep(0, .45f, high);
    c.rgb += sun * float3(1, .72f, .42f) * (warm * (1 - saturate(max(c.r, max(c.g, c.b)))) * (pow(toward, 5) * .16f * low + pow(toward, 40) * .12f * open));
    // The dome is a box open below, 5 km under the ground at 60 km away. Where it ends, the bare haze of the map
    // is seen: the last part goes into that colour. The horizon and the sea's far edge lie above and keep the dome,
    // whose colour the game's sea takes too.
    float end = smoothstep(250000, 500000, -i.m_Direction.z);  // from the eye, which is always above the ground
    c.rgb = lerp(c.rgb, g_PSSimpleFogColor.rgb, end * strength * step(.001f, dot(g_PSSimpleFogColor.rgb, 1)));
    // Less than one step of the 8 bit picture, so that a gradient has no bands.
    float grain = frac(52.9829189f * frac(dot(floor(screen * float2(4096, 4096)), float2(.06711056f, .00583715f))));
    c.rgb += (grain - .5f) * (strength / 255);
    return c;
}

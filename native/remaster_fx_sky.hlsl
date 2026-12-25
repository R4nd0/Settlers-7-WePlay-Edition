// Remaster sky: even gradient, soft lower rim, glow of the sun (docs/REMASTER-EFFECTS.md). Own code only.
//
// Part FX_SKY, behind remaster_fx.hlsl, whose FxCloudCover gives the clouds their form.
// The game draws its sky dome into a picture of a third of the screen with 8 bits and lays that over the
// screen (PSCloudCopyMain). The clouds come over it as a box, whose program reads the same picture again and
// which ends a few degrees below the horizon. The dome ends still lower, in a line with steps as large as the
// points of its picture. Both programs read the picture through one filter here, so they meet without an edge.
// g_FxPart.z = 0: the same result as the original program.

// The dome's picture with a tall soft filter: no steps, and its lower rim runs out over a tenth of the screen.
// The game's sampler repeats the picture, so a read beyond its edge would bring the other side.
float3 FxDome(float2 at)
{
    float3 sum = 0;
    [unroll] for (int n = -16; n <= 16; ++n)
        sum += tex2Dlod(g_SkyMap, float4(clamp(at + float2(0, n * .0034f), .002f, .998f), 0, 0)).rgb * ((17 - abs(n)) / 289.f);
    return sum;
}

// Less than one step of the 8 bit picture, so that a gradient has no bands.
float FxGrain(float2 screen) { return frac(52.9829189f * frac(dot(floor(screen * float2(4096, 4096)), float2(.06711056f, .00583715f)))) - .5f; }

half4 FxSkyCopy(PSCloudCopyIn i) : COLOR
{
    float4 c = PSCloudCopyMain(i);
    float strength = saturate(g_FxPart.z);
    c.rgb += (FxDome(i.m_TexCoord.xy) - tex2D(g_SkyMap, i.m_TexCoord.xy).rgb + FxGrain(i.m_TexCoord.xy) / 255) * strength;
    return c;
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
    // The sun's own disc is small and stays as it is.
    c.rgb += (FxDome(screen) - tex2D(g_SkyMap, screen).rgb) * (strength * open * (1 - smoothstep(.96f, .995f, toward)));
    // The sun is warm: its light spreads low over the horizon, wide and faint. Moon and covered sky have none.
    // It is gone where the box ends (5 km below the ground), or that line would show.
    float3 sun = g_PSSunDiffuseColor.rgb;
    float warm = saturate((sun.r - sun.b) * 2.5f) * strength * smoothstep(-430000, -100000, i.m_Direction.z), low = 1 - smoothstep(0, .45f, high);
    c.rgb += sun * float3(1, .72f, .42f) * (warm * (1 - saturate(max(c.r, max(c.g, c.b)))) * (pow(toward, 5) * .16f * low + pow(toward, 40) * .12f * open));
    c.rgb += FxGrain(screen) * (strength / 255);
    return c;
}

// Remaster foliage (docs/REMASTER-FOLIAGE.md). Own code only.
//
// tools/remaster/foliage.py compiles this on the player's PC behind the player's own
// shader source. Every program below first runs the program of the game and then adds
// light to its result. All strengths 0: the same result as the original program.
float4 g_FoliageCrown : register(c208);  // form, light through leaves, soft self shadow, cool shade
float4 g_FoliageTone  : register(c209);  // warm sun side, bark, form of billboards, light through billboards
#ifdef FOLIAGE_LAB
float4 g_FoliageLab   : register(c210);
#endif

static const float3 s_Weights = float3(.299f, .587f, .114f);

// A leaf filters light twice: its own colour, stronger. Works for green and for autumn alike.
float3 FoliageThrough(float3 albedo)
{
    return albedo * albedo / (dot(albedo, s_Weights) + .02f);
}

// Sun side (1) and far side (0) of a crown. Leaf cards turn to the camera and so mostly to the sun:
// their middle is .44, that of the baked pictures .07 (measured). Both are centred here.
float FoliageSide(float facing) { return smoothstep(-.25f, 1, facing); }
float FoliageSideModel(float facing) { return smoothstep(-.1f, 1.1f, facing); }
float FoliageSideFar(float facing) { return smoothstep(-.9f, 1, facing); }

// Leaves are no boards: grazed and averted ones already glow. .5 at a right angle to the sun.
float FoliageBack(float3 n, float3 light) { float back = saturate(.5f - .5f * dot(n, light)); return back * back * 1.6f; }

// lit: result of the game. back: share of direct sun on the far side of the leaf. toward: 1 when
// the camera looks into the sun.
float3 FoliageCrown(float3 lit, float3 albedo, float3 sun, float shadow, float side, float back, float toward, float form, float through)
{
    float3 tint = lerp(lerp(1, float3(.90f, .99f, 1.14f), g_FoliageCrown.w), lerp(1, float3(1.07f, 1.0f, .86f), g_FoliageTone.x), side);
    float3 c = lit * lerp(1 - .4f * form, 1 + .45f * form * saturate(1.15f - max(lit.r, lit.g)), side) * tint;
    // The shadow map shades a crown with its own leaves as if they were boards.
    c += albedo * sun * (g_FoliageCrown.z * .3f * side * (1 - shadow));
    c += FoliageThrough(albedo) * sun * (through * back * lerp(.35f, 1, shadow) * (.3f + .9f * toward));
    return c;
}

half4 FoliageLeaf(PSLeafIn i) : COLOR
{
    half4 c = PSLeafMain(i);
    float3 albedo = GetSeasonColor(tex2D(g_LeafDiffuseMap, i.m_BaseTexCoords.xy).rgb, i.m_LeafColorModifier);
    float3 n = normalize(tex2D(g_LeafNormalMap, i.m_BaseTexCoords.xy).xyz * 2 - 1);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    float facing = i.m_TSLight.z;
    c.rgb = FoliageCrown(c.rgb, albedo, g_fDiffuseScale * g_PSSunDiffuseColor.rgb, shadow, FoliageSide(facing), FoliageBack(n, i.m_TSLight), i.m_Parameters.y, g_FoliageCrown.x, g_FoliageCrown.y);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = facing * .5f + .5f;
    if (g_FoliageLab.x == 2) c.rgb = shadow;
    if (g_FoliageLab.x == 3) c.rgb = float3(1, 0, 0);
    if (g_FoliageLab.x == 4) c.rgb = saturate(dot(n, i.m_TSLight));
#endif
    return c;
}

float4 FoliageLeafModel(PSBBLeafIn i) : COLOR
{
    float4 c = PSBBLeafMain(i);
    float3 albedo = GetSeasonColor(tex2D(g_LeafDiffuseMap, i.m_BaseTexCoords).rgb, i.m_LeafColorModifier);
    float3 n = normalize(tex2D(g_LeafNormalMap, i.m_BaseTexCoords).xyz * 2 - 1);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    float facing = i.m_TSLight.z;
    c.rgb = FoliageCrown(c.rgb, albedo, g_PSSunDiffuseColor.rgb, shadow, FoliageSideModel(facing), FoliageBack(n, i.m_TSLight), i.m_Weight, g_FoliageCrown.x, g_FoliageCrown.y);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = facing * .5f + .5f;
    if (g_FoliageLab.x == 2) c.rgb = shadow;
    if (g_FoliageLab.x == 3) c.rgb = float3(0, 1, 0);
    if (g_FoliageLab.x == 4) c.rgb = saturate(dot(n, i.m_TSLight));
#endif
    return c;
}

// The game baked the light of four sun directions for every picture of a tree; g_Misc mixes
// them. The mix of the opposite directions is the light that comes from behind.
float4 FoliageBillboard(PSBillboardIn i) : COLOR
{
    float4 c = PSBillboardCombinedMain(i);
    float3 albedo = GetSeasonColor(tex2D(g_BillboardDiffuseMap, i.m_DiffuseTexCoord.xy).rgb, i.m_ColorModifier);
    float4 light = tex2D(g_PrecomputedLightMap, i.m_DiffuseTexCoord.xy);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    float front = dot(light, g_Misc), back = dot(light, g_Misc.zwxy);
    float facing = (front - back) / (front + back + .1f);
    c.rgb = FoliageCrown(c.rgb, albedo, g_PSSunDiffuseColor.rgb, shadow, FoliageSideFar(facing), back, 0, g_FoliageTone.z, g_FoliageTone.w);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = facing * .5f + .5f;
    if (g_FoliageLab.x == 2) c.rgb = shadow;
    if (g_FoliageLab.x == 3) c.rgb = float3(0, 0, 1);
    if (g_FoliageLab.x == 4) c.rgb = front;
    if (g_FoliageLab.x == 5) c.rgb = back;
#endif
    return c;
}

// Bark: ground light, deeper relief from the shipped normal map, the same warm and cool sides.
float3 FoliageBark(float3 lit, float3 albedo, float3 sun, float shadow, float3 n, float3 light)
{
    float3 deep = normalize(float3(n.xy * (1 + 1.5f * g_FoliageTone.y), n.z));
    lit += albedo * sun * shadow * (saturate(dot(deep, light)) - saturate(dot(n, light)));
    float side = smoothstep(-.6f, .9f, light.z), relief = 1 + g_FoliageTone.y * .8f * (dot(deep, light) - dot(n, light));
    // Light from the ground: trunks stand in the shade of their own crown.
    lit += albedo * sun * float3(.16f, .13f, .09f) * g_FoliageTone.y;
    return max(0, lit * relief) * lerp(lerp(1, float3(.90f, .99f, 1.14f), g_FoliageCrown.w), lerp(1, float3(1.07f, 1.0f, .86f), g_FoliageTone.x), side);
}

float4 FoliageBranch(PSBranchIn i) : COLOR
{
    float4 c = PSBranchMain(i), detail = tex2D(g_BranchDetailMap, i.m_DetailTexCoord);
    float3 albedo = lerp(tex2D(g_BranchDiffuseMap, i.m_DiffuseTexCoord).rgb, detail.rgb, detail.a);
    float3 n = normalize(tex2D(g_BranchNormalMap, i.m_NormalTexCoord).xyz * 2 - 1);
    c.rgb = FoliageBark(c.rgb, albedo, g_fDiffuseScale * g_PSSunDiffuseColor.rgb, GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x, n, i.m_TSLight);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 3) c.rgb = float3(1, 1, 0);
#endif
    return c;
}

float4 FoliageBranchModel(PSBBBranchIn i) : COLOR
{
    float4 c = PSBBBranchMain(i);
    float3 albedo = tex2D(g_BranchDiffuseMap, i.m_BaseTexCoords).rgb, n = normalize(tex2D(g_LeafNormalMap, i.m_BaseTexCoords).xyz * 2 - 1);
    c.rgb = FoliageBark(c.rgb, albedo, g_PSSunDiffuseColor.rgb, GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x, n, i.m_TSLight);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 3) c.rgb = float3(1, 1, 0);
#endif
    return c;
}

float4 FoliageFrond(PSFrondIn i) : COLOR
{
    float4 c = PSFrondMain(i);
    float3 albedo = tex2D(g_FrondDiffuseMap, i.m_DiffuseTexCoord).rgb, n = normalize(tex2D(g_FrondNormalMap, i.m_DiffuseTexCoord).xyz * 2 - 1);
    c.rgb = FoliageCrown(c.rgb, albedo, g_fDiffuseScale * g_PSSunDiffuseColor.rgb, GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x, FoliageSide(i.m_TSLight.z), FoliageBack(n, i.m_TSLight), 0, g_FoliageCrown.x, g_FoliageCrown.y);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 3) c.rgb = float3(1, 0, 1);
#endif
    return c;
}

half4 FoliageFrondModel(PSBBFrondIn i) : COLOR
{
    half4 c = PSBBFrondMain(i);
    float3 albedo = tex2D(g_LeafDiffuseMap, i.m_BaseTexCoords).rgb, n = normalize(tex2D(g_LeafNormalMap, i.m_BaseTexCoords).xyz * 2 - 1);
    c.rgb = FoliageCrown(c.rgb, albedo, g_PSSunDiffuseColor.rgb, GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x, FoliageSide(i.m_TSLight.z), FoliageBack(n, i.m_TSLight), 0, g_FoliageCrown.x, g_FoliageCrown.y);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 3) c.rgb = float3(0, 1, 1);
#endif
    return c;
}

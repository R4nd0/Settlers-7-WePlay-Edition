// Remaster foliage (docs/REMASTER-FOLIAGE.md). Own code only.
//
// tools/remaster/foliage.py compiles this on the player's PC behind the player's own
// shader source. Every program below first runs the program of the game and then adds
// light to its result. All strengths 0: the same result as the original program.
float4 g_FoliageCrown : register(c208);  // form, light through leaves, soft self shadow, cool shade
float4 g_FoliageTone  : register(c209);  // warm sun side, bark, form of billboards, light through billboards
#ifdef FOLIAGE_LAB
float4 g_FoliageLab   : register(c215);
#endif

static const float3 s_Weights = float3(.299f, .587f, .114f);

// A leaf filters light twice: its own colour, stronger. Works for green and for autumn alike.
float3 FoliageThrough(float3 albedo)
{
    return albedo * albedo / (dot(albedo, s_Weights) + .02f);
}

#ifndef FOLIAGE_PLANTS
// Sun side (1) and far side (0) of a crown. Leaf cards turn to the camera and so mostly to the sun:
// their middle is .44, that of the baked pictures .07 (measured). Both are centred here.
float FoliageSide(float facing) { return smoothstep(-.25f, 1, facing); }
float FoliageSideModel(float facing) { return smoothstep(-.1f, 1.1f, facing); }
float FoliageSideFar(float facing) { return smoothstep(-.9f, 1, facing); }

// Leaves are no boards: grazed and averted ones already glow. .5 at a right angle to the sun.
float FoliageBack(float3 n, float3 light) { float back = saturate(.5f - .5f * dot(n, light)); return back * back * 1.6f; }

// Needles are thick and dark: hardly any light comes through them. Light leaves are bright by themselves and need less.
float FoliageThin(float3 albedo)
{
    float y = dot(albedo, s_Weights);
    return lerp(.4f, .6f, smoothstep(.08f, .16f, y)) * lerp(1, .5f, smoothstep(.16f, .34f, y));
}

// Pure yellow and light green run to neon before they run to white. Pale colours (snow, haze) stay.
float3 FoliageCalm(float3 c)
{
    float top = max(c.r, c.g), pure = smoothstep(.35f, .7f, 1 - min(c.b, top) / (top + .001f)), over = max(0, top - .34f);
    c.r *= 1 - .10f * pure * smoothstep(0, .08f, (c.g - c.r) / (top + .001f)); // yellow green towards green; autumn red stays
    return c * lerp(1, (top - over + over / (1 + 1.8f * over)) / (top + .001f), pure);
}

// lit: result of the game. back: share of direct sun on the far side of the leaf. toward: 1 when
// the camera looks into the sun.
float3 FoliageCrown(float3 lit, float3 albedo, float3 sun, float shadow, float side, float back, float toward, float form, float through)
{
    // The moon draws the same sides, but weakly and without warmth: factors that suit the day make
    // dark crowns stand out of a night. 1 from a covered sky upward.
    float day = smoothstep(.15f, .8f, dot(g_PSSunDiffuseColor.rgb, s_Weights)), weak = lerp(.35f, 1, day);
    form *= weak; through *= weak * FoliageThin(albedo);
    float3 tint = lerp(lerp(1, float3(.90f, .99f, 1.14f), g_FoliageCrown.w * weak), lerp(1, float3(1.07f, 1.0f, .86f), g_FoliageTone.x * day), side);
    float3 c = lit * lerp(1 - .4f * form, 1 + .45f * form * saturate(1.15f - max(lit.r, lit.g)), side) * tint;
    // The shadow map shades a crown with its own leaves as if they were boards.
    c += albedo * sun * (g_FoliageCrown.z * weak * .3f * side * (1 - shadow));
    c += FoliageThrough(albedo) * sun * (through * back * lerp(.35f, 1, shadow) * (.3f + .9f * toward));
    return FoliageCalm(c);
}

// The light above filled the gaps between the twigs and laid one even green over a near crown. This gives the drawing of the leaf
// picture back, against its own mean over about eight texels, and keeps the gaps dark. Neutral on average, so that cards and
// baked pictures of the same tree still fit.
float3 FoliageDrawing(float3 c, sampler2D from, float2 uv, float shadow)
{
    float4 here = tex2Dbias(from, float4(uv, 0, -.7f)), wide = tex2Dbias(from, float4(uv, 0, 3));
    float ratio = clamp((dot(here.rgb, s_Weights) + .03f) / (dot(wide.rgb, s_Weights) + .03f), .55f, lerp(1.7f, 1.2f, smoothstep(.10f, .28f, dot(wide.rgb, s_Weights))));
    return c * lerp(1, lerp(1, ratio, 1.05f) * lerp(.74f, 1.08f, shadow), saturate(g_FoliageCrown.x));
}

half4 FoliageLeaf(PSLeafIn i) : COLOR
{
    half4 c = PSLeafMain(i);
#ifdef FOLIAGE_LAB
    float3 game = c.rgb;
#endif
    float3 albedo = GetSeasonColor(tex2D(g_LeafDiffuseMap, i.m_BaseTexCoords.xy).rgb, i.m_LeafColorModifier);
    float3 n = normalize(tex2D(g_LeafNormalMap, i.m_BaseTexCoords.xy).xyz * 2 - 1);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    float facing = i.m_TSLight.z;
    c.rgb = FoliageCrown(c.rgb, albedo, g_fDiffuseScale * g_PSSunDiffuseColor.rgb, shadow, FoliageSide(facing), FoliageBack(n, i.m_TSLight), i.m_Parameters.y, g_FoliageCrown.x, g_FoliageCrown.y);
    c.rgb = FoliageDrawing(c.rgb, g_LeafDiffuseMap, i.m_BaseTexCoords.xy, shadow);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = facing * .5f + .5f;
    if (g_FoliageLab.x == 2) c.rgb = shadow;
    if (g_FoliageLab.x == 3) c.rgb = float3(1, 0, 0);
    if (g_FoliageLab.x == 4) c.rgb = saturate(dot(n, i.m_TSLight));
    if (g_FoliageLab.x == 6) c.rgb = albedo;
    if (g_FoliageLab.x == 7) c.rgb = game;
#endif
    return c;
}

float4 FoliageLeafModel(PSBBLeafIn i) : COLOR
{
    float4 c = PSBBLeafMain(i);
#ifdef FOLIAGE_LAB
    float3 game = c.rgb;
#endif
    float3 albedo = GetSeasonColor(tex2D(g_LeafDiffuseMap, i.m_BaseTexCoords).rgb, i.m_LeafColorModifier);
    float3 n = normalize(tex2D(g_LeafNormalMap, i.m_BaseTexCoords).xyz * 2 - 1);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    float facing = i.m_TSLight.z;
    c.rgb = FoliageCrown(c.rgb, albedo, g_PSSunDiffuseColor.rgb, shadow, FoliageSideModel(facing), FoliageBack(n, i.m_TSLight), i.m_Weight, g_FoliageCrown.x, g_FoliageCrown.y);
    c.rgb = FoliageDrawing(c.rgb, g_LeafDiffuseMap, i.m_BaseTexCoords, shadow);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = facing * .5f + .5f;
    if (g_FoliageLab.x == 2) c.rgb = shadow;
    if (g_FoliageLab.x == 3) c.rgb = float3(0, 1, 0);
    if (g_FoliageLab.x == 4) c.rgb = saturate(dot(n, i.m_TSLight));
    if (g_FoliageLab.x == 6) c.rgb = albedo;
    if (g_FoliageLab.x == 7) c.rgb = game;
#endif
    return c;
}

// The game baked the light of four sun directions for every picture of a tree; g_Misc mixes
// them. The mix of the opposite directions is the light that comes from behind.
float4 FoliageBillboard(PSBillboardIn i) : COLOR
{
    float4 c = PSBillboardCombinedMain(i);
#ifdef FOLIAGE_LAB
    float3 game = c.rgb;
#endif
    float3 albedo = GetSeasonColor(tex2D(g_BillboardDiffuseMap, i.m_DiffuseTexCoord.xy).rgb, i.m_ColorModifier);
    float4 light = tex2D(g_PrecomputedLightMap, i.m_DiffuseTexCoord.xy);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    float front = dot(light, g_Misc), back = dot(light, g_Misc.zwxy);
    float facing = (front - back) / (front + back + .1f);
    // The same trees as models gain more from the sun and less from the sky, and their warm and cool sides differ
    // a little less (fitted to pairs of model and card in an autumn and a green map, docs/REMASTER-FOLIAGE.md).
    float own = saturate(g_FoliageTone.z);
    c.rgb += albedo * g_PSSunDiffuseColor.rgb * (.45f * own * front * shadow);
    c.rgb = FoliageCrown(c.rgb, albedo, g_PSSunDiffuseColor.rgb, shadow, FoliageSideFar(facing), back, 0, g_FoliageTone.z * .9f, g_FoliageTone.w * .83f);
    c.rgb *= 1 - .08f * own;
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = facing * .5f + .5f;
    if (g_FoliageLab.x == 2) c.rgb = shadow;
    if (g_FoliageLab.x == 3) c.rgb = float3(0, 0, 1);
    if (g_FoliageLab.x == 4) c.rgb = front;
    if (g_FoliageLab.x == 5) c.rgb = back;
    if (g_FoliageLab.x == 6) c.rgb = albedo;
    if (g_FoliageLab.x == 7) c.rgb = game;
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
#else
// Small plants: the programs of Clutter.inc. The game lights them per vertex or like flat ground, and
// tells the pixel nothing about the plant. foliage.py appends one output to the game's vertex programs
// (TEXCOORD7): place of the plant and height above its root. Positions, wind and depth stay the game's.
float4 g_PlantLook  : register(c210);    // light through blades, dark root, variation, soft edge
float4 g_PlantMap   : register(c211);    // ground colour map per centimetre xy, tiles per centimetre z, map known w
float4 g_PlantSun   : register(c212);    // direction to the sun, w share of the sky on the ground
float4 g_PlantLight : register(c213);    // colour of the sun, w share of the sun on the ground
float4 g_PlantEye   : register(c214);    // place of the camera, w 1: with the density of the tuft
sampler2D g_PlantGround : register(s15); // the game's colour map of the landscape

// place: x, y / 262136, scale / 128 * height of the model
struct PlantAt { float2 origin; float height; float root; float3 seed; float toward; };

PlantAt PlantPlace(float4 place)
{
    PlantAt p;
    p.origin = place.xy * 262136;
    p.height = max(0, place.z * 127.996f);
    float near = saturate(1 - p.height / 45);
    p.root = near * near;
    float2 cell = floor(p.origin / 16);
    p.seed = frac(sin(float3(dot(cell, float2(12.9898f, 78.233f)), dot(cell, float2(39.3468f, 11.135f)), dot(cell, float2(73.156f, 52.235f)))) * 437.5453f);
    // Seen from above the angle between view and sun hardly changes; the compass direction does.
    float2 view = normalize(p.origin - g_PlantEye.xy + .01f), sun = normalize(g_PlantSun.xy + .0001f);
    p.toward = smoothstep(-.35f, 1, dot(view, sun));
    return p;
}

// Share of the picture covered around this point, about an eighth of a tuft wide: 1 deep inside, 0 at a single tip.
float PlantDensity(sampler2D from, float size, float2 uv)
{
    float2 dx = ddx(uv) * size, dy = ddy(uv) * size;
    float level = clamp(.5f * log2(max(dot(dx, dx), dot(dy, dy)) + 1e-6f) + 2, 2.5f, 5.5f);
    return saturate(tex2Dlod(from, float4(uv, 0, level)).a * 1.25f);
}

// lit: result of the game. ground: lit ground below the plant. sun: with shadow.
float3 PlantShade(float3 lit, float3 albedo, float alpha, float density, float3 ground, float known, float3 sun, PlantAt p)
{
    float tip = 1 - p.root;
    float3 c = lit;
    // Petals and ears are bright and as thin as an edge: they keep their colour, or flowers would vanish.
    float own = 1 - smoothstep(.32f, .6f, max(albedo.r, max(albedo.g, albedo.b)));
    // Tufts differ a little; their roots do not, they have to meet the same ground.
    float light = 1 + (p.seed.x - .5f) * .28f, hue = (p.seed.y - .5f) * .22f;
    c *= lerp(1, light * float3(1 + hue, 1 + .15f * hue, 1 - hue), g_PlantLook.z * tip);
    // Little light reaches the foot and the dense middle of a tuft; the tips stand free.
    c *= 1 - g_PlantLook.y * (.26f * p.root + .36f * tip * (density - .45f) * (.4f + .6f * own) * saturate(1.3f - p.height / 90));
    // The foot takes the colour of the ground.
    c = lerp(c, ground * (1 - .18f * g_PlantLook.y), known * g_PlantLook.y * .7f * p.root * own);
    // Sun through the blades, in their own colour, strongest at thin tips and against the sun.
    float thin = lerp(1, .25f, density) * saturate(.15f + p.height / 55);
    // Less where the picture is bright already, by its brightest colour: by each one, ripe corn turned pale.
    c += FoliageThrough(albedo) * sun * (g_PlantLook.x * thin * (.12f + .78f * p.toward)) * saturate(1.15f - max(c.r, max(c.g, c.b)));
    // Outermost points of the cut-out: half plant, half what lies behind.
    float edge = 1 - smoothstep(.12f, .55f, alpha);
    c = lerp(c, ground, known * g_PlantLook.w * .6f * edge * own);
    return saturate(c);
}

float3 PlantGroundLit(float2 origin, float ao, float shadow)
{
    float3 colour = tex2D(g_PlantGround, origin * g_PlantMap.xy).rgb;
    return colour * (g_PSSkyColor.rgb * ao * g_PlantSun.w + g_PlantLight.rgb * (g_PlantLight.w * saturate(g_PlantSun.z) * shadow));
}

#ifndef FOLIAGE_FIELD
float PlantThick(float2 uv) { return g_PlantEye.w > 0 ? PlantDensity(g_DiffuseMap, 2048, uv) : .55f; }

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
// Grass, low bushes and ferns in the colour of the ground. With the ground materials on, PLANT_GRASS is their program.
float4 FoliagePlantGrass(PSGrassIn i, float4 place : TEXCOORD7) : COLOR
{
    float4 c = PLANT_GRASS(i);
    PlantAt p = PlantPlace(place);
    float3 ground = tex2D(g_TerrainMap, i.m_TerrainTexCoord.xy).rgb;
    float3 albedo = saturate(ground + GetSeasonColor(tex2D(g_DiffuseMap, i.m_TexCoord.xy).rgb, i.m_ColorModifier) - .5f);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    // The light of the game, whatever its ground looks like: result by colour.
    float3 light = c.rgb / max(albedo, .04f);
    // The game takes the grass away between 70 and 120 m, thin parts first: the dark middle of the tufts stayed to the last
    // and a dark ring ran with the camera. The own shades end before, and what is left turns into the ground below it.
    float away = i.m_ScreenProjectionCoord.w, plain = saturate((away - 3000) / 4500) * g_SeasonBare.w, gone = saturate((away - 6000) / 4000) * g_SeasonBare.w;
    float3 lit = c.rgb;
    c.rgb = PlantShade(c.rgb, albedo, c.a, PlantThick(i.m_TexCoord.xy), ground * light, 1, g_PSSunDiffuseColor.rgb * shadow, p);
    // The own drawing of the blades hides the thin shadows of branches and poles: a little more depth in the shade, near only.
    c.rgb *= lerp(.78f, 1, max(shadow, plain));
    c.rgb = lerp(lerp(c.rgb, lit, plain), saturate(ground + SeasonTint(ground)) * light, gone);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = p.height / 100;
    if (g_FoliageLab.x == 2) c.rgb = float3(0, 0, 1);
    if (g_FoliageLab.x == 3) c.rgb = p.seed;
    if (g_FoliageLab.x == 4) c.rgb = p.toward;
    if (g_FoliageLab.x == 5) c.rgb = PlantThick(i.m_TexCoord.xy);
    if (g_FoliageLab.x == 6) c.rgb = shadow;
#endif
    return c;
}

// Flowers, reeds, ferns and bushes with their own colours.
float4 FoliagePlantFlower(PSDiffuseGrassIn i, float4 place : TEXCOORD7) : COLOR
{
    float4 c = PSDiffuseGrassMain(i);
    PlantAt p = PlantPlace(place);
    float3 albedo = GetSeasonColor(tex2D(g_DiffuseMap, i.m_TexCoord.xy).rgb, i.m_ColorModifier);
    float shadow = GetShadowFactor(i.m_ShadowTexCoord, g_ShadowMap).x;
    c.rgb = PlantShade(c.rgb, albedo, c.a, PlantThick(i.m_TexCoord.xy), PlantGroundLit(p.origin, GetVegetation(i.m_ScreenProjectionCoord), shadow), g_PlantMap.w, g_PlantLight.rgb * shadow, p);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = p.height / 100;
    if (g_FoliageLab.x == 2) c.rgb = float3(1, 0, 0);
    if (g_FoliageLab.x == 3) c.rgb = p.seed;
    if (g_FoliageLab.x == 4) c.rgb = p.toward;
    if (g_FoliageLab.x == 5) c.rgb = PlantThick(i.m_TexCoord.xy);
    if (g_FoliageLab.x == 6) c.rgb = shadow;
#endif
    return c;
}

// Large bushes, dune grass, cattails. The game never asks here whether the sun is blocked, so the light
// it computed serves as the measure; the shadow mask need not be bound.
float4 FoliagePlantBush(PSVegetationIn i, float4 place : TEXCOORD7) : COLOR
{
    float4 c = PSVegetationMain(i);
    PlantAt p = PlantPlace(place);
    float3 albedo = tex2D(g_DiffuseMap, i.m_TexCoord.xy).rgb;
    c.rgb = PlantShade(c.rgb, albedo, c.a, PlantThick(i.m_TexCoord.xy), PlantGroundLit(p.origin, GetVegetation(i.m_ScreenProjectionCoord), .7f), g_PlantMap.w, g_PlantLight.rgb * .7f, p);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = p.height / 100;
    if (g_FoliageLab.x == 2) c.rgb = float3(0, 1, 0);
    if (g_FoliageLab.x == 3) c.rgb = p.seed;
    if (g_FoliageLab.x == 4) c.rgb = p.toward;
    if (g_FoliageLab.x == 5) c.rgb = PlantThick(i.m_TexCoord.xy);
    if (g_FoliageLab.x == 6) c.rgb = 1;
#endif
    return c;
}
#else
// Corn. The picture has two rows, short stalks above long ones, each with its roots at the lower edge: no
// height from the vertex program needed. The game's clip and growth stay as they are.
float4 FoliagePlantField(PSFieldIn i) : COLOR
{
    float4 c = PSFieldMain(i);
    float2 uv = i.m_TexCoord;
    float row = frac(uv.y * 2), tall = frac(uv.y) > .5f ? 1 : .4f;
    PlantAt p;
    p.origin = i.m_WSPosition.xy;
    p.height = (1 - row) * tall * 150;
    float near = saturate(1 - p.height / 70);
    p.root = near * near;
    // Stalks have no place of their own here: soft patches of a few metres and, by the picture, single stalks.
    float2 at = p.origin / 100;
    float wide = sin(at.x * .9f + sin(at.y * .7f) * 1.7f) * sin(at.y * 1.1f + sin(at.x * .5f) * 1.3f);
    float stalk = frac(sin(floor(uv.x * 24) * 12.9898f) * 437.5453f);
    p.seed = float3(.5f + .3f * wide + .25f * (stalk - .5f), .5f + .35f * abs(wide), stalk);  // only warmer: colder patches look like mould on ripe corn
    float2 view = normalize(p.origin - g_PlantEye.xy + .01f), sun = normalize(g_PlantSun.xy + .0001f);
    p.toward = smoothstep(-.35f, 1, dot(view, sun));
    float3 albedo = lerp(tex2D(g_BaseMap, uv).rgb, tex2D(g_GrainGreenMap, uv).rgb, i.m_Progress.y);
    float shadow = GetShadowFactor(i.m_ShadowCoord, g_ShadowMap).x;
    float density = g_PlantEye.w > 0 ? PlantDensity(g_BaseMap, 1024, uv) : .55f;
    c.rgb = PlantShade(c.rgb, albedo, c.a, density, PlantGroundLit(p.origin, GetSSAO(i.m_ScreenCoord).x, shadow), g_PlantMap.w, g_PlantLight.rgb * shadow, p);
#ifdef FOLIAGE_LAB
    if (g_FoliageLab.x == 1) c.rgb = p.height / 150;
    if (g_FoliageLab.x == 2) c.rgb = float3(1, 1, 0);
    if (g_FoliageLab.x == 3) c.rgb = p.seed;
    if (g_FoliageLab.x == 4) c.rgb = p.toward;
    if (g_FoliageLab.x == 5) c.rgb = density;
    if (g_FoliageLab.x == 6) c.rgb = shadow;
#endif
    return c;
}
#endif
#endif

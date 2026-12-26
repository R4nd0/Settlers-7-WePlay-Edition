// Remaster units (docs/REMASTER-UNITS.md). Own code only.
//
// tools/remaster/units.py compiles this on the player's PC behind the player's own
// shader source. Every program below first runs the program of the game and then adds
// light to its result. All strengths 0: the same result as the original program.
float4 g_UnitsForm : register(c204);  // soft light, contact, rim, sheen of cloth and fur
float4 g_UnitsTone : register(c205);  // warm and cool side, relief, metal, leather
float4 g_UnitsSize : register(c206);  // map units per pixel: full effect up to x, reduced from y; z the costly part on; w the surfaces of remaster_material.hlsl are bound
float4 g_UnitsSurface : register(c207);  // relief, highlight, sky reflection, highlight filter

#ifndef UNITS_FOLD
#define UNITS_FOLD 4.5f     // map units between a dark and a bright spot of the colour map
#define UNITS_SPLIT .42f   // light and shade of the body
#define UNITS_SUN .9f      // edge lit by a sun behind it
#define UNITS_BOUNCE .34f  // sunlight the ground sends back to what looks away from the sky
#define UNITS_CRISP .7f    // finer drawing of the colour map near the camera
#define UNITS_WEAVE .10f   // threads of cloth at the closest zoom only
#define UNITS_FUR .5f      // small round bodies among the things without a normal map: animals
#endif
static const float3 s_UnitsWeights = float3(.299f, .587f, .114f);

struct Unit
{
    float3 albedo;   // with the player's colour
    float  player;   // share of the player's colour
    float  gloss;    // the game's own mask: metal
    float3 mark;     // selection and highlight
    float3 normal, view;
    float2 uv;
    float  shadow, open;
};

// The painted folds of the colour map as relief, over the step of one pixel: finer than that never appears.
float3 UnitsRelief(Unit u, float3 n, float2 dx, float2 dy, float3 across, float3 down, float height)
{
    float here = dot(tex2Dgrad(g_BaseMap, u.uv, dx, dy).rgb, s_UnitsWeights);
    float right = dot(tex2Dgrad(g_BaseMap, u.uv + dx, dx, dy).rgb, s_UnitsWeights) - here;
    float below = dot(tex2Dgrad(g_BaseMap, u.uv + dy, dx, dy).rgb, s_UnitsWeights) - here;
    float3 r1 = cross(down, n), r2 = cross(n, across);
    float area = dot(across, r1);
    float3 slope = (right * r1 + below * r2) * (area < 0 ? -1 : 1) / max(abs(area), 1e-3f);
    slope *= UNITS_FOLD * height;
    return normalize(n - slope / max(1, length(slope) * 1.4f));    // never steeper than 35 degrees
}

float3 UnitsLight(float3 lit, Unit u)
{
    float3 n = normalize(u.normal), v = normalize(u.view), light = g_PSSunDirection.xyz, sun = g_PSSunDiffuseColor.rgb;
    float2 dx = ddx(u.uv), dy = ddy(u.uv);
    float3 across = -ddx(u.view), down = -ddy(u.view), bend = ddx(n), turn = ddy(n);
    float size = max(length(across), length(down));
    float near = 1 - smoothstep(g_UnitsSize.x, g_UnitsSize.y, size);
    float facing = dot(n, light);
    float3 m = n, extra = 0;
    [branch] if (g_UnitsSize.z > 0) m = UnitsRelief(u, n, dx, dy, across, down, g_UnitsTone.y * (1 - .75f * u.player));   // below a player's colour the map is no cloth

    float luma = dot(u.albedo, s_UnitsWeights);
    float warm = saturate((u.albedo.r - u.albedo.b) * 3) * step(u.albedo.b, u.albedo.g) * (1 - u.player);
    float skin = warm * smoothstep(.3f, .5f, luma), leather = warm * (1 - smoothstep(.15f, .4f, luma));
    float metal = saturate(u.gloss * 1.5f) * (1 - u.player), cloth = (1 - metal) * (1 - leather);

    // Soft change from light to shade: the middle keeps its light, the edge of the shade gets some.
    float wrap = lerp(.25f, .4f, skin);
    float soft = pow(saturate((dot(m, light) + wrap) / (1 + wrap)), 1 + wrap);
    float3 through = lerp(1, float3(1.15f, .85f, .7f), skin * (1 - soft));     // light inside the skin
    extra += u.albedo * sun * through * (u.shadow * g_UnitsForm.x * (soft - saturate(facing)));
    extra += u.albedo * (GetAmbientLight(m) - GetAmbientLight(n)) * u.open;

    // Away from the sky: less light, and that comes warm from the ground.
    float under = smoothstep(.35f, -.9f, n.z);
    float3 gain = lerp(1, lerp(float3(.74f, .68f, .62f), .68f, u.player), under * g_UnitsForm.y);
    gain *= lerp(1, u.open, .5f * g_UnitsForm.y);
    // The body itself: a bright side toward the sun and a deep one. Bright cloth gains less.
    float side = smoothstep(-.55f, .85f, dot(m, light)), top = max(lit.r, max(lit.g, lit.b));
    // Faces stay readable, and what lies in shadow already is not darkened a second time.
    float deep = (1 - .65f * skin) * lerp(.45f, 1, saturate(top * 1.8f));
    gain *= lerp(1, lerp(1 - .7f * UNITS_SPLIT * deep, 1 + 1.1f * UNITS_SPLIT * saturate(1.1f - top) * lerp(.5f, 1, u.shadow), side), g_UnitsForm.x);
    // Its warm and its cool side like ground and trees; a player's colour keeps its hue.
    gain *= lerp(1, lerp(float3(.88f, .98f, 1.15f), float3(1.07f, 1.0f, .86f), side), g_UnitsTone.x * (1 - .85f * u.player));

    gain = max(gain, lerp(lerp(.66f, .8f, smoothstep(.35f, .7f, luma) * (1 - u.player)), .9f, skin));    // white cloth stays white in the shade

    // The ground around a unit lies in the sun and lights it from below, in its own warm colour.
    float3 bounce = sun * float3(.30f, .23f, .15f) * (saturate(.55f - .6f * m.z) * (1 - soft) * lerp(.45f, 1, u.shadow) * u.open);
    extra += u.albedo * bounce * (UNITS_BOUNCE * 3 * g_UnitsForm.x * (1 - u.player));    // on a player's colour it would change the hue and flatten the form

    float edge = 1 - saturate(dot(m, v)), edge2 = edge * edge;
    float3 sky = GetAmbientLight(float3(0, 0, 1));
    float above = saturate(m.z * .6f + .4f);
    // Fibres catch light where the eye grazes them. Coloured like the cloth: no plastic.
    float3 fibre = u.albedo * (sky * above + sun * u.shadow * saturate(facing * .5f + .5f));
    extra += fibre * (edge2 * .42f * cloth * g_UnitsForm.w * lerp(.35f, 1, near));
    // A sun behind the unit draws a thin warm line on hair, shoulders and sleeves.
    float behind = saturate(.45f - .75f * dot(v, light)) * smoothstep(-.45f, .5f, dot(m, light));
    extra += (u.albedo * 1.2f + .12f) * sun * (edge * edge2 * behind * u.shadow * UNITS_SUN * g_UnitsForm.z * lerp(.4f, 1, near));
    extra += sky * (.3f + u.albedo) * (edge2 * edge2 * above * .4f * g_UnitsForm.z * near * u.open);

    [branch] if (g_UnitsSize.z > 0)
    {
        // Seams, eyes and buckles: against the mean of the colour map around them; gone at normal zoom.
        float3 around = tex2Dgrad(g_BaseMap, u.uv, dx * 5, dy * 5).rgb;
        float drawn = (dot(tex2Dgrad(g_BaseMap, u.uv, dx, dy).rgb, s_UnitsWeights) + .06f) / (dot(around, s_UnitsWeights) + .06f);
        gain *= lerp(1, clamp(drawn, .7f, 1.3f), UNITS_CRISP * near * g_UnitsTone.y * (1 - .8f * u.player));
        // Threads over and under each other. Gone before one of them is smaller than two pixels.
        float2 thread = u.uv * 300, wide = abs(dx * 300) + abs(dy * 300), over = sin(thread * 6.2832f);
        gain *= 1 + over.x * over.y * (saturate(1.3f - 2.6f * max(wide.x, wide.y)) * UNITS_WEAVE * cloth * (1 - skin) * g_UnitsForm.w);

        float3 h = normalize(v + light);
        float spread = min(.5f, dot(bend, bend) + dot(turn, turn));     // small round things may not sparkle
        float width = lerp(.045f, .02f, saturate(u.gloss)) + spread;
        float half1 = saturate(dot(m, h)), power = 2 / width;
        float3 tint = lerp(luma, u.albedo, .6f) / max(luma, .15f);
        float shine = pow(half1, power) * min(1.6f, power * .035f) * saturate(dot(m, light) * 4) * u.shadow;
        // Metal shows the sky above and the ground below, and a small sun.
        float3 ray = reflect(-v, m);
        float3 mirror = GetAmbientLight(ray) * (.22f + .6f * edge2 * edge2) * u.open;
        // A bright band where plate mirrors the horizon: the mark of polished metal.
        mirror += (sky + sun * .35f) * (exp(-24 * (ray.z - .12f) * (ray.z - .12f)) * .3f * lerp(.4f, 1, near) * u.open);
        // Dents and rivets are painted darker and shine less.
        extra += tint * (g_PSSunSpecularColor.rgb * shine + mirror) * (metal * g_UnitsTone.z * lerp(1, clamp(drawn, .5f, 1.4f), near));
        gain *= 1 - .22f * metal * g_UnitsTone.z * (1 - above);
        // Leather and hair: a broad dull light and a narrow one on worn, brighter places.
        float dull = pow(half1, 14) * .13f + pow(half1, 48) * .20f * saturate(drawn - .6f);
        extra += g_PSSunSpecularColor.rgb * (dull * leather * g_UnitsTone.w * u.shadow * saturate(facing * 3));
        // Skin: a soft sheen on forehead, nose and shoulders, and the sky along the cheek.
        extra += (g_PSSunSpecularColor.rgb * (pow(half1, 9) * .07f * u.shadow * saturate(facing * 3)) + sky * (edge2 * .10f * above * u.open)) * (skin * g_UnitsTone.w);
    }
    // Bright parts gain less, and a marked unit keeps exactly the light of the game.
    float3 result = lit * gain + extra * saturate(1.25f - top * .7f);
    float marked = saturate(8 * max(abs(u.mark.r), max(abs(u.mark.g), abs(u.mark.b))));
    return lerp(saturate(result), lit, marked);
}

float3 UnitsColour(float2 uv) { return tex2D(g_BaseMap, uv).rgb; }

float4 UnitsPlain(float4 c, float3 normal, float3 view, float2 uv, float4 screen, float4 shadow, float3 mark)
{
    Unit u = {UnitsColour(uv), 0, 0, mark, normal, view, uv, GetShadowFactor(shadow, g_ShadowMap).x, GetSSAO(screen)};
    c.rgb = UnitsLight(c.rgb, u);
    return c;
}
float4 UnitsPlayer(float4 c, float3 normal, float3 view, float2 uv, float4 screen, float4 shadow, float3 mark, float3 player)
{
    float mask = tex2D(g_MaskMap, uv).r;
    Unit u = {lerp(UnitsColour(uv), player, mask), mask, 0, mark, normal, view, uv, GetShadowFactor(shadow, g_ShadowMap).x, GetSSAO(screen)};
    c.rgb = UnitsLight(c.rgb, u);
    return c;
}
float4 UnitsGloss(float4 c, float3 normal, float3 view, float2 uv, float4 screen, float4 shadow, float3 mark)
{
    Unit u = {UnitsColour(uv), 0, tex2D(g_MaskMap, uv).g * g_Specular.x, mark, normal, view, uv, GetShadowFactor(shadow, g_ShadowMap).x, GetSSAO(screen)};
    c.rgb = UnitsLight(c.rgb, u);
    return c;
}
float4 UnitsGlossPlayer(float4 c, float3 normal, float3 view, float2 uv, float4 screen, float4 shadow, float3 mark, float3 player)
{
    float4 mask = tex2D(g_MaskMap, uv);
    Unit u = {lerp(UnitsColour(uv), player, mask.r), mask.r, mask.g * g_Specular.x, mark, normal, view, uv, GetShadowFactor(shadow, g_ShadowMap).x, GetSSAO(screen)};
    c.rgb = UnitsLight(c.rgb, u);
    return c;
}
#define UNITS_IN i.m_Normal, i.m_View, i.m_TexCoord.xy, i.m_ScreenCoord, i.m_ShadowCoord, i.m_ColorMark.rgb

// People, soldiers, clerics, traders, horses and pigs.
float4 UnitsSkin(PSSkinIn i) : COLOR { return UnitsPlain(PSSkinMain(i), UNITS_IN); }
float4 UnitsSkinPlayerColor(PSSkinIn i) : COLOR { return UnitsPlayer(PSSkinPlayerColorMain(i), UNITS_IN, i.m_Color.rgb); }
float4 UnitsSkinAlpha(PSSkinIn i) : COLOR { return UnitsPlain(PSSkinAlphaMain(i), UNITS_IN); }
float4 UnitsSkinAlphaPlayerColor(PSSkinIn i) : COLOR { return UnitsPlayer(PSSkinAlphaPlayerColorMain(i), UNITS_IN, i.m_Color.rgb); }
float4 UnitsSkinSpecular(PSSkinIn i) : COLOR { return UnitsGloss(PSSkinSpecularMain(i), UNITS_IN); }
float4 UnitsSkinSpecularPlayerColor(PSSkinIn i) : COLOR { return UnitsGlossPlayer(PSSkinSpecularPlayerColorMain(i), UNITS_IN, i.m_Color.rgb); }
float4 UnitsSkinSpecularAlpha(PSSkinIn i) : COLOR { return UnitsGloss(PSSkinSpecularAlphaMain(i), UNITS_IN); }
float4 UnitsSkinSpecularAlphaPlayerColor(PSSkinIn i) : COLOR { return UnitsGlossPlayer(PSSkinSpecularAlphaPlayerColorMain(i), UNITS_IN, i.m_Color.rgb); }

// What the game draws without a normal map: animals, goods, tools and the cannon, but also whole
// houses, walls and ruins. One neutral surface for all of them, lit like the houses of
// remaster_material.hlsl beside them: highlight and sky by the mask, no tint, no rim, no fibres.
float3 UnitsSurface(float3 lit, Unit u)
{
    float3 way_u = 0, way_v = 0;
    [branch] if (g_UnitsSize.w > 0)
    {
        // Own drawn surfaces, found by the picture as on the houses; there is no tangent, the picture itself tells the way.
        float2 sx = ddx(u.uv), sy = ddy(u.uv); float3 right = -ddx(u.view), below = -ddy(u.view), face = normalize(u.normal);
        RemasterSurfaces(u.uv, float4(sx, sy), 1 - u.player);
        [branch] if (s_ClassKeep > 0)
        {
            float3 r1 = cross(below, face), r2 = cross(face, right); float turned = dot(right, r1) < 0 ? -1 : 1;
            way_u = normalize((r1 * sx.x + r2 * sy.x) * turned + 1e-6f); way_v = normalize((r1 * sx.y + r2 * sy.y) * turned + 1e-6f);
            SurfaceAge(u.uv, way_u, way_v, face);
            // The game has cut light stone off at white: its real light again, for the shoulder of SurfaceLit.
            float3 whole = u.albedo * (GetAmbientLight(face) * u.open + g_PSSunDiffuseColor.rgb * (u.shadow * saturate(dot(face, g_PSSunDirection.xyz))));
            [flatten] if (s_Class < 2.5f) lit = lerp(lit, max(lit, whole), smoothstep(.9f, 1, lit));
            lit = SurfaceColour(lit); u.albedo = SurfaceColour(u.albedo);
        }
    }
    float3 n = normalize(u.normal), v = normalize(u.view), light = g_PSSunDirection.xyz;
    float2 dx = ddx(u.uv), dy = ddy(u.uv);
    float3 across = -ddx(u.view), down = -ddy(u.view), extra = 0, m = n, given = lit, bend = ddx(n), turn = ddy(n);
    [branch] if (g_UnitsSize.z > 0)
    {
        m = UnitsRelief(u, n, dx, dy, across, down, g_UnitsSurface.x);
        [branch] if (s_ClassKeep > 0) m = normalize(m + way_u * s_ClassSlope.x + way_v * s_ClassSlope.y);
        extra = u.albedo * (g_PSSunDiffuseColor.rgb * (u.shadow * (saturate(dot(m, light)) - saturate(dot(n, light)))) + (GetAmbientLight(m) - GetAmbientLight(n)) * u.open);
        // Animals share their programs with walls, but only they are small and round: their normal turns
        // quickly over the way on the surface. Walls are flat and towers wide; both keep 0 here.
        float way = dot(across, across) + dot(down, down), curve = sqrt((dot(bend, bend) + dot(turn, turn)) / max(way, 1e-3f));
        float round = smoothstep(.008f, .022f, curve) * (1 - smoothstep(3, 8, sqrt(way * .5f))) * g_UnitsSurface.y * (1 - .7f * u.player) * (1 - s_ClassKeep);
        float facing = dot(n, light), edge = 1 - saturate(dot(n, v));
        float soft = pow(saturate((facing + .45f) / 1.45f), 1.45f) - saturate(facing);      // light goes around fur
        float3 coat = g_PSSunDiffuseColor.rgb * (u.shadow * (soft * .8f + edge * edge * saturate(facing * .5f + .5f) * .9f)) + GetAmbientLight(float3(0, 0, 1)) * (edge * edge * saturate(n.z * .6f + .4f) * .6f * u.open);
        // White wool in the sun is far above white: it bends down instead of burning out, so its curls show.
        float around = dot(tex2Dgrad(g_BaseMap, u.uv, dx * 6, dy * 6).rgb, s_UnitsWeights), drawn = (dot(u.albedo, s_UnitsWeights) + .06f) / (around + .06f);
        float3 body = (lit + extra + u.albedo * coat * UNITS_FUR) * lerp(.76f, 1.04f, smoothstep(-.5f, .7f, dot(m, light)));
        body *= clamp(1 + (drawn - 1) * 1.6f, .6f, 1.25f) * (1 - .15f * smoothstep(.3f, -.9f, n.z));
        float top = max(body.r, max(body.g, body.b));
        body *= top > .6f ? (.6f + .34f * (1 - exp((.6f - top) * 1.6f))) / top : 1;
        extra = lerp(extra, body - lit, round);
    }
    [branch] if (s_ClassKeep > 0) extra += SurfaceLight(u.albedo, v, m, GetAmbientLight(m) * u.open, u.shadow);
    float marked = saturate(8 * max(abs(u.mark.r), max(abs(u.mark.g), abs(u.mark.b))));
    return lerp(SurfaceLit(lit + extra), given, marked);
}
// The same with a mask: amount and smoothness. A smoother point has a smaller and brighter highlight,
// sun side only; the original keeps a third of it in full shadow.
float3 UnitsSurfaceGloss(float3 lit, Unit u)
{
    float3 n = normalize(u.normal), v = normalize(u.view), light = g_PSSunDirection.xyz;
    float3 bend = ddx(n), turn = ddy(n), h = normalize(v + light);
    float gloss = saturate(u.gloss), width = 2 / (lerp(8, 70, sqrt(gloss)) + 2);
    width = min(1, width + min(.35f, (dot(bend, bend) + dot(turn, turn)) * g_UnitsSurface.w));
    float power = 2 / width - 2, fresnel = pow(1 - saturate(dot(v, h)), 5), edge = pow(1 - saturate(dot(v, n)), 5);
    float3 now = gloss * (power + 8) / 16 * pow(saturate(dot(n, h)), power + .01f) * saturate(dot(n, light) * 4) * (1 + 2 * fresnel) * g_PSSunSpecularColor.rgb;
    float3 old = GetSpecularLight(u.gloss, g_Specular.y, light, v, n);
    float3 sky = GetAmbientLight(reflect(-v, n)) * GetAmbientLight(n) * (gloss * (.15f + edge) * u.open * g_UnitsSurface.z);
    return max(0, lit + (now * u.shadow - old * (u.shadow + .333f)) * g_UnitsSurface.y + sky);
}
#define UNITS_SURFACE(entry, game, colour, amount) float4 entry(PSStandardIn i) : COLOR { \
    float4 c = game(i), mask = amount; Unit u = {colour, mask.r, mask.g * g_Specular.x, i.m_ColorMark.rgb, i.m_Normal, i.m_View, i.m_TexCoord, GetShadowFactor(i.m_ShadowCoord, g_ShadowMap).x, GetSSAO(i.m_ScreenCoord)};
#define UNITS_COLOUR UnitsColour(i.m_TexCoord)
#define UNITS_OWN lerp(UNITS_COLOUR, SurfacePlayer(i.m_PlayerColor), mask.r)
#define UNITS_MASK tex2D(g_MaskMap, i.m_TexCoord)
#define UNITS_DULL c.rgb = UnitsSurface(c.rgb, u); return c; }
#define UNITS_BRIGHT float marked = saturate(8 * max(abs(u.mark.r), max(abs(u.mark.g), abs(u.mark.b)))); c.rgb = lerp(UnitsSurface(UnitsSurfaceGloss(c.rgb, u), u), c.rgb, marked); return c; }
UNITS_SURFACE(UnitsSurfacePlain, PSDiffuseStandardMain, UNITS_COLOUR, 0) UNITS_DULL
UNITS_SURFACE(UnitsSurfacePlayerColor, PSDiffusePlayerColorMain, UNITS_OWN, float4(UNITS_MASK.r, 0, 0, 0)) UNITS_DULL
UNITS_SURFACE(UnitsSurfaceSpecular, PSDiffuseSpecularStandardMain, UNITS_COLOUR, float4(0, UNITS_MASK.g, 0, 0)) UNITS_BRIGHT
UNITS_SURFACE(UnitsSurfaceSpecularPlayerColor, PSDiffuseSpecularPlayerColorMain, UNITS_OWN, UNITS_MASK) UNITS_BRIGHT
UNITS_SURFACE(UnitsSurfaceAlpha, PSDiffuseAlphaStandardMain, UNITS_COLOUR, 0) UNITS_DULL
UNITS_SURFACE(UnitsSurfaceAlphaPlayerColor, PSDiffuseAlphaPlayerColorMain, UNITS_OWN, float4(UNITS_MASK.r, 0, 0, 0)) UNITS_DULL
UNITS_SURFACE(UnitsSurfaceSpecularAlpha, PSDiffuseSpecularAlphaStandardMain, UNITS_COLOUR, float4(0, UNITS_MASK.g, 0, 0)) UNITS_BRIGHT
UNITS_SURFACE(UnitsSurfaceSpecularAlphaPlayerColor, PSDiffuseSpecularAlphaPlayerColorMain, UNITS_OWN, UNITS_MASK) UNITS_BRIGHT

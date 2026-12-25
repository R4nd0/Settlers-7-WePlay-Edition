#pragma once
// The remaster passes shipped with the graph. Shader bytes come from the
// generated remaster_shaders.h (native/remaster_build.ps1).
#include "remaster_graph.h"
namespace On12Graphics::Remaster {
// Everything is in metres, pixels or shares. `strength` values may be 0..1.5.
struct EffectSettings {
    // ambient_occlusion
    float occlusion_metres=3.2f,occlusion_pixels=110,occlusion_strength=.85f,occlusion_power=1.9f;
    // contact_shadow
    float contact_metres=2.4f,contact_thickness_metres=.9f,contact_strength=.7f;
    // Occluders lower than this shade nothing (grass cards, terrain ripples).
    float clearance_metres=.6f;
    // Share of both that is taken back in tree crowns, grass and water; and where they fade.
    float foliage=1,fade_start_metres=400,fade_end_metres=900;
    // bounce_light
    float bounce_metres=9,bounce_strength=3;
    // indirect_light: reach of the light and of the occlusion, thickness of occluders
    float indirect_metres=12,indirect_occlusion_metres=4,indirect_thickness_metres=1.2f,indirect_pixels=360;
    float indirect_strength=12,indirect_occlusion=1.1f,indirect_power=2.8f,indirect_shaded=.15f,indirect_crowns=.5f,indirect_lit=.6f,indirect_saturation=1.35f,indirect_moon=.3f;
    // sun_contact: length of the ray, thickness of large occluders, radius of the sun's disc; strength of large and small occluders
    float sun_contact_metres=2.4f,sun_contact_thickness_metres=.9f,sun_contact_disc=.06f,sun_contact_large=.85f,sun_contact_small=.7f,sun_contact_pixels=220,sun_contact_colour=.2f,sun_contact_shaded=.35f;
    // foot_shade: reach on the ground, least and most rise of what shades, strength (0: nothing)
    float foot_metres=1.1f,foot_least_metres=.07f,foot_most_metres=1.6f,foot_strength=.7f;
    // far_shadows: length of the ray, thickness of what shades, least height, strength; where they come in and where they go
    float far_shadow_metres=22,far_shadow_thickness_metres=5,far_shadow_height_metres=1.2f,far_shadow_strength=.9f,far_shadow_near_metres=90,far_shadow_full_metres=160,far_shadow_fade_metres=900,far_shadow_end_metres=1800;
    // sun_and_shade: colour of shade against sunlit ground, exponent of the form light
    float shade_tint[3]{.82f,.88f,.99f},shade_strength=1,relief=.12f,relief_crowns=.2f,relief_lit=1.2f,key_warmth=1,crown_light=.28f;
    // aerial_perspective: clear up to `start` times the viewing distance, then
    // 63 % haze after `reach`. Both grow with the zoom.
    float haze_strength=.35f,haze_start=1.8f,haze_reach_metres=1300,haze_ground_metres=40,haze_height_metres=90,haze_sun_tint=.4f;
    // valley_fog: size of a cell of the remembered land, reach beside water, height
    // above the water where it ends, highest share of fog
    float fog_strength=1,fog_cell_metres=4,fog_reach_metres=22,fog_height_metres=5,fog_limit=.32f;
    // cloud_shadows: most of the sun's share a cloud takes, size, share of the ground in
    // shade, softness of the edge (0..1 noise), wind (metres a second)
    float cloud_strength=.25f,cloud_metres=50,cloud_cover=.4f,cloud_soft=.04f,cloud_wind=5;
    // light_shafts
    float shaft_strength=.3f,shaft_length=.45f;
    // bloom, local_contrast, grading (one composite, with dither in 1/255)
    float bloom_strength=.25f,bloom_threshold=.55f,local_contrast=.1f;
    float grade_contrast=.08f,grade_vibrance=.12f,grade_split=.5f,dither=0;
    std::uint32_t view=0;  // diagnostics: 1 occlusion, 2 contact shadow, 3 normals, 4 haze, 5 shafts, 6 bounce light, 7 tree crowns, 10 valley fog, 11 indirect light, 12 its occlusion, 13 sun contact, 14 clouds, 15 shadows from afar, 16 foot of low things
};
enum class Look {Subtle,Default,Strong};
EffectSettings Preset(Look look);
// 0..1, how much of the cloud shadows the light of this frame carries: none by night, in rain or under a closed cover.
float CloudLight(const Frame& frame)noexcept;
// Share of the sun in the light on level ground, by colour. The pass takes alpha * CloudTaken of the picture.
std::array<float,3> CloudTaken(const Frame& frame)noexcept;
// Adds the switches "ambient_occlusion", "contact_shadow", "bounce_light",
// "aerial_perspective", "light_shafts", "bloom", "local_contrast", "grading"
// "sun_and_shade", "valley_fog", "indirect_light", "sun_contact", "far_shadows", "foot_shade", "cloud_shadows" and their helpers. `settings` must outlive the graph and may change between frames.
struct SurfaceResources {Id distance=0,normal=0;};  // for later passes that need "surface"
HRESULT AddEffects(Graph& graph,const EffectSettings* settings,SurfaceResources* surface=nullptr);
}

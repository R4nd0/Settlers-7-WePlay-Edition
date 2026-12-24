#pragma once
// The remaster passes shipped with the graph. Shader bytes come from the
// generated remaster_shaders.h (native/remaster_build.ps1).
#include "remaster_graph.h"
namespace On12Graphics::Remaster {
struct AmbientSettings {
    float radius_metres=2.5f,max_pixels=96,strength=.8f,fade_start_metres=400,fade_end_metres=900;
    float contact_metres=1.6f,contact_thickness_metres=.6f,contact_strength=.55f;
    std::uint32_t view=0;  // diagnostics: 1 occlusion, 2 contact shadow, 3 normals
};
// Adds the helpers "surface" (distance pyramid, world normals) and "shade"
// (one composite) and the switches "ambient_occlusion" and "contact_shadow".
// `settings` must outlive the graph and may change between frames.
struct SurfaceResources {Id distance=0,normal=0;};  // for later passes that need "surface"
HRESULT AddAmbient(Graph& graph,const AmbientSettings* settings,SurfaceResources* surface=nullptr);
}
